// Everything the game sounds like.
//
// It is all one stereo stream, made here: a small mixer (UForestMixer, a synth component) into which the few recordings
// the game has (footsteps, from the project's Audio folder, read as plain wav files) and everything else, which is
// made by arithmetic (the device, Yasmine's calls, the fog, the door, cloth, breath, wood), are summed, and which then
// treats the sum the way a small microphone on a chest camera would: a narrow band, squashed, clipping when loud, its
// own hiss coming up when nothing else is there.
//
// The sound has three jobs that the picture cannot do:
//   where Yasmine has just sown is heard, at that place, for as long as she waits there to be answered;
//   the fog is heard: the thicker it is, the duller and nearer everything in the wood sounds, and a low tone comes
//     in as the space closes;
//   the moment the secret law changes itself is heard, from no direction (it is also when the door begins to show).
//
// AForestSound decides what is sounded and when, from what the server sends and what the walker does. It decides
// nothing else: like every other actor here, it only shows (sounds) what is so.
//
// There is no music.

#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Containers/Queue.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include <atomic>
#include "ForestSound.generated.h"

class AForestDevice;
class AForestDoor;
class AForestWalker;
class AForestWall;
class FJsonObject;
class UForestLink;

/** The short sounds the rest of the game may ask for by name (AForestSound::Cue). */
enum class EForestCue : uint8
{
	MenuMove,
	MenuChoose,
	PageTurn,
};

/** Which part of the mix a sound belongs to. */
namespace ForestBus
{
	/** The walker's own body: close to the microphone, never dulled by fog. */
	constexpr int32 Body = 0;
	/** Out in the wood: dulled by fog, quieter with distance. */
	constexpr int32 World = 1;
	/** The device on the wrist. */
	constexpr int32 Device = 2;
	constexpr int32 Count = 3;
}

/** The mixer. Everything in it happens on the audio thread; the game thread talks to it through a queue and a few numbers. */
UCLASS(ClassGroup = Forest)
class PLANTER_API UForestMixer : public USynthComponent
{
	GENERATED_BODY()

public:
	UForestMixer(const FObjectInitializer& ObjectInitializer);

	/** Before Start(): a recording, mono, at Rate samples a second. Returns its number. */
	int32 AddClip(TArray<float>&& Samples, int32 Rate);

	/** Pan is -1 (left) .. 1 (right). Pitch 1 plays it as recorded. */
	void PlayClip(int32 Clip, float Gain, float Pitch, float Pan, int32 Bus);

	/**
	 * A struck tone: Hz, dying away over about Seconds. Glide is what the pitch has been multiplied by when it has
	 * died (1 = steady). Noise 0..1 is how much of it is hiss instead of tone. After waits before it sounds.
	 */
	void Ping(float Hz, float Seconds, float Gain, float Pan, int32 Bus, float Glide = 1.f, float Noise = 0.f, float After = 0.f);

	/** Wood under strain: a slow run of ticks that quickens, through the hollow of a trunk. */
	void Creak(float Seconds, float Gain, float Pan);

	/** A hiss of cloth or of breath: band-limited noise that swells and goes. */
	void Swish(float Hz, float Seconds, float Gain, float Pan, int32 Bus);

	/** The law changed itself: everything that holds a pitch sags for a moment. */
	void Sag();

	/** The door is gone from where it was: the ringing it made is cut dead, and comes back slowly. */
	void CutRinging();

	// What is so right now (set by the game thread, read by the audio thread).
	/** 0 clear .. 1 nothing to be seen: dulls the wood. */
	std::atomic<float> Fog{ 0.f };
	/** 0..1: how hard the space is closing. A low tone. */
	std::atomic<float> Pressure{ 0.f };
	/** 0..1: how strongly the picture bends toward the door. A ringing in the ears. */
	std::atomic<float> Warp{ 0.f };
	/** The device's own tone and the door's, as heard through the device: pitches in Hz and loudness 0..1. */
	std::atomic<float> OwnHz{ 220.f };
	std::atomic<float> DoorHz{ 220.f };
	std::atomic<float> OwnGain{ 0.f };
	std::atomic<float> DoorGain{ 0.f };
	/** Breathing: how loud (0..1) and how many breaths a second. */
	std::atomic<float> Breath{ 0.f };
	std::atomic<float> BreathRate{ 0.3f };
	/** 0..1: the world held still (a menu or a page is up): the wood and the body fall away. */
	std::atomic<float> Hold{ 0.f };
	/** 0 in the forest, 1 in the brick room. */
	std::atomic<float> Room{ 0.f };
	/** 0..1: the space has closed. Everything but breath goes. */
	std::atomic<float> Gone{ 0.f };
	std::atomic<float> Master{ 0.8f };
	/** How loud each part of the mix is, 0..1 (ForestBus): the player's own settings. */
	std::atomic<float> PartGain[ForestBus::Count] = { 1.f, 1.f, 1.f };

