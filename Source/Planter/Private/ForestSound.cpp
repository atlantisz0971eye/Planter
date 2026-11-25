#include "ForestSound.h"

#include "ForestOptions.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDevice.h"
#include "ForestLink.h"
#include "ForestWalker.h"
#include "ForestWall.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	constexpr float Tau = 6.28318530718f;

	UForestLink* SoundLink(const AActor* Actor)
	{
		const UGameInstance* GameInstance = Actor ? Actor->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}

	/** Equal power: the same loudness wherever between the ears. */
	void PanGains(float Gain, float Pan, float& Left, float& Right)
	{
		const float Angle = (FMath::Clamp(Pan, -1.f, 1.f) + 1.f) * 0.25f * UE_PI;
		Left = Gain * FMath::Cos(Angle) * UE_SQRT_2;
		Right = Gain * FMath::Sin(Angle) * UE_SQRT_2;
	}

	/** A wav file as mono floats. Sixteen-bit PCM only (what the Audio folder holds). */
	bool ReadWav(const FString& Path, TArray<float>& OutSamples, int32& OutRate)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 44 || FMemory::Memcmp(Bytes.GetData(), "RIFF", 4) != 0)
		{
			return false;
		}
		int32 Channels = 1;
		int32 Bits = 16;
		OutRate = 48000;
		int32 At = 12;
		while (At + 8 <= Bytes.Num())
		{
			const uint32 Size = Bytes[At + 4] | (Bytes[At + 5] << 8) | (Bytes[At + 6] << 16) | (static_cast<uint32>(Bytes[At + 7]) << 24);
			const uint8* Chunk = Bytes.GetData() + At + 8;
			if (FMemory::Memcmp(Bytes.GetData() + At, "fmt ", 4) == 0 && Size >= 16)
			{
				Channels = Chunk[2] | (Chunk[3] << 8);
				OutRate = Chunk[4] | (Chunk[5] << 8) | (Chunk[6] << 16) | (Chunk[7] << 24);
				Bits = Chunk[14] | (Chunk[15] << 8);
			}
			else if (FMemory::Memcmp(Bytes.GetData() + At, "data", 4) == 0)
			{
				if (Bits != 16 || Channels < 1)
				{
					return false;
				}
				const int32 Frames = FMath::Min<int64>(Size, Bytes.Num() - At - 8) / (2 * Channels);
				OutSamples.SetNumUninitialized(Frames);
				for (int32 Frame = 0; Frame < Frames; ++Frame)
				{
					float Sum = 0.f;
					for (int32 Channel = 0; Channel < Channels; ++Channel)
					{
						const uint8* Sample = Chunk + (Frame * Channels + Channel) * 2;
						Sum += static_cast<int16>(Sample[0] | (Sample[1] << 8)) / 32768.f;
					}
					OutSamples[Frame] = Sum / Channels;
				}
				return Frames > 0;
			}
			At += 8 + Size + (Size & 1);
		}
		return false;
	}
}

// ---------------------------------------------------------------------------------------------------------------
// the mixer

void UForestMixer::FBiquad::Band(float Hz, float Q, float InRate)
{
	const float W = Tau * FMath::Clamp(Hz, 20.f, InRate * 0.45f) / InRate;
	const float Alpha = FMath::Sin(W) / (2.f * Q);
	const float A0 = 1.f + Alpha;
	B0 = Alpha / A0;
	B1 = 0.f;
	B2 = -Alpha / A0;
	A1 = -2.f * FMath::Cos(W) / A0;
	A2 = (1.f - Alpha) / A0;
}

void UForestMixer::FBiquad::Low(float Hz, float Q, float InRate)
{
	const float W = Tau * FMath::Clamp(Hz, 20.f, InRate * 0.45f) / InRate;
	const float Alpha = FMath::Sin(W) / (2.f * Q);
	const float Cos = FMath::Cos(W);
	const float A0 = 1.f + Alpha;
	B0 = (1.f - Cos) * 0.5f / A0;
	B1 = (1.f - Cos) / A0;
	B2 = B0;
	A1 = -2.f * Cos / A0;
	A2 = (1.f - Alpha) / A0;
}

void UForestMixer::FBiquad::High(float Hz, float Q, float InRate)
{
	const float W = Tau * FMath::Clamp(Hz, 20.f, InRate * 0.45f) / InRate;
	const float Alpha = FMath::Sin(W) / (2.f * Q);
	const float Cos = FMath::Cos(W);
	const float A0 = 1.f + Alpha;
	B0 = (1.f + Cos) * 0.5f / A0;
	B1 = -(1.f + Cos) / A0;
	B2 = B0;
	A1 = -2.f * Cos / A0;
	A2 = (1.f - Alpha) / A0;
}

UForestMixer::UForestMixer(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	NumChannels = 2;
	bAllowSpatialization = false;
	// It keeps sounding while a menu is up: the device is part of it.
	bIsUISound = true;
	for (int32 I = 0; I < MaxCalls; ++I)
	{
		CallGain[I].store(0.f);
		CallPan[I].store(0.f);
		CallHz[I].store(220.f);
	}
}

int32 UForestMixer::AddClip(TArray<float>&& Samples, int32 InRate)
{
	FClip& Clip = Clips.AddDefaulted_GetRef();
	Clip.Samples = MoveTemp(Samples);
	Clip.Rate = InRate;
	return Clips.Num() - 1;
}

void UForestMixer::PlayClip(int32 Clip, float Gain, float Pitch, float Pan, int32 Bus)
{
	if (!Clips.IsValidIndex(Clip) || Gain <= 0.f)
	{
		return;
	}
	FCommand Command;
	Command.Type = FCommand::Clip;
	Command.Index = Clip;
	Command.Bus = Bus;
	Command.A = Gain;
	Command.B = Pitch;
	Command.C = Pan;
	Commands.Enqueue(Command);
}

void UForestMixer::Ping(float Hz, float Seconds, float Gain, float Pan, int32 Bus, float Glide, float Noise, float After)
{
	if (Gain <= 0.f)
	{
		return;
	}
	FCommand Command;
	Command.Type = FCommand::Tone;
	Command.Bus = Bus;
	Command.A = Hz;
	Command.B = Seconds;
	Command.C = Gain;
	Command.D = Pan;
	Command.E = Glide;
	Command.F = Noise;
	Command.G = After;
	Commands.Enqueue(Command);
}

void UForestMixer::Creak(float Seconds, float Gain, float Pan)
{
	FCommand Command;
	Command.Type = FCommand::Wood;
	Command.A = Seconds;
	Command.B = Gain;
	Command.C = Pan;
	Commands.Enqueue(Command);
}

void UForestMixer::Swish(float Hz, float Seconds, float Gain, float Pan, int32 Bus)
{
	if (Gain <= 0.f)
	{
		return;
	}
	FCommand Command;
	Command.Type = FCommand::Cloth;
	Command.Bus = Bus;
	Command.A = Hz;
	Command.B = Seconds;
	Command.C = Gain;
	Command.D = Pan;
	Commands.Enqueue(Command);
}

void UForestMixer::Sag()
{
	FCommand Command;
	Command.Type = FCommand::Law;
	Commands.Enqueue(Command);
}

void UForestMixer::CutRinging()
{
	FCommand Command;
	Command.Type = FCommand::Cut;
	Commands.Enqueue(Command);
}

void UForestMixer::Record(float Seconds)
{
	RecordFrames.store(0);
	const int32 Frames = FMath::Clamp(FMath::RoundToInt32(Seconds * Rate), 0, static_cast<int32>(Rate) * 120);
	Recorded.SetNumZeroed(Frames * 2);
	RecordAt.store(0);
	RecordFrames.store(Frames);
}

