#include "ForestDevice.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDoor.h"
#include "ForestLink.h"
#include "ForestWalker.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const FLinearColor Phosphor(0.22f, 1.f, 0.42f);
	const FLinearColor Amber(1.f, 0.6f, 0.12f);
	const FLinearColor Alarm(1.f, 0.16f, 0.08f);

	double TubeNoise(double N)
	{
		return FMath::Frac(FMath::Sin(N * 12.9898 + 78.233) * 43758.5453);
	}

	double TubeEase(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	UForestLink* TubeLink(const AActor* Actor)
	{
		const UGameInstance* GameInstance = Actor ? Actor->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}

	/** What the kin is doing, in the device's few words. */
	FString MoodWords(const FString& Mode)
	{
		if (Mode == TEXT("foraging")) return TEXT("IT IS THINKING");
		if (Mode == TEXT("sowing")) return TEXT("IT IS PLANTING");
		if (Mode == TEXT("rescuing")) return TEXT("IT IS COMING FOR YOU");
		if (Mode == TEXT("breathing")) return TEXT("IT HOLDS THE WALL");
		return TEXT("LISTENING");
	}

	/** Breaks a sentence into lines of at most Letters letters, at spaces where it can. */
	void Wrap(const FString& Text, int32 Letters, TArray<FString>& Lines)
	{
		TArray<FString> Words;
		Text.ParseIntoArray(Words, TEXT(" "), true);
		FString Line;
		for (FString& Word : Words)
		{
			// A word longer than a line (or a language without spaces) is cut.
			while (Word.Len() > Letters)
			{
				if (!Line.IsEmpty())
				{
					Lines.Add(Line);
					Line.Reset();
				}
				Lines.Add(Word.Left(Letters));
				Word.RightChopInline(Letters);
			}
			if (Line.Len() + (Line.IsEmpty() ? 0 : 1) + Word.Len() > Letters)
			{
				Lines.Add(Line);
				Line.Reset();
			}
			Line += (Line.IsEmpty() ? TEXT("") : TEXT(" ")) + Word;
		}
		if (!Line.IsEmpty())
		{
			Lines.Add(Line);
		}
	}
}

AForestDevice::AForestDevice()
{
	// The walker drives it (after its camera has moved), so it never ticks on its own.
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCanEverAffectNavigation(false);
	// It is a hand's breadth from the lamp: its shadow would black out half the forest.
	Body->SetCastShadow(false);
	Body->SetRelativeLocation(LoweredLocation);
	Body->SetVisibility(false);

	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Body);
	Glow->SetRelativeLocation(FVector(-1.4, 0.0, 7.0));
	Glow->bUseInverseSquaredFalloff = false;
	Glow->SetLightFalloffExponent(2.f);
	Glow->SetAttenuationRadius(70.f);
	Glow->SetIntensity(0.f);
	Glow->SetLightColor(Phosphor);
	Glow->SetCastShadows(false);
	Glow->SetVolumetricScatteringIntensity(0.f);

	DeviceMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Forest/Device/SM_WristDevice.SM_WristDevice")));
}

void AForestDevice::BeginPlay()
{
	Super::BeginPlay();

	if (UStaticMesh* Mesh = DeviceMesh.LoadSynchronous())
	{
		Body->SetStaticMesh(Mesh);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Device mesh %s is missing"), *DeviceMesh.ToString());
	}

	// The picture on the tube: drawn here, shown through the screen material.
	Screen = NewObject<UCanvasRenderTarget2D>(this);
	Screen->RenderTargetFormat = RTF_RGBA8_SRGB;
	Screen->ClearColor = FLinearColor(0.f, 0.003f, 0.001f, 1.f);
	// (It clears to ClearColor before each redraw by default.)
	Screen->OnCanvasRenderTargetUpdate.AddDynamic(this, &AForestDevice::Paint);
	Screen->InitAutoFormat(ScreenPixels, ScreenPixels);
	Screen->UpdateResource();

	const auto Tint = [this](const TCHAR* Slot) -> UMaterialInstanceDynamic*
	{
		const int32 Index = Body->GetMaterialIndex(FName(Slot));
		return Index == INDEX_NONE ? nullptr : Body->CreateDynamicMaterialInstance(Index);
	};
	const auto Solid = [](UMaterialInstanceDynamic* MID, const FLinearColor& Color, float Shine)
	{
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetScalarParameterValue(TEXT("Glow"), Shine);
		}
	};
	Solid(Tint(TEXT("CT_Case")), CaseColor, 0.f);
	Solid(Tint(TEXT("CT_Trim")), TrimColor, 0.f);
	Solid(Tint(TEXT("CT_Sleeve")), SleeveColor, 0.f);
	Solid(Tint(TEXT("CT_Glove")), GloveColor, 0.f);
	LampMID = Tint(TEXT("CT_Lamp"));
	Solid(LampMID, LampColor, 0.02f);
	ScreenMID = Tint(TEXT("CT_Screen"));
	if (ScreenMID)
	{
		ScreenMID->SetTextureParameterValue(TEXT("Screen"), Screen);
		ScreenMID->SetScalarParameterValue(TEXT("Brightness"), ScreenBrightness);
	}

	Note = FMath::FRandRange(0.15, 0.85);
	Mood = MoodWords(FString());

	if (UForestLink* Link = TubeLink(this))
	{
		Link->OnSnapshot.AddUObject(this, &AForestDevice::HandleSnapshot);
		Link->OnDoor.AddUObject(this, &AForestDevice::HandleDoor);
		Link->OnMind.AddUObject(this, &AForestDevice::HandleMind);
		Link->OnEvent.AddUObject(this, &AForestDevice::HandleEvent);
	}
}