	/** Yasmine's sowings, while she waits at them: loudness 0..1, where (-1..1), and pitch. */
	static constexpr int32 MaxCalls = 4;
	std::atomic<float> CallGain[MaxCalls];
	std::atomic<float> CallPan[MaxCalls];
	std::atomic<float> CallHz[MaxCalls];

	/** Keeps the next so many seconds of what is put out, to be written as a wav (for measuring: nobody hears it). */
	void Record(float Seconds);
	bool HasRecorded() const { return RecordFrames.load() > 0 && RecordAt.load() >= RecordFrames.load(); }
	bool SaveRecording(const FString& Path);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	struct FCommand
	{
		enum EType : uint8 { Clip, Tone, Wood, Cloth, Law, Cut } Type = Clip;
		int32 Index = 0;
		int32 Bus = 0;
		float A = 0.f, B = 0.f, C = 0.f, D = 0.f, E = 0.f, F = 0.f, G = 0.f;
	};
	TQueue<FCommand, EQueueMode::Mpsc> Commands;

	struct FClip
	{
		TArray<float> Samples;
		int32 Rate = 48000;
	};
	TArray<FClip> Clips;

	// ---- audio thread only below ----
	struct FBiquad
	{
		float B0 = 1.f, B1 = 0.f, B2 = 0.f, A1 = 0.f, A2 = 0.f, Z1 = 0.f, Z2 = 0.f;
		void Band(float Hz, float Q, float Rate);
		void Low(float Hz, float Q, float Rate);
		void High(float Hz, float Q, float Rate);
		float Run(float X)
		{
			const float Y = B0 * X + Z1;
			Z1 = B1 * X - A1 * Y + Z2;
			Z2 = B2 * X - A2 * Y;
			return Y;
		}
	};
	struct FClipVoice { int32 Clip = -1; double At = 0.0; double Step = 1.0; float Left = 0.f, Right = 0.f; int32 Bus = 0; };
	struct FToneVoice { bool bOn = false; int32 Wait = 0; float Phase = 0.f, Hz = 0.f, Glide = 1.f, Amp = 0.f, Fall = 0.f, Noise = 0.f, Left = 0.f, Right = 0.f; int32 Bus = 0; };
	struct FWoodVoice { bool bOn = false; float Phase = 0.f, Rate = 0.f, RateUp = 0.f, Amp = 0.f, Left = 0.f, Right = 0.f; int32 Frames = 0, Total = 1; FBiquad One, Two; };
	struct FClothVoice { bool bOn = false; int32 At = 0, Total = 1; float Gain = 0.f, Left = 0.f, Right = 0.f; int32 Bus = 0; FBiquad Colour; };

	float Hiss();
	void Take(const FCommand& Command);

	float Rate = 48000.f;
	uint32 Seed = 0x2545F491u;
	static constexpr int32 MaxClipVoices = 20;
	static constexpr int32 MaxToneVoices = 28;
	static constexpr int32 MaxWoodVoices = 4;
	static constexpr int32 MaxClothVoices = 8;
	FClipVoice ClipVoices[MaxClipVoices];
	FToneVoice ToneVoices[MaxToneVoices];
	FWoodVoice WoodVoices[MaxWoodVoices];
	FClothVoice ClothVoices[MaxClothVoices];

	double Clock = 0.0;
	float CallPhase[MaxCalls][2] = {};
	float CallNow[MaxCalls] = {};
	float CallPanNow[MaxCalls] = {};
	float OwnPhase = 0.f, DoorPhase = 0.f, OwnNow = 0.f, DoorNow = 0.f;
	float DronePhase[2] = {}, RingPhase[2] = {}, HumPhase[2] = {};
	float PressureNow = 0.f, WarpNow = 0.f, HoldNow = 0.f, RoomNow = 0.f, GoneNow = 0.f, FogNow = 0.f;
	float SagNow = 0.f, CutNow = 0.f;
	float BreathPhase = 0.f, BreathNow = 0.f;
	FBiquad BreathColour, DroneColour, MicHigh[2], MicLow[2];
	float WorldLow[2] = {};
	float Envelope = 0.f;
	TArray<float> Slap[2];
	int32 SlapAt = 0;