bool UForestMixer::SaveRecording(const FString& Path)
{
	const int32 Frames = FMath::Min(RecordAt.load(), RecordFrames.load());
	if (Frames <= 0)
	{
		return false;
	}
	TArray<uint8> Bytes;
	const int32 DataSize = Frames * 4;
	Bytes.SetNumUninitialized(44 + DataSize);
	const auto Put32 = [&Bytes](int32 At, uint32 Value) { Bytes[At] = Value & 255; Bytes[At + 1] = (Value >> 8) & 255; Bytes[At + 2] = (Value >> 16) & 255; Bytes[At + 3] = (Value >> 24) & 255; };
	const auto Put16 = [&Bytes](int32 At, uint16 Value) { Bytes[At] = Value & 255; Bytes[At + 1] = (Value >> 8) & 255; };
	FMemory::Memcpy(Bytes.GetData(), "RIFF", 4);
	Put32(4, 36 + DataSize);
	FMemory::Memcpy(Bytes.GetData() + 8, "WAVEfmt ", 8);
	Put32(16, 16);
	Put16(20, 1);
	Put16(22, 2);
	Put32(24, static_cast<uint32>(Rate));
	Put32(28, static_cast<uint32>(Rate) * 4);
	Put16(32, 4);
	Put16(34, 16);
	FMemory::Memcpy(Bytes.GetData() + 36, "data", 4);
	Put32(40, DataSize);
	for (int32 I = 0; I < Frames * 2; ++I)
	{
		Put16(44 + I * 2, static_cast<uint16>(static_cast<int16>(FMath::Clamp(Recorded[I], -1.f, 1.f) * 32767.f)));
	}
	return FFileHelper::SaveArrayToFile(Bytes, *Path);
}

bool UForestMixer::Init(int32& SampleRate)
{
	Rate = static_cast<float>(SampleRate);
	BreathColour.Band(850.f, 0.7f, Rate);
	DroneColour.Low(170.f, 0.7f, Rate);
	for (int32 Channel = 0; Channel < 2; ++Channel)
	{
		// A small microphone hears nothing below a man's voice and little above his consonants.
		MicHigh[Channel].High(58.f, 0.7f, Rate);
		MicLow[Channel].Low(7200.f, 0.7f, Rate);
		Slap[Channel].SetNumZeroed(FMath::RoundToInt32(Rate * 0.06f) + 1);
	}
	return true;
}

float UForestMixer::Hiss()
{
	Seed ^= Seed << 13;
	Seed ^= Seed >> 17;
	Seed ^= Seed << 5;
	return static_cast<int32>(Seed) / 2147483648.f;
}

void UForestMixer::Take(const FCommand& Command)
{
	switch (Command.Type)
	{
	case FCommand::Clip:
	{
		FClipVoice* Free = nullptr;
		double Furthest = -1.0;
		for (FClipVoice& Voice : ClipVoices)
		{
			if (Voice.Clip < 0)
			{
				Free = &Voice;
				break;
			}
			if (Voice.At > Furthest)
			{
				// none free: the one nearest its end makes way
				Furthest = Voice.At;
				Free = &Voice;
			}
		}
		Free->Clip = Command.Index;
		Free->At = 0.0;
		Free->Step = FMath::Clamp(Command.B, 0.25f, 4.f) * Clips[Command.Index].Rate / Rate;
		Free->Bus = FMath::Clamp(Command.Bus, 0, ForestBus::Count - 1);
		PanGains(Command.A, Command.C, Free->Left, Free->Right);
		break;
	}
	case FCommand::Tone:
	{
		for (FToneVoice& Voice : ToneVoices)
		{
			if (!Voice.bOn)
			{
				const float Frames = FMath::Max(32.f, Command.B * Rate);
				Voice.bOn = true;
				Voice.Wait = FMath::RoundToInt32(FMath::Max(0.f, Command.G) * Rate);
				Voice.Phase = 0.f;
				Voice.Hz = Command.A;
				Voice.Glide = FMath::Pow(FMath::Clamp(Command.E, 0.1f, 4.f), 1.f / Frames);
				Voice.Amp = 1.f;
				Voice.Fall = FMath::Exp(-6.9f / Frames); // sixty decibels down over its length
				Voice.Noise = FMath::Clamp(Command.F, 0.f, 1.f);
				Voice.Bus = FMath::Clamp(Command.Bus, 0, ForestBus::Count - 1);
				PanGains(Command.C, Command.D, Voice.Left, Voice.Right);
				break;
			}
		}
		break;
	}
	case FCommand::Wood:
	{
		for (FWoodVoice& Voice : WoodVoices)
		{
			if (!Voice.bOn)
			{
				Voice.bOn = true;
				Voice.Total = FMath::Max(64, FMath::RoundToInt32(Command.A * Rate));
				Voice.Frames = 0;
				Voice.Phase = 0.f;
				Voice.Rate = 11.f + 6.f * FMath::Abs(Hiss());
				Voice.RateUp = (38.f + 16.f * FMath::Abs(Hiss()) - Voice.Rate) / Voice.Total;
				Voice.Amp = Command.B;
				Voice.One = FBiquad();
				Voice.Two = FBiquad();
				Voice.One.Band(230.f + 140.f * FMath::Abs(Hiss()), 9.f, Rate);
				Voice.Two.Band(720.f + 380.f * FMath::Abs(Hiss()), 12.f, Rate);
				PanGains(1.f, Command.C, Voice.Left, Voice.Right);
				break;
			}
		}
		break;
	}
	case FCommand::Cloth:
	{
		for (FClothVoice& Voice : ClothVoices)
		{
			if (!Voice.bOn)
			{
				Voice.bOn = true;
				Voice.At = 0;
				Voice.Total = FMath::Max(64, FMath::RoundToInt32(Command.B * Rate));
				Voice.Gain = Command.C;
				Voice.Bus = FMath::Clamp(Command.Bus, 0, ForestBus::Count - 1);
				Voice.Colour = FBiquad();
				Voice.Colour.Band(Command.A, 0.8f, Rate);
				PanGains(1.f, Command.D, Voice.Left, Voice.Right);
				break;
			}
		}
		break;
	}
	case FCommand::Law:
		SagNow = 1.f;
		break;
	case FCommand::Cut:
		CutNow = 1.f;
		break;
	}
}