void AForestDevice::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = TubeLink(this))
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnDoor.RemoveAll(this);
		Link->OnMind.RemoveAll(this);
		Link->OnEvent.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AForestDevice::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	// A new forest: nothing said yet, nothing measured, and the door (if any) on a note of its own.
	Waiting.Reset();
	Saying.Reset();
	SaidAt = -1000.0;
	Traced.Reset();
	bDoorWasThere = Snapshot.Door.M > 0.0;
	Retune();
}

void AForestDevice::Retune()
{
	// Somewhere else on the dial, far enough that it has to be found again.
	for (int32 Try = 0; Try < 8; ++Try)
	{
		const double Fresh = FMath::FRandRange(0.1, 0.9);
		if (FMath::Abs(Fresh - Note) > 0.14)
		{
			Note = Fresh;
			return;
		}
	}
	Note = Note < 0.5 ? Note + 0.3 : Note - 0.3;
}

void AForestDevice::HandleDoor(const FForestDoor& InDoor)
{
	const bool bThere = InDoor.M > 0.0;
	// Each time it jumps, and each time it comes back from nothing, it is on another note.
	if (InDoor.bJumped || (bThere && !bDoorWasThere))
	{
		Retune();
	}
	bDoorWasThere = bThere;
}

void AForestDevice::HandleMind(const FForestMind& Mind)
{
	Mood = MoodWords(Mind.Mode);
}

void AForestDevice::HandleEvent(const FString& Type, const TSharedRef<FJsonObject>& Msg)
{
	if (Type != TEXT("plant"))
	{
		return;
	}
	const TSharedPtr<FJsonObject>* Seed = nullptr;
	if (!Msg->TryGetObjectField(TEXT("seed"), Seed) || !Seed || !Seed->IsValid())
	{
		return;
	}
	FString Who;
	FString Text;
	(*Seed)->TryGetStringField(TEXT("who"), Who);
	(*Seed)->TryGetStringField(TEXT("text"), Text);
	if (Who != TEXT("ai") || Text.IsEmpty())
	{
		return;
	}
	bool bRescue = false;
	(*Seed)->TryGetBoolField(TEXT("rescue"), bRescue);
	// What it says while coming to free the walker goes to the front, marked.
	if (bRescue)
	{
		Waiting.Insert(TEXT("!") + Text, 0);
	}
	else
	{
		Waiting.Add(Text);
	}
	// The tube flares as it speaks: seen at the edge of the eye even with the arm down.
	Flash = 1.0;
}

void AForestDevice::Say(const FString& Text, bool bUrgentLine)
{
	if (Text.IsEmpty())
	{
		return;
	}
	Waiting.Add(bUrgentLine ? TEXT("!") + Text : Text);
	Flash = 1.0;
}

void AForestDevice::Read(const FString& Title, const TArray<FString>& InPages)
{
	Pages.Reset();
	for (const FString& Page : InPages)
	{
		if (!Page.TrimStartAndEnd().IsEmpty())
		{
			Pages.Add(Page);
		}
	}
	PageTitle = Title;
	PageIndex = 0;
	PageAt = GetWorld() ? GetWorld()->GetTimeSeconds() + 0.7 : 0.0; // the arm is still coming up
	Flash = 1.0;
}