	TArray<float> Recorded;
	std::atomic<int32> RecordFrames{ 0 };
	std::atomic<int32> RecordAt{ 0 };
};

UCLASS()
class PLANTER_API AForestSound : public AActor
{
	GENERATED_BODY()

public:
	AForestSound();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** A short sound, asked for by name from anywhere (the menu, the pages). Does nothing if there is no sound actor. */
	static void Cue(const UObject* WorldContext, EForestCue Which);

	/** Everything, 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1.5))
	float Volume = 0.8f;

	/** (0.3 was "a bit too heavy" to the author's ear, 2026-11-25: quieter now, and the thump taken out, see StepThinHz.) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 0))
	float StepLoudness = 0.2f;

	/**
	 * Footsteps lose what they have below this many Hz when they are read in: the recordings have a thump near
	 * 50 Hz that made every step land like a boot. 0 leaves them as recorded. Read at begin play.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 0))
	float StepThinHz = 230.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 0))
	float ClothLoudness = 0.12f;

	/** Breathing is hardly there in the open. It comes up when the fog is close, and after a stumble. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 0))
	float BreathLoudness = 0.45f;

	/** Yasmine's sowing, heard where she sowed: how loud at arm's length, and how many cells away it is last heard. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Yasmine", meta = (ClampMin = 0))
	float CallLoudness = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Yasmine", meta = (ClampMin = 2))
	float CallReachCells = 20.f;

	/** She waits this long at a sowing (the server's answerWindow): the call thins over it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Yasmine", meta = (ClampMin = 1))
	float CallSeconds = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Device", meta = (ClampMin = 0))
	float DeviceLoudness = 0.5f;

	/** The low tone of the space closing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0))
	float DroneLoudness = 1.f;

	/** Trees coming up and coming down are heard this near (cells). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Wood", meta = (ClampMin = 1))
	float WoodReachCells = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Wood", meta = (ClampMin = 0))
	float WoodLoudness = 0.35f;

	/**
	 * Testing aid: set to a number of seconds and what the mixer puts out for that long is written to
	 * Saved/ForestSound.wav (then this goes back to 0). Sound cannot be looked at any other way.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	float RecordSeconds = 0.f;

	/** Testing aid: sounds every kind of sound the game has, one after another (once; it clears itself). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	bool bAudition = false;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UForestMixer> Mixer;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleDoor(const FForestDoor& Door);
	void HandleDiff(int32 Gen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births);
	void HandleOver(const FForestOver& Over);
	void HandleEvent(const FString& Type, const TSharedRef<FJsonObject>& Msg);

	void LoadClips();
	int32 Any(const TArray<int32>& Of);
	/** Where something in the wood is against the walker: how loud it should be (0..1) and where (-1..1). */
	void Place(const FVector2D& Cell, float ReachCells, float& OutGain, float& OutPan) const;
	void Step(double Amount);
	void Audition(float DeltaSeconds);

	TWeakObjectPtr<AForestWalker> Walker;
	TWeakObjectPtr<AForestDevice> Device;
	TWeakObjectPtr<AForestWall> Edge;

	TArray<int32> Leaf, Soil, Wet, Wade, Stone, Gravel;

	struct FCall
	{
		bool bOn = false;
		int32 Seed = 0;
		FVector2D Cell = FVector2D::ZeroVector;
		double Since = 0.0;
		float Hz = 220.f;
	};
	FCall Calls[UForestMixer::MaxCalls];

	int64 LastHalfStep = 0;
	int64 LastSwing = 0;
	double DoorM = 0.0;
	bool bDoorRising = false;
	bool bWasTripping = false;
	bool bWasBracing = false;
	bool bWasUp = false;
	bool bWasInRoom = false;
	bool bOver = false;
	double TypingLeft = 0.0;
	double NextTick = 0.0;
	double NextCreak = 0.0;
	double NextCrack = 0.0;
	double Gasp = 0.0;
	double Gather = 0.0;
	double NextBlip = 0.0;
	int32 AuditionStep = -1;
	double AuditionWait = 0.0;
	bool bRecording = false;
};