int32 UForestMixer::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	FCommand Command;
	while (Commands.Dequeue(Command))
	{
		Take(Command);
	}

	const int32 Frames = NumSamples / 2;
	// What is so, as of this block.
	const float WantFog = FMath::Clamp(Fog.load(), 0.f, 1.f);
	const float WantPressure = FMath::Clamp(Pressure.load(), 0.f, 1.f);
	const float WantWarp = FMath::Clamp(Warp.load(), 0.f, 1.f);
	const float WantHold = FMath::Clamp(Hold.load(), 0.f, 1.f);
	const float WantRoom = FMath::Clamp(Room.load(), 0.f, 1.f);
	const float WantGone = FMath::Clamp(Gone.load(), 0.f, 1.f);
	const float WantOwn = FMath::Clamp(OwnGain.load(), 0.f, 1.f);
	const float WantDoor = FMath::Clamp(DoorGain.load(), 0.f, 1.f);
	const float WantBreath = FMath::Clamp(Breath.load(), 0.f, 1.f);
	const float OwnPitch = OwnHz.load();
	const float DoorPitch = DoorHz.load();
	const float BreathsASecond = FMath::Clamp(BreathRate.load(), 0.1f, 2.f);
	const float Loud = FMath::Clamp(Master.load(), 0.f, 1.5f);
	float PartLoud[ForestBus::Count];
	for (int32 I = 0; I < ForestBus::Count; ++I)
	{
		PartLoud[I] = FMath::Clamp(PartGain[I].load(), 0.f, 1.f);
	}
	float WantCall[MaxCalls], WantCallPan[MaxCalls], CallPitch[MaxCalls];
	for (int32 I = 0; I < MaxCalls; ++I)
	{
		WantCall[I] = FMath::Clamp(CallGain[I].load(), 0.f, 1.f);
		WantCallPan[I] = FMath::Clamp(CallPan[I].load(), -1.f, 1.f);
		CallPitch[I] = CallHz[I].load();
	}

	// How quickly things follow: gains in a thirtieth of a second, the state of the world in a few tenths.
	const float Quick = 1.f - FMath::Exp(-1.f / (0.03f * Rate));
	const float Slow = 1.f - FMath::Exp(-1.f / (0.35f * Rate));
	const float SagFall = FMath::Exp(-1.f / (1.6f * Rate));
	const float CutFall = FMath::Exp(-1.f / (1.1f * Rate));
	const float Attack = 1.f - FMath::Exp(-1.f / (0.004f * Rate));
	const float Release = 1.f - FMath::Exp(-1.f / (0.28f * Rate));
	const int32 SlapSize = Slap[0].Num();
	const int32 SlapOne = FMath::RoundToInt32(Rate * 0.023f);
	const int32 SlapTwo = FMath::RoundToInt32(Rate * 0.041f);

	for (int32 Frame = 0; Frame < Frames; ++Frame)
	{
		float Bus[ForestBus::Count][2] = {};
		Clock += 1.0 / Rate;
		SagNow *= SagFall;
		CutNow *= CutFall;
		const float Tuned = 1.f - 0.045f * SagNow; // every held pitch sags when the law changes itself

		// ---- recordings
		for (FClipVoice& Voice : ClipVoices)
		{
			if (Voice.Clip < 0)
			{
				continue;
			}
			const TArray<float>& Samples = Clips[Voice.Clip].Samples;
			const int32 Index = static_cast<int32>(Voice.At);
			if (Index + 1 >= Samples.Num())
			{
				Voice.Clip = -1;
				continue;
			}
			const float Part = static_cast<float>(Voice.At - Index);
			const float Sample = Samples[Index] + (Samples[Index + 1] - Samples[Index]) * Part;
			Voice.At += Voice.Step;
			Bus[Voice.Bus][0] += Sample * Voice.Left;
			Bus[Voice.Bus][1] += Sample * Voice.Right;
		}

		// ---- struck tones
		for (FToneVoice& Voice : ToneVoices)
		{
			if (!Voice.bOn)
			{
				continue;
			}
			if (Voice.Wait > 0)
			{
				--Voice.Wait;
				continue;
			}
			float Sample = FMath::Sin(Voice.Phase);
			if (Voice.Noise > 0.f)
			{
				Sample = Sample * (1.f - Voice.Noise) + Hiss() * Voice.Noise;
			}
			Sample *= Voice.Amp;
			Voice.Phase += Tau * Voice.Hz * Tuned / Rate;
			if (Voice.Phase > Tau)
			{
				Voice.Phase -= Tau;
			}
			Voice.Hz *= Voice.Glide;
			Voice.Amp *= Voice.Fall;
			if (Voice.Amp < 0.001f)
			{
				Voice.bOn = false;
			}
			Bus[Voice.Bus][0] += Sample * Voice.Left;
			Bus[Voice.Bus][1] += Sample * Voice.Right;
		}

		// ---- wood under strain
		for (FWoodVoice& Voice : WoodVoices)
		{
			if (!Voice.bOn)
			{
				continue;
			}
			Voice.Phase += Voice.Rate / Rate;
			Voice.Rate += Voice.RateUp;
			float Tick = 0.f;
			if (Voice.Phase >= 1.f)
			{
				Voice.Phase -= 1.f;
				Tick = 0.55f + 0.45f * Hiss();
			}
			const float Swell = FMath::Sin(UE_PI * Voice.Frames / Voice.Total);
			const float Sample = (Voice.One.Run(Tick) + Voice.Two.Run(Tick) * 0.6f) * Voice.Amp * Swell * 27.f;
			if (++Voice.Frames >= Voice.Total)
			{
				Voice.bOn = false;
			}
			Bus[ForestBus::World][0] += Sample * Voice.Left;
			Bus[ForestBus::World][1] += Sample * Voice.Right;
		}

		// ---- cloth, and anything else that is a breath of noise
		for (FClothVoice& Voice : ClothVoices)
		{
			if (!Voice.bOn)
			{
				continue;
			}
			const float Swell = FMath::Sin(UE_PI * Voice.At / Voice.Total);
			const float Sample = Voice.Colour.Run(Hiss()) * Swell * Swell * Voice.Gain;
			if (++Voice.At >= Voice.Total)
			{
				Voice.bOn = false;
			}
			Bus[Voice.Bus][0] += Sample * Voice.Left;
			Bus[Voice.Bus][1] += Sample * Voice.Right;
		}

		// ---- Yasmine, waiting where she sowed: a held fifth that wavers, out in the wood
		for (int32 I = 0; I < MaxCalls; ++I)
		{
			CallNow[I] += (WantCall[I] - CallNow[I]) * Quick * 0.25f;
			CallPanNow[I] += (WantCallPan[I] - CallPanNow[I]) * Quick;
			if (CallNow[I] < 0.0002f)
			{
				continue;
			}
			CallPhase[I][0] += Tau * CallPitch[I] * Tuned / Rate;
			CallPhase[I][1] += Tau * CallPitch[I] * 1.5f * Tuned / Rate;
			if (CallPhase[I][0] > Tau) CallPhase[I][0] -= Tau;
			if (CallPhase[I][1] > Tau) CallPhase[I][1] -= Tau;
			const float Waver = 0.7f + 0.3f * FMath::Sin(static_cast<float>(Clock) * Tau * 2.3f + I * 1.7f);
			// The note and its fifth, with overtones above them (and a little breath): in clear air it is bright, and
			// the fog takes the brightness first. (As two plain low tones, the thickest fog left it exactly as it was.)
			const float One = CallPhase[I][0];
			const float Two = CallPhase[I][1];
			const float Voice = FMath::Sin(One) * 0.5f + FMath::Sin(One * 2.f) * 0.2f + FMath::Sin(One * 4.f) * 0.14f + FMath::Sin(One * 7.f) * 0.09f
				+ FMath::Sin(Two) * 0.22f + FMath::Sin(Two * 3.f) * 0.1f + Hiss() * 0.06f;
			const float Sample = Voice * Waver * CallNow[I];
			float Left = 0.f, Right = 0.f;
			PanGains(Sample, CallPanNow[I], Left, Right);
			Bus[ForestBus::World][0] += Left;
			Bus[ForestBus::World][1] += Right;
		}

		// ---- the device: its own tone and the door's. Off the note they beat against each other; on it they are one.
		OwnNow += (WantOwn - OwnNow) * Quick;
		DoorNow += (WantDoor - DoorNow) * Quick;
		if (OwnNow > 0.0002f || DoorNow > 0.0002f)
		{
			OwnPhase += Tau * OwnPitch / Rate;
			DoorPhase += Tau * DoorPitch * Tuned / Rate;
			HumPhase[0] += Tau * 100.f / Rate;
			if (OwnPhase > Tau) OwnPhase -= Tau;
			if (DoorPhase > Tau) DoorPhase -= Tau;
			if (HumPhase[0] > Tau) HumPhase[0] -= Tau;
			const float Sample = FMath::Sin(OwnPhase) * OwnNow * 0.11f + FMath::Sin(DoorPhase) * DoorNow * 0.13f
				+ (FMath::Sin(HumPhase[0]) * 0.012f + Hiss() * 0.004f) * OwnNow;
			// it is on the left wrist
			Bus[ForestBus::Device][0] += Sample;
			Bus[ForestBus::Device][1] += Sample * 0.6f;
		}

		// ---- breath: in, a pause, out, a pause
		BreathNow += (WantBreath - BreathNow) * Slow;
		BreathPhase += BreathsASecond / Rate;
		if (BreathPhase >= 1.f)
		{
			BreathPhase -= 1.f;
		}
		if (BreathNow > 0.0005f)
		{
			const float In = BreathPhase < 0.38f ? FMath::Sin(UE_PI * BreathPhase / 0.38f) : 0.f;
			const float Out = BreathPhase > 0.46f && BreathPhase < 0.96f ? FMath::Sin(UE_PI * (BreathPhase - 0.46f) / 0.5f) : 0.f;
			const float Air = In * 0.65f + Out;
			const float Sample = BreathColour.Run(Hiss()) * Air * Air * BreathNow * 0.55f;
			Bus[ForestBus::Body][0] += Sample;
			Bus[ForestBus::Body][1] += Sample;
		}

		// ---- the state of the world
		FogNow += (WantFog - FogNow) * Slow;
		PressureNow += (WantPressure - PressureNow) * Slow;
		WarpNow += (WantWarp - WarpNow) * Slow;
		HoldNow += (WantHold - HoldNow) * Slow * 3.f;
		RoomNow += (WantRoom - RoomNow) * Slow;
		GoneNow += (WantGone - GoneNow) * Slow * 0.4f;

		// Out in the wood everything passes through the fog: the thicker, the duller.
		const float Cutoff = FMath::Lerp(9000.f, 620.f, FMath::Pow(FogNow, 1.3f));
		const float Dull = 1.f - FMath::Exp(-Tau * Cutoff / Rate);
		const float Live = 1.f - 0.93f * HoldNow;
		for (int32 Channel = 0; Channel < 2; ++Channel)
		{
			WorldLow[Channel] += (Bus[ForestBus::World][Channel] - WorldLow[Channel]) * Dull;
			// (and quieter too: what is far in fog is far)
			Bus[ForestBus::World][Channel] = WorldLow[Channel] * Live * (1.f - GoneNow) * (1.f - 0.4f * FogNow);
			Bus[ForestBus::Body][Channel] *= Live * (1.f - 0.5f * GoneNow);
			// The brick room throws the body's sounds straight back.
			const float Dry = Bus[ForestBus::Body][Channel];
			const float One = Slap[Channel][(SlapAt - SlapOne + SlapSize) % SlapSize];
			const float Two = Slap[Channel][(SlapAt - SlapTwo + SlapSize) % SlapSize];
			Slap[Channel][SlapAt] = Dry + Two * 0.3f * RoomNow;
			Bus[ForestBus::Body][Channel] = Dry + (One * 0.34f + Two * 0.22f) * RoomNow;
		}
		SlapAt = (SlapAt + 1) % SlapSize;

		// ---- what has no direction: the space closing, the ringing the door makes, the room's light
		for (int32 I = 0; I < 2; ++I)
		{
			DronePhase[I] += Tau * (I == 0 ? 62.f : 63.4f) * Tuned / Rate;
			RingPhase[I] += Tau * (I == 0 ? 3150.f : 3163.f) / Rate;
			if (DronePhase[I] > Tau) DronePhase[I] -= Tau;
			if (RingPhase[I] > Tau) RingPhase[I] -= Tau;
		}
		HumPhase[1] += Tau * 200.f / Rate;
		if (HumPhase[1] > Tau) HumPhase[1] -= Tau;
		const float Drone = ((FMath::Sin(DronePhase[0]) + FMath::Sin(DronePhase[1]) * 0.8f) * 0.5f + DroneColour.Run(Hiss()) * 1.6f) * PressureNow * PressureNow * 0.1f;
		const float Ring = (FMath::Sin(RingPhase[0]) + FMath::Sin(RingPhase[1])) * 0.5f * WarpNow * WarpNow * 0.028f * (1.f - CutNow);
		const float Lamp = (FMath::Sin(HumPhase[1] * 0.5f) * 0.012f + FMath::Sin(HumPhase[1]) * 0.006f) * RoomNow;
		const float Air = (Drone + Ring) * Live * (1.f - GoneNow) + Lamp;

		// ---- the microphone
		float Out[2];
		for (int32 Channel = 0; Channel < 2; ++Channel)
		{
			// (each part as loud as the player has set it; what has no direction goes with the wood)
			float Sample = Bus[ForestBus::Body][Channel] * PartLoud[ForestBus::Body] + (Bus[ForestBus::World][Channel] + Air) * PartLoud[ForestBus::World]
				+ Bus[ForestBus::Device][Channel] * PartLoud[ForestBus::Device];
			Sample = MicHigh[Channel].Run(Sample);
			Sample = MicLow[Channel].Run(Sample);
			Out[Channel] = Sample;
		}
		const float Level = FMath::Max(FMath::Abs(Out[0]), FMath::Abs(Out[1]));
		Envelope += (Level - Envelope) * (Level > Envelope ? Attack : Release);
		// It squashes what is loud (four to one above a tenth of full scale), makes up for it, and clips softly.
		const float Threshold = 0.1f;
		const float Squash = Envelope > Threshold ? FMath::Pow(Threshold / Envelope, 0.75f) : 1.f;
		// When nothing else is there, its own hiss comes up.
		const float Floor = 0.005f * (1.f - FMath::Min(1.f, Envelope * 9.f)) + 0.0006f;
		for (int32 Channel = 0; Channel < 2; ++Channel)
		{
			const float Sample = FMath::Tanh(Out[Channel] * Squash * 2.2f) + Hiss() * Floor;
			OutAudio[Frame * 2 + Channel] = Sample * Loud;
		}

		const int32 At = RecordAt.load(std::memory_order_relaxed);
		if (At < RecordFrames.load(std::memory_order_relaxed))
		{
			Recorded[At * 2] = OutAudio[Frame * 2];
			Recorded[At * 2 + 1] = OutAudio[Frame * 2 + 1];
			RecordAt.store(At + 1, std::memory_order_relaxed);
		}
	}
	return NumSamples;
}