void AForestDevice::TurnPage()
{
	if (!IsReading() || !GetWorld())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const double Whole = Pages[PageIndex].Len() / FMath::Max(1.f, ReadTypeSpeed);
	if (Now - PageAt < Whole)
	{
		// Still being typed: the first click only brings up the rest of it.
		PageAt = Now - Whole - 0.001;
		return;
	}
	if (Now - PageAt < Whole + 0.25)
	{
		return; // a second click in the same breath is not a page read
	}
	++PageIndex;
	PageAt = Now;
	if (PageIndex >= Pages.Num())
	{
		StopReading();
	}
}

void AForestDevice::Listen(float DeltaSeconds)
{
	const AForestWalker* Walker = Cast<AForestWalker>(GetOwner());
	if (!Door.IsValid())
	{
		for (TActorIterator<AForestDoor> It(GetWorld()); It; ++It)
		{
			if (!It->IsGhost())
			{
				Door = *It;
				break;
			}
		}
	}

	Pull = Door.IsValid() && !bQuiet ? Door->GetPull() : 0.0;
	Gain = 0.0;
	if (Pull > 0.0 && Walker)
	{
		// The aerial hears best what is straight ahead.
		const FVector2D Here = Walker->GetCellPosition();
		const FVector Heart = Door->GetHeart();
		const double Bearing = FMath::Atan2(Heart.Y / Forest::CellSize - Here.Y, Heart.X / Forest::CellSize - Here.X);
		Gain = FMath::Pow(FMath::Max(0.0, FMath::Cos(Bearing - Walker->GetHeading())), static_cast<double>(Beam));
	}
	Tuned = 1.0 - TubeEase(FMath::Abs(Dial - Note) / FMath::Max(0.005f, Bandwidth));
	// The marks do not jump: they swing up and fall back like a needle.
	Signal = FMath::FInterpTo(Signal, Pull * Tuned * Gain, static_cast<double>(DeltaSeconds), 6.0);
}

void AForestDevice::Sweep(double Now, float DeltaSeconds)
{
	const UForestLink* Link = TubeLink(this);
	const FForestSpace* Space = Link ? &Link->GetSpace() : nullptr;
	if (!Space || !Space->bValid || Space->R.Num() == 0 || bQuiet)
	{
		Traced.Reset();
		return;
	}
	const int32 Count = Space->R.Num();
	const auto Measure = [&](int32 Index)
	{
		return FMath::Max(0.0, Space->R[Index] + (TubeNoise(Index * 7.13 + FMath::FloorToDouble(Now * 3.0)) - 0.5) * 2.0 * TraceNoiseCells);
	};
	if (Traced.Num() != Count)
	{
		Traced.SetNum(Count);
		for (int32 I = 0; I < Count; ++I)
		{
			Traced[I] = Measure(I);
		}
		SweepAt = 0.0;
		SweepIndex = 0;
		return;
	}
	// One point after another, once round in SweepSeconds: whatever the wall did since, the trace has not caught up.
	SweepAt += DeltaSeconds / FMath::Max(0.2f, SweepSeconds) * Count;
	while (SweepAt >= 1.0)
	{
		SweepAt -= 1.0;
		SweepIndex = (SweepIndex + 1) % Count;
		Traced[SweepIndex] = Measure(SweepIndex);
	}
}

