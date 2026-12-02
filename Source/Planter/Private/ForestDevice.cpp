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
#include "ForestOptions.h"
#include "ForestWalker.h"
#include "ForestWall.h"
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
		if (Mode == TEXT("foraging")) return Forest::Say(TEXT("YASMINE IS THINKING"), TEXT("YASMINE 在想"));
		if (Mode == TEXT("sowing")) return Forest::Say(TEXT("YASMINE IS PLANTING"), TEXT("YASMINE 在播种"));
		if (Mode == TEXT("rescuing")) return Forest::Say(TEXT("YASMINE IS REACHING FOR YOU"), TEXT("YASMINE 正朝你伸手"));
		if (Mode == TEXT("breathing")) return Forest::Say(TEXT("YASMINE HOLDS THE FOG BACK"), TEXT("YASMINE 在挡着雾"));
		return Forest::Say(TEXT("YASMINE IS LISTENING"), TEXT("YASMINE 在听"));
	}

	/** How much of a line a letter takes: a Chinese character (or its punctuation) is as wide as two Latin letters. */
	int32 LetterUnits(TCHAR Letter)
	{
		return Letter >= 0x2E80 ? 2 : 1;
	}

	int32 TextUnits(const FString& Text)
	{
		int32 Units = 0;
		for (const TCHAR Letter : Text)
		{
			Units += LetterUnits(Letter);
		}
		return Units;
	}

	/**
	 * Breaks a sentence into lines of at most Letters units. Latin words break at spaces; Chinese breaks between any two
	 * characters, but never so that a closing mark begins a line.
	 */
	void Wrap(const FString& Text, int32 Letters, TArray<FString>& Lines)
	{
		struct FPiece
		{
			FString Text;
			int32 Units = 0;
			bool bSpaceBefore = false;
		};
		TArray<FPiece> Pieces;
		const FString Closers(TEXT("，。！？、；：）」』”’…—"));
		FString Run;
		bool bSpace = false;
		const auto Push = [&Pieces](const FString& Word, bool bSpaceBefore)
		{
			FPiece Piece;
			Piece.Text = Word;
			Piece.Units = TextUnits(Word);
			Piece.bSpaceBefore = bSpaceBefore;
			Pieces.Add(MoveTemp(Piece));
		};
		for (const TCHAR Letter : Text)
		{
			if (Letter == TEXT(' '))
			{
				if (!Run.IsEmpty())
				{
					Push(Run, bSpace);
					Run.Reset();
				}
				bSpace = true;
				continue;
			}
			if (LetterUnits(Letter) > 1)
			{
				if (!Run.IsEmpty())
				{
					Push(Run, bSpace);
					Run.Reset();
					bSpace = false;
				}
				int32 Found = INDEX_NONE;
				if (Closers.FindChar(Letter, Found) && Pieces.Num() > 0)
				{
					Pieces.Last().Text.AppendChar(Letter);
					Pieces.Last().Units += 2;
				}
				else
				{
					Push(FString::Chr(Letter), bSpace);
				}
				bSpace = false;
				continue;
			}
			Run.AppendChar(Letter);
		}
		if (!Run.IsEmpty())
		{
			Push(Run, bSpace);
		}

		FString Line;
		int32 Used = 0;
		for (FPiece& Piece : Pieces)
		{
			// A single word longer than a line is cut.
			while (Piece.Units > Letters && Piece.Text.Len() > Letters)
			{
				if (!Line.IsEmpty())
				{
					Lines.Add(Line);
					Line.Reset();
					Used = 0;
				}
				Lines.Add(Piece.Text.Left(Letters));
				Piece.Text.RightChopInline(Letters);
				Piece.Units = TextUnits(Piece.Text);
			}
			int32 Gap = !Line.IsEmpty() && Piece.bSpaceBefore ? 1 : 0;
			if (Used + Gap + Piece.Units > Letters && !Line.IsEmpty())
			{
				Lines.Add(Line);
				Line.Reset();
				Used = 0;
				Gap = 0;
			}
			if (Gap)
			{
				Line.AppendChar(TEXT(' '));
			}
			Line += Piece.Text;
			Used += Gap + Piece.Units;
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
	Solid(Tint(TEXT("CT_Skin")), SkinColor, 0.f);
	Solid(Tint(TEXT("CT_Shirt")), CuffColor, 0.f);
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
	Felt.Reset();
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
	if (Type == TEXT("answer"))
	{
		// Each thing she sows is a call. The walker came to it, or the wait ran out: the device says which, for a moment.
		bool bCame = false;
		Msg->TryGetBoolField(TEXT("ok"), bCame);
		Felt = bCame ? Forest::Say(TEXT("YASMINE FELT YOU COME"), TEXT("YASMINE 感觉到你来了")) : Forest::Say(TEXT("YASMINE WAITED. YOU DID NOT COME"), TEXT("YASMINE 等过了。你没有来"));
		bFeltCame = bCame;
		FeltAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		Flash = FMath::Max(Flash, bCame ? 0.8 : 0.35);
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

void AForestDevice::ShowMenu(const FString& Title, const TArray<FString>& Items, int32 Selected, const FString& Hint, const FString& Under)
{
	MenuNote = Under;
	MenuTitle = Title;
	MenuItems = Items;
	MenuIndex = Items.Num() > 0 ? FMath::Clamp(Selected, 0, Items.Num() - 1) : 0;
	MenuHint = Hint;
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

void AForestDevice::Drive(bool bRaise, double Notches, float DeltaSeconds)
{
	const double Now = GetWorld()->GetTimeSeconds();

	// The arm.
	const bool bReading = IsHeldClose();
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

	// How far one can see, against the furthest one ever can.
	if (!Edge.IsValid())
	{
		for (TActorIterator<AForestWall> It(GetWorld()); It; ++It)
		{
			Edge = *It;
			break;
		}
	}
	if (Edge.IsValid())
	{
		// The space's own fog, not the air the door clears round itself: this bar is not a way to find the door.
		const double SightCells = Edge->GetRuleSightCells();
		const double Thick = 1.0 - FMath::Clamp(SightCells / FMath::Max(1.0, static_cast<double>(Edge->FogMaxSightCells)), 0.0, 1.0);
		Fog = FMath::FInterpTo(Fog, Thick, static_cast<double>(DeltaSeconds), 2.0);
	}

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

	const FLinearColor Dim = Phosphor * 0.16f;

	// ---------- a list to choose from: the game's menu is this device ----------
	if (IsMenu())
	{
		Words(MenuTitle, 256.0, 92.0, 1.7, Phosphor * 0.85f);
		Line(At(150.0, 124.0), At(362.0, 124.0), 1.0, Dim * 2.f);
		// As many lines as the tube has room for; a longer list scrolls, keeping the hand's line near the middle.
		// (one fewer when there is a note to be read under them)
		const int32 Room = MenuNote.IsEmpty() ? 6 : 5;
		const int32 Count = MenuItems.Num();
		const int32 Shown = FMath::Min(Count, Room);
		const int32 First = Count > Room ? FMath::Clamp(MenuIndex - Room / 2, 0, Count - Room) : 0;
		const double Pitch = Count > 4 ? 44.0 : 50.0;
		const double Full = WordScale * (Count > 4 ? 1.35 : 1.5);
		double Y = (MenuNote.IsEmpty() ? 262.0 : 240.0) - (Shown - 1) * Pitch * 0.5;
		for (int32 I = First; I < First + Shown; ++I)
		{
			const bool bChosen = I == MenuIndex;
			// The tube is round: a line has less room the further it is from the middle, and is written smaller to fit.
			const double Across = 2.0 * FMath::Sqrt(FMath::Max(1.0, FMath::Square(232.0) - FMath::Square(Y - 256.0))) - 64.0;
			double Scale = Full;
			if (Font)
			{
				const double Wide = Canvas->K2_TextSize(Font, MenuItems[I], FVector2D(Scale * Unit, Scale * Unit)).X / Unit;
				if (Wide > Across)
				{
					Scale *= Across / Wide;
				}
			}
			Words(MenuItems[I], 256.0, Y, Scale, bChosen ? Phosphor : Phosphor * 0.3f);
			if (bChosen && Font)
			{
				// a mark each side of the one the hand is on
				const double Half = Canvas->K2_TextSize(Font, MenuItems[I], FVector2D(Scale * Unit, Scale * Unit)).X / Unit * 0.5 + 16.0;
				const double Blink = 0.6 + 0.4 * FMath::Sin(Now * 5.0);
				Line(At(256.0 - Half - 10.0, Y), At(256.0 - Half, Y), 4.0, Amber * static_cast<float>(Blink));
				Line(At(256.0 + Half, Y), At(256.0 + Half + 10.0, Y), 4.0, Amber * static_cast<float>(Blink));
			}
			Y += Pitch;
		}
		// More above or below than is shown.
		if (First > 0)
		{
			Words(TEXT("^"), 256.0, 134.0, 0.7, Phosphor * 0.5f);
		}
		if (First + Shown < Count)
		{
			Words(TEXT("v"), 256.0, MenuNote.IsEmpty() ? 404.0 : 358.0, 0.8, Phosphor * 0.5f);
		}
		if (!MenuNote.IsEmpty())
		{
			double Scale = 1.25;
			if (Font)
			{
				const double Wide = Canvas->K2_TextSize(Font, MenuNote, FVector2D(Scale * Unit, Scale * Unit)).X / Unit;
				Scale *= FMath::Min(1.0, 340.0 / FMath::Max(1.0, Wide));
			}
			Words(MenuNote, 256.0, 402.0, Scale, Amber * 0.9f);
		}
		Words(MenuHint, 256.0, 452.0, 0.8, Phosphor * 0.4f);
		return;
	}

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
		// (Once the whole page has been typed, all of it shows: lines broken where there was no space to count.)
		int32 Left = Typed >= Page.Len() ? MAX_int32 / 2 : Typed;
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
			Words(Forest::UsingPad() ? Forest::Say(TEXT("PRESS A"), TEXT("按 A")) : Forest::Say(TEXT("CLICK"), TEXT("点击")), 256.0, 466.0, 1.1, Amber);
		}
		return;
	}

	// The line at the top: what she is doing; or, for a few seconds, whether she felt the walker come to what she sowed.
	if (!Felt.IsEmpty() && Now - FeltAt < FeltSeconds)
	{
		Words(Felt, 256.0, 44.0, 0.85, bFeltCame ? Phosphor : Amber * 0.9f);
	}
	else
	{
		Words(Mood, 256.0, 44.0, 0.85, Phosphor * 0.5f);
	}
	Line(At(176.0, 64.0), At(336.0, 64.0), 1.0, Dim * 2.f);

	// ---------- what she says: large, in the middle of the tube ----------
	if (!Saying.IsEmpty() && Font)
	{
		const int32 Typed = FMath::Clamp(FMath::FloorToInt32((Now - SaidAt) * TypeSpeed), 0, Saying.Len());
		TArray<FString> Lines;
		Wrap(Saying, ReadLetters, Lines);
		// (A sentence too long for the tube loses its beginning, not its end.)
		const int32 Most = 6;
		int32 Skipped = 0;
		while (Lines.Num() > Most)
		{
			Skipped += Lines[0].Len() + 1;
			Lines.RemoveAt(0);
		}
		const bool bFresh = Now - SaidAt < FreshSeconds;
		const FLinearColor Ink = (bUrgent ? Amber : Phosphor) * (bFresh ? 1.f : 0.4f);
		const FVector2D Scale(WordScale * ReadScale * Unit, WordScale * ReadScale * Unit);
		const double Pitch = 19.5 * ReadScale;
		double Y = 190.0 - (Lines.Num() - 1) * Pitch * 0.5;
		int32 Left = Typed >= Saying.Len() ? MAX_int32 / 2 : Typed - Skipped;
		for (const FString& Whole : Lines)
		{
			if (Left <= 0)
			{
				break;
			}
			const FVector2D Size = Canvas->K2_TextSize(Font, Whole, Scale);
			FString Shown = Whole.Left(Left);
			if (Left < Whole.Len() && FMath::Fmod(Now * 6.0, 2.0) < 1.0)
			{
				Shown += TEXT("_");
			}
			Canvas->K2_DrawText(Font, Shown, FVector2D(256.0 * Unit - Size.X * 0.5, Y * Unit), Scale, Ink, 0.f, FLinearColor::Black, FVector2D::ZeroVector, false, true, false, FLinearColor::Black);
			Left -= Whole.Len() + 1;
			Y += Pitch;
		}
	}

	// ---------- the fog: one bar ----------
	{
		const int32 Cells = 22;
		const int32 Lit = bQuiet ? 0 : FMath::RoundToInt32(Fog * Cells);
		// It goes red as the last of the sight goes.
		const FLinearColor Full = FMath::Lerp(Phosphor, Alarm, static_cast<float>(FMath::Clamp((Fog - 0.6) / 0.3, 0.0, 1.0)));
		for (int32 I = 0; I < Cells; ++I)
		{
			const double X = 256.0 + (I - (Cells - 1) * 0.5) * 11.0;
			Line(At(X, 328.0), At(X, 346.0), 6.0, I < Lit ? Full : Dim);
		}
		Words(Forest::Say(TEXT("FOG"), TEXT("雾")), 256.0, 362.0, 0.7, Phosphor * 0.45f);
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
		Words(Forest::Say(TEXT("HELD"), TEXT("对上了")), 256.0, 478.0, 0.75, Amber);
	}
}