// ---------------------------------------------------------------------------------------------------------------
// what is sounded, and when

AForestSound::AForestSound()
{
	PrimaryActorTick.bCanEverTick = true;
	// After the walker and the device have moved for this frame.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	// Menus hold the world still, not the sound.
	PrimaryActorTick.bTickEvenWhenPaused = true;

	Mixer = CreateDefaultSubobject<UForestMixer>(TEXT("Mixer"));
	SetRootComponent(Mixer);
}

void AForestSound::BeginPlay()
{
	Super::BeginPlay();

	LoadClips();
	{
		const FForestOptions& Set = Forest::Options();
		Mixer->Master.store(Volume * Set.Volume);
		Mixer->PartGain[ForestBus::Body].store(Set.Body);
		Mixer->PartGain[ForestBus::World].store(Set.Wood);
		Mixer->PartGain[ForestBus::Device].store(Set.Device);
	}
	Mixer->Start();

	if (UForestLink* Link = SoundLink(this))
	{
		Link->OnSnapshot.AddUObject(this, &AForestSound::HandleSnapshot);
		Link->OnDoor.AddUObject(this, &AForestSound::HandleDoor);
		Link->OnDiff.AddUObject(this, &AForestSound::HandleDiff);
		Link->OnOver.AddUObject(this, &AForestSound::HandleOver);
		Link->OnEvent.AddUObject(this, &AForestSound::HandleEvent);
	}
}