void AForestDevice::Drive(bool bRaise, double Notches, float DeltaSeconds)
{
	const double Now = GetWorld()->GetTimeSeconds();

	// The arm.
	const bool bReading = IsReading();
	Raise = FMath::FInterpTo(Raise, bRaise || bReading ? 1.0 : 0.0, static_cast<double>(DeltaSeconds), static_cast<double>(bReading ? RaiseSpeed * 0.45f : RaiseSpeed));
	Close = FMath::FInterpTo(Close, bReading ? 1.0 : 0.0, static_cast<double>(DeltaSeconds), 3.5);
	const double Up = TubeEase(Raise);
	const double Near = TubeEase(Close);
	const FQuat Low = FRotationMatrix::MakeFromXZ(LoweredAlong, LoweredFacing).ToQuat();
	const FQuat High = FRotationMatrix::MakeFromXZ(RaisedAlong, RaisedFacing).ToQuat();
	const FQuat Held = FRotationMatrix::MakeFromXZ(ReadAlong, ReadFacing).ToQuat();
	Body->SetRelativeLocationAndRotation(
		FMath::Lerp(FMath::Lerp(LoweredLocation, RaisedLocation, Up), ReadLocation, Near),
		FQuat::Slerp(FQuat::Slerp(Low, High, Up), Held, Near));
	const bool bShown = Raise > 0.02;
	if (Body->IsVisible() != bShown)
	{
		Body->SetVisibility(bShown);
	}

	// The dial turns whether or not anyone is looking at it.
	Dial = FMath::Clamp(Dial + Notches * NotchSize, 0.0, 1.0);
	Listen(DeltaSeconds);
	Sweep(Now, DeltaSeconds);

	// The words: the next one starts once the last has been up a moment.
	if (Waiting.Num() > 0 && (Saying.IsEmpty() || Now - SaidAt > 3.0 + Saying.Len() / FMath::Max(1.f, TypeSpeed)))
	{
		Saying = Waiting[0];
		Waiting.RemoveAt(0);
		bUrgent = Saying.StartsWith(TEXT("!"));
		if (bUrgent)
		{
			Saying.RightChopInline(1);
		}
		SaidAt = Now;
	}
	Flash = FMath::Max(0.0, Flash - DeltaSeconds / 1.6);

	// The tube's own light, and the lamp that comes on when the note is held.
	const bool bLocked = Tuned > 0.8 && Pull > 0.05;
	if (LampMID)
	{
		LampMID->SetScalarParameterValue(TEXT("Glow"), bLocked ? static_cast<float>(3.0 + 5.0 * Signal) : 0.02f);
	}
	Glow->SetIntensity(static_cast<float>(GlowIntensity * (Up * 0.6 + Flash * 1.4)));

	if (bShown && Screen)
	{
		SinceDraw += DeltaSeconds;
		if (SinceDraw >= 1.0 / FMath::Max(5.f, ScreenHz))
		{
			SinceDraw = 0.0;
			Screen->UpdateResource();
		}
	}
}