void AForestSound::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = SoundLink(this))
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnDoor.RemoveAll(this);
		Link->OnDiff.RemoveAll(this);
		Link->OnOver.RemoveAll(this);
		Link->OnEvent.RemoveAll(this);
	}
	if (Mixer)
	{
		Mixer->Stop();
	}
	Super::EndPlay(EndPlayReason);
}

void AForestSound::LoadClips()
{
	// Plain wav files in <project>/Audio (see SOURCES.txt there). A missing one is only a missing sound.
	const FString Folder = FPaths::ProjectDir() / TEXT("Audio");
	const auto Load = [this, &Folder](const TCHAR* Stem, int32 Count, TArray<int32>& Into)
	{
		for (int32 I = 1; I <= Count; ++I)
		{
			TArray<float> Samples;
			int32 Rate = 48000;
			const FString Path = Folder / FString::Printf(TEXT("%s_%d.wav"), Stem, I);
			if (ReadWav(Path, Samples, Rate))
			{
				// Lighter on their feet: the low thump of each recorded step is taken out (twice over a simple
				// high-pass), and the level it cost is not given back.
				if (StepThinHz > 0.f)
				{
					const float Keep = 1.f / (1.f + UE_TWO_PI * StepThinHz / Rate);
					for (int32 Pass = 0; Pass < 2; ++Pass)
					{
						float Before = 0.f, Out = 0.f;
						for (float& Sample : Samples)
						{
							Out = Keep * (Out + Sample - Before);
							Before = Sample;
							Sample = Out;
						}
					}
				}
				Into.Add(Mixer->AddClip(MoveTemp(Samples), Rate));
			}
			else
			{
				UE_LOG(LogForest, Warning, TEXT("Sound %s is missing or is not 16-bit wav"), *Path);
			}
		}
	};
	Load(TEXT("step_leaf"), 2, Leaf);
	Load(TEXT("step_soil"), 1, Soil);
	Load(TEXT("step_wet"), 10, Wet);
	Load(TEXT("wade"), 2, Wade);
	Load(TEXT("step_stone"), 1, Stone);
	Load(TEXT("step_gravel"), 1, Gravel);
	UE_LOG(LogForest, Log, TEXT("Sound: %d recordings read from %s"), Leaf.Num() + Soil.Num() + Wet.Num() + Wade.Num() + Stone.Num() + Gravel.Num(), *Folder);
}

int32 AForestSound::Any(const TArray<int32>& Of)
{
	return Of.Num() > 0 ? Of[FMath::RandHelper(Of.Num())] : INDEX_NONE;
}

void AForestSound::Cue(const UObject* WorldContext, EForestCue Which)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	for (TActorIterator<AForestSound> It(World); It; ++It)
	{
		UForestMixer* Mix = It->Mixer;
		const float Loud = It->DeviceLoudness;
		switch (Which)
		{
		case EForestCue::MenuMove:
			Mix->Ping(1750.f, 0.03f, 0.2f * Loud, -0.3f, ForestBus::Device, 1.f, 0.35f);
			break;
		case EForestCue::MenuChoose:
			Mix->Ping(1150.f, 0.05f, 0.24f * Loud, -0.3f, ForestBus::Device, 1.f, 0.3f);
			Mix->Ping(1750.f, 0.06f, 0.2f * Loud, -0.3f, ForestBus::Device, 1.f, 0.2f, 0.07f);
			break;
		case EForestCue::PageTurn:
			// a relay closing
			Mix->Ping(880.f, 0.045f, 0.3f * Loud, -0.3f, ForestBus::Device, 0.8f, 0.6f);
			Mix->Ping(2500.f, 0.02f, 0.12f * Loud, -0.3f, ForestBus::Device, 1.f, 0.4f, 0.012f);
			break;
		}
		return;
	}
}

void AForestSound::Place(const FVector2D& Cell, float ReachCells, float& OutGain, float& OutPan) const
{
	OutGain = 0.f;
	OutPan = 0.f;
	if (!Walker.IsValid())
	{
		return;
	}
	const FVector2D Off = Cell - Walker->GetCellPosition();
	const double Far = Off.Size();
	const double Heading = Walker->GetHeading();
	const FVector2D Ahead(FMath::Cos(Heading), FMath::Sin(Heading));
	const FVector2D Right(-Ahead.Y, Ahead.X);
	const FVector2D Way = Far > 0.01 ? Off / Far : Ahead;
	OutPan = static_cast<float>(FVector2D::DotProduct(Way, Right));
	const double Near = FMath::Clamp(1.0 - Far / FMath::Max(1.f, ReachCells), 0.0, 1.0);
	// What is behind is a little quieter: the microphone is on the chest.
	const double Behind = FVector2D::DotProduct(Way, Ahead) < 0.0 ? 0.7 : 1.0;
	OutGain = static_cast<float>(FMath::Pow(Near, 1.6) * Behind);
}

void AForestSound::Step(double Amount)
{
	if (!Walker.IsValid())
	{
		return;
	}
	const float Side = (LastHalfStep & 1) ? 0.14f : -0.14f;
	const float Pitch = FMath::FRandRange(0.96f, 1.2f);
	const float Loud = StepLoudness * static_cast<float>(FMath::Lerp(0.45, 1.0, Amount)) * FMath::FRandRange(0.8f, 1.f);
	const float Water = Walker->GetWade();
	if (Walker->IsInRoom())
	{
		// brick underfoot
		Mixer->PlayClip(Any(Stone), Loud * 0.8f, Pitch * 0.92f, Side, ForestBus::Body);
	}
	else if (Water > 0.55f)
	{
		Mixer->PlayClip(Any(Wade), Loud * 0.75f, Pitch, Side, ForestBus::Body);
		Mixer->PlayClip(Any(Wet), Loud * 0.6f, Pitch * 0.9f, Side, ForestBus::Body);
	}
	else if (Water > 0.02f)
	{
		Mixer->PlayClip(Any(Wet), Loud, Pitch, Side, ForestBus::Body);
	}
	else
	{
		// leaf litter, and now and then the soil under it
		Mixer->PlayClip(Any(Leaf), Loud, Pitch, Side, ForestBus::Body);
		if (FMath::FRand() < 0.3f)
		{
			Mixer->PlayClip(Any(Soil), Loud * 0.7f, Pitch * 0.9f, Side, ForestBus::Body);
		}
	}
}

void AForestSound::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	for (FCall& Call : Calls)
	{
		Call.bOn = false;
	}
	bOver = false;
	DoorM = Snapshot.Door.M;
	bDoorRising = false;
	TypingLeft = 0.0;
	Gather = 0.0;
	Mixer->Gone.store(0.f);
}

void AForestSound::HandleDoor(const FForestDoor& Door)
{
	// The door is the law showing itself: it begins to grow when the law has just changed itself. That moment is
	// heard, from nowhere: every held pitch sags, and something like a bell far underground.
	if (Door.M > DoorM + 0.004)
	{
		if (!bDoorRising)
		{
			bDoorRising = true;
			Mixer->Sag();
			const float Bell = 73.4f;
			Mixer->Ping(Bell, 4.2f, 0.2f, 0.f, ForestBus::Body);
			Mixer->Ping(Bell * 2.76f, 3.f, 0.1f, 0.f, ForestBus::Body);
			Mixer->Ping(Bell * 5.4f, 2.f, 0.055f, 0.f, ForestBus::Body);
			Mixer->Ping(Bell * 8.93f, 1.2f, 0.03f, 0.f, ForestBus::Body);
		}
	}
	else if (Door.M < DoorM - 0.004 || Door.M <= 0.0)
	{
		bDoorRising = false;
	}
	DoorM = Door.M;
	if (Door.bJumped)
	{
		// It is gone from where it stood. What is heard is the ringing stopping.
		Mixer->CutRinging();
		Mixer->Ping(130.f, 0.22f, 0.16f, 0.f, ForestBus::Body, 0.6f, 0.8f);
	}
}

void AForestSound::HandleDiff(int32 Gen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births)
{
	if (!Walker.IsValid() || Walker->IsInRoom())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// Not every tree: the nearest that came up, and the nearest that came down, and not too often.
	if (Now >= NextCreak && Births.Num() > 0)
	{
		float BestGain = 0.f, BestPan = 0.f;
		for (const FForestCell& Cell : Births)
		{
			float Gain = 0.f, Pan = 0.f;
			Place(FVector2D(Cell.X + 0.5, Cell.Y + 0.5), WoodReachCells, Gain, Pan);
			if (Gain > BestGain)
			{
				BestGain = Gain;
				BestPan = Pan;
			}
		}
		if (BestGain > 0.02f)
		{
			Mixer->Creak(FMath::FRandRange(1.3f, 2.3f), BestGain * WoodLoudness, BestPan);
			NextCreak = Now + FMath::FRandRange(1.4, 3.0);
		}
	}
	if (Now >= NextCrack && Deaths.Num() > 0)
	{
		float BestGain = 0.f, BestPan = 0.f;
		for (const FIntPoint& Cell : Deaths)
		{
			float Gain = 0.f, Pan = 0.f;
			Place(FVector2D(Cell.X + 0.5, Cell.Y + 0.5), WoodReachCells * 0.8f, Gain, Pan);
			if (Gain > BestGain)
			{
				BestGain = Gain;
				BestPan = Pan;
			}
		}
		if (BestGain > 0.03f)
		{
			// dry wood giving way, and then what it was holding up coming down
			const float Loud = BestGain * WoodLoudness;
			Mixer->Ping(170.f, 0.13f, Loud * 1.3f, BestPan, ForestBus::World, 0.7f, 0.85f);
			Mixer->Ping(540.f, 0.05f, Loud * 0.9f, BestPan, ForestBus::World, 1.f, 0.9f, 0.018f);
			for (int32 I = 0; I < 7; ++I)
			{
				Mixer->Ping(FMath::FRandRange(3800.f, 6500.f), 0.02f, Loud * 0.16f, BestPan + FMath::FRandRange(-0.15f, 0.15f), ForestBus::World, 1.f, 0.9f, FMath::FRandRange(0.12f, 1.0f));
			}
			NextCrack = Now + FMath::FRandRange(1.2, 2.6);
		}
	}
}

void AForestSound::HandleOver(const FForestOver& Over)
{
	bOver = true;
	if (Over.Reason != TEXT("door"))
	{
		// The space has closed. The wood goes; what is left is one's own breath.
		Mixer->Gone.store(1.f);
		Mixer->Ping(104.f, 3.5f, 0.3f, 0.f, ForestBus::Body, 0.45f, 0.15f);
		Gasp = 6.0;
	}
	for (FCall& Call : Calls)
	{
		Call.bOn = false;
	}
}

void AForestSound::HandleEvent(const FString& Type, const TSharedRef<FJsonObject>& Msg)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Type == TEXT("answer"))
	{
		int32 Seed = 0;
		bool bCame = false;
		Msg->TryGetNumberField(TEXT("seed"), Seed);
		Msg->TryGetBoolField(TEXT("ok"), bCame);
		for (FCall& Call : Calls)
		{
			if (Call.bOn && Call.Seed == Seed)
			{
				// Where she was waiting: found, the held note opens upward; left, it sinks and is gone.
				float Gain = 0.f, Pan = 0.f;
				Place(Call.Cell, CallReachCells, Gain, Pan);
				const float Loud = FMath::Max(0.25f, Gain) * CallLoudness;
				if (bCame)
				{
					Mixer->Ping(Call.Hz * 2.f, 0.7f, Loud * 0.8f, Pan, ForestBus::World);
					Mixer->Ping(Call.Hz * 3.f, 1.0f, Loud * 0.6f, Pan, ForestBus::World, 1.f, 0.f, 0.12f);
				}
				else
				{
					Mixer->Ping(Call.Hz, 1.3f, Loud * 0.7f, Pan, ForestBus::World, 0.8f);
				}
				Call.bOn = false;
			}
		}
		// And the device says so too.
		if (bCame)
		{
			Mixer->Ping(587.3f, 0.5f, 0.15f * DeviceLoudness, -0.3f, ForestBus::Device);
			Mixer->Ping(880.f, 0.8f, 0.13f * DeviceLoudness, -0.3f, ForestBus::Device, 1.f, 0.f, 0.13f);
		}
		else
		{
			Mixer->Ping(392.f, 1.1f, 0.13f * DeviceLoudness, -0.3f, ForestBus::Device, 0.84f);
		}
		return;
	}
	if (Type != TEXT("plant"))
	{
		return;
	}
	const TSharedPtr<FJsonObject>* Seed = nullptr;
	if (!Msg->TryGetObjectField(TEXT("seed"), Seed) || !Seed || !Seed->IsValid())
	{
		return;
	}
	FString Who, Text;
	(*Seed)->TryGetStringField(TEXT("who"), Who);
	(*Seed)->TryGetStringField(TEXT("text"), Text);
	if (Who != TEXT("ai"))
	{
		return;
	}
	// The device takes down what she says: a relay, and the keys.
	if (!Text.IsEmpty())
	{
		Cue(this, EForestCue::PageTurn);
		TypingLeft = FMath::Min(4.0, Text.Len() / 26.0);
		NextTick = Now + 0.1;
	}
	bool bRescue = false;
	(*Seed)->TryGetBoolField(TEXT("rescue"), bRescue);
	int32 Cells = 0;
	Msg->TryGetNumberField(TEXT("cells"), Cells);
	if (bRescue || Cells <= 0)
	{
		return;
	}
	// And where she sowed, she waits: that place is heard until she is answered or gives up.
	int32 Id = 0;
	double X = 0.0, Y = 0.0;
	(*Seed)->TryGetNumberField(TEXT("id"), Id);
	(*Seed)->TryGetNumberField(TEXT("x"), X);
	(*Seed)->TryGetNumberField(TEXT("y"), Y);
	FCall* Free = nullptr;
	for (FCall& Call : Calls)
	{
		if (!Call.bOn)
		{
			Free = &Call;
			break;
		}
		if (!Free || Call.Since < Free->Since)
		{
			Free = &Call; // none free: the one she has waited at longest
		}
	}
	static const float Notes[] = { 196.f, 220.f, 261.6f, 293.7f, 329.6f };
	Free->bOn = true;
	Free->Seed = Id;
	Free->Cell = FVector2D(X + 0.5, Y + 0.5);
	Free->Since = Now;
	Free->Hz = Notes[FMath::Abs(Id) % UE_ARRAY_COUNT(Notes)];
}