void AForestDevice::Paint(UCanvas* Canvas, int32 Width, int32 Height)
{
	if (!Canvas || !GetWorld())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// Everything is laid out on a 512 square and scaled to whatever the picture really is.
	const double Unit = Width / 512.0;
	const auto At = [Unit](double X, double Y) { return FVector2D(X * Unit, Y * Unit); };
	const auto Line = [&](const FVector2D& A, const FVector2D& B, double Thick, const FLinearColor& Color)
	{
		Canvas->K2_DrawLine(A, B, static_cast<float>(Thick * Unit), Color);
	};
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	const auto Words = [&](const FString& Text, double X, double Y, double Scale, const FLinearColor& Color)
	{
		if (Font)
		{
			Canvas->K2_DrawText(Font, Text, At(X, Y), FVector2D(Scale * Unit, Scale * Unit), Color, 0.f, FLinearColor::Black, FVector2D::ZeroVector, true, true, false, FLinearColor::Black);
		}
	};

	const AForestWalker* Walker = Cast<AForestWalker>(GetOwner());
	const UForestLink* Link = TubeLink(this);
	const FForestSpace* Space = Link ? &Link->GetSpace() : nullptr;
	const FLinearColor Dim = Phosphor * 0.16f;

	// ---------- a page to be read: nothing else is on the tube ----------
	if (IsReading() && Pages.IsValidIndex(PageIndex))
	{
		const FString& Page = Pages[PageIndex];
		const int32 Typed = FMath::Clamp(FMath::FloorToInt32((Now - PageAt) * ReadTypeSpeed), 0, Page.Len());
		Words(PageTitle, 256.0, 60.0, 1.0, Phosphor * 0.5f);
		Line(At(168.0, 84.0), At(344.0, 84.0), 1.0, Dim * 2.f);

		// The whole page is laid out first, so nothing moves as it is typed.
		TArray<FString> Paragraphs;
		Page.ParseIntoArray(Paragraphs, TEXT("\n"), false);
		TArray<FString> Lines;
		for (const FString& Paragraph : Paragraphs)
		{
			if (Paragraph.TrimStartAndEnd().IsEmpty())
			{
				Lines.Add(FString());
			}
			else
			{
				Wrap(Paragraph, ReadLetters, Lines);
			}
		}
		const double Pitch = 19.5 * ReadScale;
		double Y = 258.0 - (Lines.Num() - 1) * Pitch * 0.5;
		int32 Left = Typed;
		for (const FString& Whole : Lines)
		{
			if (Left <= 0)
			{
				break;
			}
			if (!Whole.IsEmpty() && Font)
			{
				const FVector2D Scale(WordScale * ReadScale * Unit, WordScale * ReadScale * Unit);
				const FVector2D Size = Canvas->K2_TextSize(Font, Whole, Scale);
				FString Shown = Whole.Left(Left);
				if (Left < Whole.Len() && FMath::Fmod(Now * 6.0, 2.0) < 1.0)
				{
					Shown += TEXT("_");
				}
				Canvas->K2_DrawText(Font, Shown, FVector2D(256.0 * Unit - Size.X * 0.5, Y * Unit), Scale, Phosphor, 0.f, FLinearColor::Black, FVector2D::ZeroVector, false, true, false, FLinearColor::Black);
			}
			Left -= Whole.Len() + 1;
			Y += Pitch;
		}
		Words(FString::Printf(TEXT("%d / %d"), PageIndex + 1, Pages.Num()), 256.0, 436.0, 1.0, Phosphor * 0.45f);
		if (Typed >= Page.Len() && FMath::Fmod(Now * 1.6, 1.0) < 0.62)
		{
			Words(TEXT("CLICK"), 256.0, 466.0, 1.1, Amber);
		}
		return;
	}

	// ---------- the trace ----------
	const FVector2D Centre(256.0, 166.0);
	const double Ring = 128.0;
	const double PerCell = Ring / FMath::Max(4.f, RangeCells);
	for (const double Cells : { 8.0, 16.0 })
	{
		const double Radius = Cells * PerCell;
		if (Radius >= Ring)
		{
			continue;
		}
		for (int32 I = 0; I < 48; ++I)
		{
			const double A = I / 48.0 * UE_DOUBLE_TWO_PI;
			const double B = (I + 1) / 48.0 * UE_DOUBLE_TWO_PI;
			Line(At(Centre.X + FMath::Cos(A) * Radius, Centre.Y + FMath::Sin(A) * Radius), At(Centre.X + FMath::Cos(B) * Radius, Centre.Y + FMath::Sin(B) * Radius), 1.0, Dim);
		}
	}
	Line(At(Centre.X - Ring, Centre.Y), At(Centre.X + Ring, Centre.Y), 1.0, Dim);
	Line(At(Centre.X, Centre.Y - Ring), At(Centre.X, Centre.Y + Ring), 1.0, Dim);

	if (Walker && Space && Space->bValid && Traced.Num() == Space->R.Num() && Traced.Num() > 2)
	{
		const FVector2D Here = Walker->GetCellPosition();
		const double Heading = Walker->GetHeading();
		const FVector2D Ahead(FMath::Cos(Heading), FMath::Sin(Heading));
		const FVector2D Right(-Ahead.Y, Ahead.X);
		// Red as the space nears collapse, like everything else that knows.
		const double Tight = FMath::Clamp((Space->REq - Space->Min) / 10.0, 0.0, 1.0);
		const FLinearColor Edge = FMath::Lerp(Alarm, Phosphor, static_cast<float>(Tight));
		const int32 Count = Traced.Num();
		const auto Place = [&](int32 Index, bool& bInside)
		{
			const double Theta = static_cast<double>(Index) / Count * UE_DOUBLE_TWO_PI;
			const FVector2D Off(Space->Cx + FMath::Cos(Theta) * Traced[Index] - Here.X, Space->Cy + FMath::Sin(Theta) * Traced[Index] - Here.Y);
			// The walker faces up the tube.
			FVector2D P(FVector2D::DotProduct(Off, Right) * PerCell, -FVector2D::DotProduct(Off, Ahead) * PerCell);
			const double Far = P.Size();
			bInside = Far <= Ring;
			if (!bInside)
			{
				P *= Ring / Far; // beyond the tube's reach: it lies along the rim
			}
			return Centre + P;
		};
		for (int32 I = 0; I < Count; ++I)
		{
			bool bA = false;
			bool bB = false;
			const FVector2D A = Place(I, bA);
			const FVector2D B = Place((I + 1) % Count, bB);
			// The stretch the sweep has just passed is brightest; the rest has been fading since.
			const double Age = static_cast<double>((SweepIndex - I + Count) % Count) / Count;
			const float Bright = static_cast<float>((bA && bB ? 1.0 : 0.35) * FMath::Lerp(1.0, 0.45, Age));
			Line(At(A.X, A.Y), At(B.X, B.Y), 2.2, Edge * Bright);
		}
		bool bIn = false;
		const FVector2D Beam2 = Place(SweepIndex, bIn);
		Line(At(Centre.X, Centre.Y), At(Beam2.X, Beam2.Y), 1.0, Phosphor * 0.35f);
	}
	else
	{
		Words(TEXT("NO TRACE"), Centre.X, Centre.Y - 40.0, 1.0, Dim * 3.f);
	}
	// The walker: a mark in the middle, pointing the way they face.
	Line(At(Centre.X, Centre.Y - 9.0), At(Centre.X - 6.0, Centre.Y + 6.0), 2.0, Phosphor);
	Line(At(Centre.X, Centre.Y - 9.0), At(Centre.X + 6.0, Centre.Y + 6.0), 2.0, Phosphor);
	Line(At(Centre.X - 6.0, Centre.Y + 6.0), At(Centre.X + 6.0, Centre.Y + 6.0), 2.0, Phosphor);

	Words(Mood, 256.0, 30.0, 0.8, Phosphor * 0.5f);

	// ---------- the words ----------
	if (!Saying.IsEmpty())
	{
		const int32 Typed = FMath::Clamp(FMath::FloorToInt32((Now - SaidAt) * TypeSpeed), 0, Saying.Len());
		TArray<FString> Lines;
		Wrap(Saying.Left(Typed), LineLetters, Lines);
		const bool bFresh = Now - SaidAt < FreshSeconds;
		const FLinearColor Ink = (bUrgent ? Amber : Phosphor) * (bFresh ? 1.f : 0.4f);
		const int32 Shown = FMath::Min(3, Lines.Num());
		for (int32 I = 0; I < Shown; ++I)
		{
			FString Text = Lines[Lines.Num() - Shown + I];
			// The mark that types: only on the last line, only while it is still typing or just after.
			if (I == Shown - 1 && Typed < Saying.Len() && FMath::Fmod(Now * 6.0, 2.0) < 1.0)
			{
				Text += TEXT("_");
			}
			Words(Text, 256.0, 312.0 + I * 24.0, WordScale, Ink);
		}
	}

	// ---------- the two waves ----------
	const double Mid = 410.0;
	const double Left = 112.0;
	const double Span = 288.0;
	const int32 Steps = 96;
	// How loud the door is to the aerial right now; with no door there is only hiss.
	const double Loud = 5.0 + 17.0 * Pull * FMath::Lerp(0.35, 1.0, Gain);
	const double Hiss = 7.0 * (1.0 - Pull) + 2.0;
	FVector2D LastOwn = FVector2D::ZeroVector;
	FVector2D LastHeard = FVector2D::ZeroVector;
	for (int32 I = 0; I <= Steps; ++I)
	{
		const double T = static_cast<double>(I) / Steps;
		const double Fade = FMath::Sin(T * UE_DOUBLE_PI); // both pinched at the ends, like a plucked string
		const FVector2D Own(Left + T * Span, Mid + 15.0 * Fade * FMath::Sin(T * UE_DOUBLE_TWO_PI * (3.0 + 9.0 * Dial) + Now * 2.2));
		const double Noise = (TubeNoise(I * 3.7 + FMath::FloorToDouble(Now * 24.0) * 1.3) - 0.5) * 2.0 * Hiss;
		const FVector2D Heard(Left + T * Span, Mid + Fade * (Loud * FMath::Sin(T * UE_DOUBLE_TWO_PI * (3.0 + 9.0 * Note) + Now * 2.2) + Noise));
		if (I > 0)
		{
			Line(At(LastOwn.X, LastOwn.Y), At(Own.X, Own.Y), 1.4, Phosphor * 0.55f);
			Line(At(LastHeard.X, LastHeard.Y), At(Heard.X, Heard.Y), 1.8, Amber * static_cast<float>(0.35 + 0.65 * Pull));
		}
		LastOwn = Own;
		LastHeard = Heard;
	}
	// The row of marks: how straight the walker faces what the dial is tuned to.
	const int32 Marks = 13;
	const int32 Lit = FMath::RoundToInt32(Signal * Marks);
	for (int32 I = 0; I < Marks; ++I)
	{
		const double X = 256.0 + (I - (Marks - 1) * 0.5) * 13.0;
		Line(At(X, 448.0), At(X, 462.0), 5.0, I < Lit ? Amber : Dim);
	}
	if (Tuned > 0.8 && Pull > 0.05)
	{
		Words(TEXT("HELD"), 256.0, 478.0, 0.75, Amber);
	}
}