void AForestSound::Audition(float DeltaSeconds)
{
	// Every kind of sound, in turn, with a gap between: for listening to, and for measuring (RecordSeconds).
	AuditionWait -= DeltaSeconds;
	if (AuditionWait > 0.0)
	{
		return;
	}
	const auto Quiet = [this]()
	{
		Mixer->Pressure.store(0.f); Mixer->Warp.store(0.f); Mixer->OwnGain.store(0.f); Mixer->DoorGain.store(0.f); Mixer->Breath.store(0.f);
		Mixer->Fog.store(0.f); Mixer->Room.store(0.f); Mixer->Hold.store(0.f);
		for (int32 I = 0; I < UForestMixer::MaxCalls; ++I) Mixer->CallGain[I].store(0.f);
	};
	Quiet();
	AuditionWait = 1.6;
	switch (AuditionStep++)
	{
	case 0: for (int32 I = 0; I < 4; ++I) { Mixer->PlayClip(Any(Leaf), StepLoudness, 1.f, 0.f, ForestBus::Body); } AuditionWait = 0.5; break; // (one loud step: four at once)
	case 1: Mixer->PlayClip(Any(Leaf), StepLoudness, 0.95f, -0.14f, ForestBus::Body); AuditionWait = 0.45; break;
	case 2: Mixer->PlayClip(Any(Leaf), StepLoudness, 1.05f, 0.14f, ForestBus::Body); AuditionWait = 0.45; break;
	case 3: Mixer->PlayClip(Any(Soil), StepLoudness, 1.f, -0.14f, ForestBus::Body); AuditionWait = 0.45; break;
	case 4: Mixer->PlayClip(Any(Wet), StepLoudness, 1.f, 0.14f, ForestBus::Body); AuditionWait = 0.45; break;
	case 5: Mixer->PlayClip(Any(Wet), StepLoudness, 0.95f, -0.14f, ForestBus::Body); AuditionWait = 0.45; break;
	case 6: Mixer->PlayClip(Any(Wade), StepLoudness * 0.75f, 1.f, 0.f, ForestBus::Body); break;
	case 7: Mixer->PlayClip(Any(Stone), StepLoudness, 0.8f, 0.f, ForestBus::Body); Mixer->Swish(1200.f, 0.35f, ClothLoudness * 2.5f, 0.f, ForestBus::Body); break;
	case 8: Mixer->Swish(1100.f, 0.18f, ClothLoudness, -0.5f, ForestBus::Body); AuditionWait = 0.4; break;
	case 9: Mixer->Swish(1300.f, 0.18f, ClothLoudness, 0.5f, ForestBus::Body); AuditionWait = 0.8; break;
	case 10: Mixer->Breath.store(BreathLoudness); Mixer->BreathRate.store(0.55f); AuditionWait = 5.0; break;
	case 11: Cue(this, EForestCue::MenuMove); AuditionWait = 0.5; break;
	case 12: Cue(this, EForestCue::MenuChoose); AuditionWait = 0.8; break;
	case 13: Cue(this, EForestCue::PageTurn); TypingLeft = 1.5; NextTick = 0.0; AuditionWait = 2.2; break;
	case 14: Mixer->Ping(587.3f, 0.5f, 0.15f * DeviceLoudness, -0.3f, ForestBus::Device); Mixer->Ping(880.f, 0.8f, 0.13f * DeviceLoudness, -0.3f, ForestBus::Device, 1.f, 0.f, 0.13f); break;
	case 15: Mixer->Ping(392.f, 1.1f, 0.13f * DeviceLoudness, -0.3f, ForestBus::Device, 0.84f); break;
	case 16: Mixer->CallHz[0].store(220.f); Mixer->CallPan[0].store(0.6f); Mixer->CallGain[0].store(CallLoudness * 0.6f); AuditionWait = 4.0; break; // her call, to the right, near
	case 17: Mixer->CallHz[0].store(220.f); Mixer->CallPan[0].store(0.6f); Mixer->CallGain[0].store(CallLoudness * 0.6f); Mixer->Fog.store(0.9f); AuditionWait = 4.0; break; // the same in thick fog
	case 18: Mixer->Creak(1.9f, WoodLoudness * 0.8f, -0.4f); AuditionWait = 2.6; break;
	case 19: Mixer->Ping(170.f, 0.13f, WoodLoudness, 0.3f, ForestBus::World, 0.7f, 0.85f); Mixer->Ping(540.f, 0.05f, WoodLoudness * 0.7f, 0.3f, ForestBus::World, 1.f, 0.9f, 0.018f); break;
	case 20: Mixer->Pressure.store(1.f); AuditionWait = 4.0; break; // the space closing
	case 21: { FForestDoor Fake; Fake.M = DoorM + 0.1; bDoorRising = false; const double Keep = DoorM; HandleDoor(Fake); DoorM = Keep; bDoorRising = false; AuditionWait = 5.0; break; } // the law changes itself
	case 22: Mixer->Warp.store(0.9f); AuditionWait = 3.0; break; // the ringing near the door
	case 23: Mixer->Warp.store(0.9f); Mixer->CutRinging(); AuditionWait = 2.0; break; // ...and it gone
	case 24: Mixer->OwnHz.store(240.f); Mixer->DoorHz.store(252.f); Mixer->OwnGain.store(0.5f * DeviceLoudness); Mixer->DoorGain.store(0.8f * DeviceLoudness); AuditionWait = 3.0; break; // off the note: beating
	case 25: Mixer->OwnHz.store(250.f); Mixer->DoorHz.store(252.f); Mixer->OwnGain.store(0.5f * DeviceLoudness); Mixer->DoorGain.store(0.8f * DeviceLoudness); AuditionWait = 3.0; break; // nearly on it
	case 26: Mixer->OwnHz.store(252.f); Mixer->DoorHz.store(252.f); Mixer->OwnGain.store(0.5f * DeviceLoudness); Mixer->DoorGain.store(0.8f * DeviceLoudness); AuditionWait = 3.0; break; // on it
	case 27: Mixer->Room.store(1.f); Mixer->PlayClip(Any(Stone), StepLoudness * 0.8f, 0.92f, 0.f, ForestBus::Body); AuditionWait = 2.0; break; // a step in the brick room
	default:
		AuditionStep = -1;
		UE_LOG(LogForest, Log, TEXT("Sound: the audition is over"));
		break;
	}
}

void AForestSound::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();

	if (!Walker.IsValid())
	{
		Walker = Cast<AForestWalker>(UGameplayStatics::GetPlayerPawn(this, 0));
	}
	if (!Device.IsValid() && Walker.IsValid())
	{
		Device = Walker->GetDevice();
	}
	if (!Edge.IsValid())
	{
		for (TActorIterator<AForestWall> It(World); It; ++It)
		{
			Edge = *It;
			break;
		}
	}
	{
		const FForestOptions& Set = Forest::Options();
		Mixer->Master.store(Volume * Set.Volume);
		Mixer->PartGain[ForestBus::Body].store(Set.Body);
		Mixer->PartGain[ForestBus::World].store(Set.Wood);
		Mixer->PartGain[ForestBus::Device].store(Set.Device);
	}

	// ---- for measuring
	if (RecordSeconds > 0.f && !bRecording)
	{
		Mixer->Record(RecordSeconds);
		bRecording = true;
		UE_LOG(LogForest, Log, TEXT("Sound: recording %.0f s"), RecordSeconds);
	}
	if (bRecording && Mixer->HasRecorded())
	{
		const FString Path = FPaths::ProjectSavedDir() / TEXT("ForestSound.wav");
		const bool bSaved = Mixer->SaveRecording(Path);
		UE_LOG(LogForest, Log, TEXT("Sound: %s %s"), bSaved ? TEXT("wrote") : TEXT("could not write"), *Path);
		bRecording = false;
		RecordSeconds = 0.f;
	}
	if (bAudition)
	{
		bAudition = false;
		AuditionStep = 0;
		AuditionWait = 0.5;
	}

	// ---- the keys of the device, while it takes down what she says
	const float Up = Device.IsValid() ? Device->GetRaise() : 0.f;
	if (TypingLeft > 0.0)
	{
		TypingLeft -= DeltaSeconds;
		if (Now >= NextTick)
		{
			NextTick = Now + FMath::FRandRange(0.05, 0.1);
			Mixer->Ping(FMath::FRandRange(2100.f, 2700.f), 0.014f, 0.16f * DeviceLoudness * (0.45f + 0.55f * Up), -0.35f, ForestBus::Device, 1.f, 0.5f);
		}
	}

	if (AuditionStep >= 0)
	{
		Audition(DeltaSeconds);
		return;
	}
	if (!Walker.IsValid())
	{
		return;
	}
	const UForestLink* Link = SoundLink(this);
	const bool bRoom = Walker->IsInRoom();
	const double Pace = Walker->GetStepAmount();

	// ---- the body: a footfall on every half turn of the step, cloth between
	const int64 HalfStep = FMath::FloorToInt64(Walker->GetStepPhase() / UE_DOUBLE_PI);
	if (HalfStep != LastHalfStep)
	{
		LastHalfStep = HalfStep;
		if (Pace > 0.12)
		{
			Step(Pace);
		}
	}
	const int64 Swing = FMath::FloorToInt64((Walker->GetStepPhase() + UE_DOUBLE_HALF_PI) / UE_DOUBLE_PI);
	if (Swing != LastSwing)
	{
		LastSwing = Swing;
		if (Pace > 0.12)
		{
			// the suit, as the arms pass
			Mixer->Swish(FMath::FRandRange(950.f, 1500.f), 0.17f, ClothLoudness * static_cast<float>(Pace), (Swing & 1) ? 0.5f : -0.5f, ForestBus::Body);
		}
	}
	const bool bTripping = Walker->IsTripping();
	if (bTripping && !bWasTripping)
	{
		// a foot caught: the stone, the cloth, and the breath knocked out
		Mixer->PlayClip(Any(Stone), StepLoudness * 1.5f, 0.8f, 0.f, ForestBus::Body);
		Mixer->Swish(1200.f, 0.35f, ClothLoudness * 2.5f, 0.f, ForestBus::Body);
		Gasp = 3.0;
	}
	bWasTripping = bTripping;
	const bool bBracing = Walker->IsBracing();
	if (bBracing && !bWasBracing)
	{
		// a hand put on bark
		Mixer->Ping(95.f, 0.12f, 0.3f, 0.45f, ForestBus::Body, 0.8f, 0.5f, 0.12f);
		Mixer->Swish(700.f, 0.28f, 0.2f, 0.45f, ForestBus::Body);
	}
	bWasBracing = bBracing;
	const bool bUp = Up > 0.15f;
	if (bUp != bWasUp)
	{
		// the arm coming up, or going down: sleeve, and the strap
		Mixer->Swish(1500.f, 0.3f, ClothLoudness * (bUp ? 1.6f : 1.1f), -0.5f, ForestBus::Body);
		if (bUp)
		{
			Mixer->Ping(2600.f, 0.02f, 0.06f * DeviceLoudness, -0.5f, ForestBus::Device, 1.f, 0.4f, 0.22f);
		}
		bWasUp = bUp;
	}

	// ---- the fog, and the space closing
	float Thick = 0.f;
	if (Edge.IsValid() && !bRoom)
	{
		const double SightCells = 3000.0 / FMath::Max(0.01, static_cast<double>(Edge->GetFogDensity())) / Forest::CellSize;
		Thick = static_cast<float>(1.0 - FMath::Clamp(SightCells / FMath::Max(1.0, static_cast<double>(Edge->FogMaxSightCells)), 0.0, 1.0));
	}
	Mixer->Fog.store(Thick);
	const bool bLive = Link && Link->GetSpace().bValid && !bOver && !bRoom;
	Mixer->Pressure.store(bLive ? static_cast<float>(FMath::Clamp(Link->GetSpace().Pressure, 0.0, 1.0)) * DroneLoudness : 0.f);
	Mixer->Room.store(bRoom ? 1.f : 0.f);
	Mixer->Hold.store(Device.IsValid() && Device->IsHeldClose() && !bRoom ? 1.f : 0.f);

	// ---- breath: hardly there, until the fog is close or the body has had a fright
	Gasp = FMath::Max(0.0, Gasp - DeltaSeconds);
	const double Close = FMath::Clamp((Thick - 0.55) / 0.4, 0.0, 1.0);
	const double Fright = FMath::Clamp(Gasp / 2.0, 0.0, 1.0);
	Mixer->Breath.store(static_cast<float>(FMath::Clamp(0.06 * Pace + 0.75 * Close + Fright, 0.0, 1.0)) * BreathLoudness);
	Mixer->BreathRate.store(static_cast<float>(0.27 + 0.3 * Pace + 0.25 * Close + 0.35 * Fright));

	// ---- the door: the ringing, and the two tones of the device
	Mixer->Warp.store(bRoom ? 0.f : Walker->GetWarp());
	if (Device.IsValid())
	{
		const bool bListening = Up > 0.3f && !Device->IsHeldClose();
		Mixer->OwnHz.store(170.f * FMath::Pow(2.f, Device->GetDial()));
		Mixer->DoorHz.store(170.f * FMath::Pow(2.f, Device->GetNote()));
		Mixer->OwnGain.store(bListening ? Up * 0.5f * DeviceLoudness : 0.f);
		Mixer->DoorGain.store(bListening ? Up * Device->GetPull() * FMath::Lerp(0.35f, 1.f, Device->GetAim()) * DeviceLoudness : 0.f);
	}

	// ---- Yasmine, where she waits
	for (int32 I = 0; I < UForestMixer::MaxCalls; ++I)
	{
		FCall& Call = Calls[I];
		float Loud = 0.f, Pan = 0.f;
		if (Call.bOn && !bRoom && !bOver)
		{
			const double Age = Now - Call.Since;
			if (Age > CallSeconds + 3.0)
			{
				Call.bOn = false;
			}
			else
			{
				float Near = 0.f;
				Place(Call.Cell, CallReachCells, Near, Pan);
				// It comes in, and thins as her wait runs out.
				const double Shape = FMath::Min(1.0, Age / 0.6) * FMath::Lerp(1.0, 0.35, FMath::Clamp(Age / CallSeconds, 0.0, 1.0));
				Loud = static_cast<float>(Shape) * Near * CallLoudness;
			}
		}
		Mixer->CallGain[I].store(Loud);
		Mixer->CallPan[I].store(Pan);
		Mixer->CallHz[I].store(Call.Hz);
	}

	// ---- the room beyond the door: she gathers, wetly, in front of the walker
	if (bRoom && !bWasInRoom)
	{
		Gather = 7.0;
		NextBlip = Now + 0.4;
	}
	bWasInRoom = bRoom;
	if (Gather > 0.0)
	{
		Gather -= DeltaSeconds;
		if (Now >= NextBlip)
		{
			const double Thin = FMath::Clamp(Gather / 7.0, 0.0, 1.0);
			NextBlip = Now + FMath::Lerp(0.3, 0.05, Thin) * FMath::FRandRange(0.6, 1.4);
			Mixer->Ping(FMath::FRandRange(70.f, 190.f), FMath::FRandRange(0.06f, 0.12f), FMath::FRandRange(0.06f, 0.12f), FMath::FRandRange(-0.25f, 0.25f), ForestBus::World, FMath::FRandRange(0.6f, 1.5f), 0.35f);
		}
	}
}
