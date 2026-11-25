#include "ForestWalker.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDevice.h"
#include "ForestDoor.h"
#include "ForestGround.h"
#include "ForestLink.h"
#include "ForestSound.h"
#include "ForestTrees.h"
#include "ForestWall.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	/** How far inside the wall the walker must stay, and where the wall puts them back (cells). */
	constexpr double WallMargin = 0.3;
	constexpr double WallPushBack = 0.4;

	UForestLink* GetLink(const AActor* Actor)
	{
		const UGameInstance* GameInstance = Actor ? Actor->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}
}

AForestWalker::AForestWalker()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// A camera worn on the chest. It does not follow the aim rigidly: UpdateCamera() places it every frame.
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetRelativeLocation(FVector(0.0, 0.0, CameraHeight));
	Camera->bUsePawnControlRotation = false;
	Camera->SetFieldOfView(118.f);

	// The lamp is part of the camera unit, just beside the lens, so it shakes with it.
	// No inverse-square falloff, and no physical units. Tried twice (2026-11-24): with a real falloff a trunk at
	// arm's length burns out to a white disc, and the auto exposure then crushes everything else to black.
	Torch = CreateDefaultSubobject<USpotLightComponent>(TEXT("Torch"));
	Torch->SetupAttachment(Camera);
	Torch->SetRelativeLocation(FVector(4.0, 9.0, -5.0));
	Torch->bUseInverseSquaredFalloff = false;
	Torch->SetLightFalloffExponent(2.5f);
	Torch->SetIntensity(2.5f);
	Torch->SetLightColor(FLinearColor(1.f, 0.95f, 0.86f));
	Torch->SetInnerConeAngle(14.f);
	Torch->SetOuterConeAngle(42.f);
	Torch->SetAttenuationRadius(1900.f);
	Torch->SetCastShadows(true);
	// Only matters when the edge runs volumetric fog (off by default); then UpdateCamera() sets it every frame.
	Torch->SetVolumetricScatteringIntensity(0.f);

	LensMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_BodycamLens.M_BodycamLens")));
	WarpMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_DoorWarp.M_DoorWarp")));

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	// Yasmine speaks first. She does not send the walker after anything: she is looking for them, and says so.
	Briefing = {
		TEXT("It is Yasmine.\n\nYou made me. You may not remember."),
		TEXT("I cannot see you in this fog.\n\nI only feel where you step."),
		TEXT("I am looking for you.\n\nI think you are looking for me."),
		TEXT("When I plant, I wait.\n\nCome to where the young trees rise, and I will feel you there."),
		TEXT("Walk: W A S D.\nLook: the mouse.\n\nWhen you stand still the fog closes in, and I lose you."),
		TEXT("This set on your wrist is how I reach you.\n\nHold RIGHT MOUSE to raise it. My words come up here."),
		TEXT("The bar shows how thick the fog is around you.\n\nWhere something is planted, it gives way a little."),
		TEXT("There is something else in this wood.\n\nIt is not me. I do not know what it wants with you."),
		TEXT("The WHEEL (or Q and E) tunes this set to it.\n\nWhen the two waves meet, turn yourself. The marks fill toward it."),
		TEXT("I will be here.\n\nWalk."),
	};
	BriefingChinese = {
		TEXT("我是 Yasmine。\n\n是你造了我。你也许不记得了。"),
		TEXT("这片雾里我看不见你。\n\n我只感觉得到你落脚的地方。"),
		TEXT("我在找你。\n\n我想，你也在找我。"),
		TEXT("我种下什么，就在那里等。\n\n到幼树长起来的地方来，我会感觉到你。"),
		TEXT("走：W A S D。\n看：鼠标。\n\n你一站住，雾就合拢，我就找不到你了。"),
		TEXT("你腕上这台机器，是我够到你的办法。\n\n按住鼠标右键把它抬起来。我的话会出现在这里。"),
		TEXT("那条横格，是你身边的雾有多浓。\n\n哪里种下了东西，雾就让开一点。"),
		TEXT("这林子里还有别的东西。\n\n它不是我。我不知道它要你什么。"),
		TEXT("滚轮（或 Q、E）把这台机器对准它。\n\n两条波叠在一起的时候，转身。刻度会朝它亮起来。"),
		TEXT("我会在这里。\n\n走吧。"),
	};
}

void AForestWalker::BeginPlay()
{
	Super::BeginPlay();

	Camera->SetRelativeLocation(FVector(0.0, 0.0, CameraHeight));

	// A small, cheap sensor behind a wide lens.
	FPostProcessSettings& Lens = Camera->PostProcessSettings;
	Lens.bOverride_VignetteIntensity = true;
	Lens.VignetteIntensity = 0.45f;
	Lens.bOverride_SceneFringeIntensity = true;
	Lens.SceneFringeIntensity = 2.5f;
	Lens.bOverride_FilmGrainIntensity = true;
	Lens.FilmGrainIntensity = 0.5f;
	Lens.bOverride_BloomIntensity = true;
	Lens.BloomIntensity = 1.1f;
	Lens.bOverride_MotionBlurAmount = true;
	Lens.MotionBlurAmount = 0.3f;
	Lens.bOverride_MotionBlurMax = true;
	Lens.MotionBlurMax = 3.f;
	// Exposure may breathe a little, slowly, but stays close to one level: a wide range let one bright patch
	// of lit bark black out the rest of the frame.
	Lens.bOverride_AutoExposureMethod = true;
	Lens.AutoExposureMethod = AEM_Histogram;
	Lens.bOverride_AutoExposureMinBrightness = true;
	Lens.AutoExposureMinBrightness = ExposureRange.X;
	Lens.bOverride_AutoExposureMaxBrightness = true;
	Lens.AutoExposureMaxBrightness = ExposureRange.Y;
	Lens.bOverride_AutoExposureSpeedUp = true;
	Lens.AutoExposureSpeedUp = 1.6f;
	Lens.bOverride_AutoExposureSpeedDown = true;
	Lens.AutoExposureSpeedDown = 0.6f;
	// Flat, slightly cold video colour.
	Lens.bOverride_ColorSaturation = true;
	Lens.ColorSaturation = FVector4(0.84, 0.87, 0.9, 1.0);
	Lens.bOverride_ColorContrast = true;
	Lens.ColorContrast = FVector4(1.06, 1.06, 1.06, 1.0);

	// The door's pull bends the picture before the lens does, so the lens bends the bending too.
	if (UMaterialInterface* Material = WarpMaterial.IsNull() ? nullptr : WarpMaterial.LoadSynchronous())
	{
		WarpMID = UMaterialInstanceDynamic::Create(Material, this);
		WarpMID->SetScalarParameterValue(TEXT("Strength"), 0.f);
		Lens.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, WarpMID));
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Warp material %s is missing: the door will not be felt"), *WarpMaterial.ToString());
	}

	if (UMaterialInterface* Material = LensMaterial.IsNull() ? nullptr : LensMaterial.LoadSynchronous())
	{
		LensMID = UMaterialInstanceDynamic::Create(Material, this);
		LensMID->SetScalarParameterValue(TEXT("Distortion"), LensDistortion);
		// Zoom in just enough that the bent corners never show past the edge of the frame.
		LensMID->SetScalarParameterValue(TEXT("Zoom"), 1.f / (1.f + LensDistortion * 0.5f));
		Lens.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, LensMID));
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Lens material %s is missing: no wide-angle distortion"), *LensMaterial.ToString());
	}

	if (APlayerController* Player = Cast<APlayerController>(GetController()))
	{
		Player->SetInputMode(FInputModeGameOnly());
		Player->SetShowMouseCursor(false);
	}

	BuildBody();

	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Device = GetWorld()->SpawnActor<AForestDevice>(DeviceClass ? *DeviceClass : AForestDevice::StaticClass(), FTransform::Identity, Params);
		if (Device)
		{
			Device->AttachToComponent(Camera, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		}
	}

	if (UForestLink* Link = GetLink(this))
	{
		Link->OnSnapshot.AddUObject(this, &AForestWalker::HandleSnapshot);
		Link->OnPlayer.AddUObject(this, &AForestWalker::HandlePlayer);
	}
	SyncActor();
}

void AForestWalker::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = GetLink(this))
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnPlayer.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AForestWalker::EnterRoom(const FVector& Origin, const FVector2D& Start, double YawDegrees, const FVector2D& HalfSize)
{
	bInRoom = true;
	RoomOrigin = Origin;
	RoomHalf = HalfSize / Forest::CellSize;
	X = Start.X / Forest::CellSize;
	Y = Start.Y / Forest::CellSize;
	Heading = FMath::DegreesToRadians(YawDegrees);
	bStuck = false;
	bAtWall = false;
	Trip = 0.0;
	Wade = 0.0;
	if (AController* MyController = GetController())
	{
		MyController->SetControlRotation(FRotator(0.0, YawDegrees, 0.0));
	}
	// The camera arrives settled, as at the start of a forest.
	CameraYaw = YawDegrees;
	CameraPitch = 0.0;
	CameraYawSpeed = 0.0;
	CameraPitchSpeed = 0.0;
	LastCameraX = X;
	LastCameraY = Y;
	SyncActor();
}

void AForestWalker::WalkRoom(APlayerController* Player, double DeltaSeconds)
{
	const double Yaw = Player ? FMath::DegreesToRadians(Player->GetControlRotation().Yaw) : Heading;
	Heading = Yaw;
	double Forward = FMath::Clamp(AutoWalk.X, -1.0, 1.0);
	double Right = FMath::Clamp(AutoWalk.Y, -1.0, 1.0);
	if (Player)
	{
		Forward += (Player->IsInputKeyDown(EKeys::W) || Player->IsInputKeyDown(EKeys::Up)) ? 1.0 : 0.0;
		Forward -= (Player->IsInputKeyDown(EKeys::S) || Player->IsInputKeyDown(EKeys::Down)) ? 1.0 : 0.0;
		Right += Player->IsInputKeyDown(EKeys::D) ? 1.0 : 0.0;
		Right -= Player->IsInputKeyDown(EKeys::A) ? 1.0 : 0.0;
	}
	double Dx = FMath::Cos(Yaw) * Forward - FMath::Sin(Yaw) * Right;
	double Dy = FMath::Sin(Yaw) * Forward + FMath::Cos(Yaw) * Right;
	const double Length = FMath::Sqrt(Dx * Dx + Dy * Dy);
	if (Length > UE_DOUBLE_SMALL_NUMBER)
	{
		const double Pace = RoomWalkSpeed / Forest::CellSize * DeltaSeconds / Length;
		// Four walls, and nothing else in the way.
		X = FMath::Clamp(X + Dx * Pace, -RoomHalf.X, RoomHalf.X);
		Y = FMath::Clamp(Y + Dy * Pace, -RoomHalf.Y, RoomHalf.Y);
	}
}

void AForestWalker::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	bInRoom = false;
	Trail.Reset();
	X = Snapshot.Player.X;
	Y = Snapshot.Player.Y;
	Heading = Snapshot.Player.H;
	bStuck = false;
	bAtWall = false;
	bHasTarget = false;
	bHasWorld = true;
	SincePose = 0.0;

	if (AController* MyController = GetController())
	{
		MyController->SetControlRotation(FRotator(0.0, FMath::RadiansToDegrees(Heading), 0.0));
	}
	SyncActor();

	// A new forest: the camera starts settled, facing where the body faces.
	CameraYaw = FMath::RadiansToDegrees(Heading);
	CameraPitch = 0.0;
	CameraYawSpeed = 0.0;
	CameraPitchSpeed = 0.0;
	StepPhase = 0.0;
	StepAmount = 0.0;
	LastCameraX = X;
	LastCameraY = Y;
	bHeld = false;
	bBracing = false;

	// Before the first walk: the menu, on the device, and then what Yasmine has to say. The forest waits meanwhile.
	UForestLink* Link = GetLink(this);
	const bool bMine = Link && Link->IsPlayer() && Link->IsLive();
	if (bHoldingServer)
	{
		// The connection came back while the device was still being read.
		if (bMine)
		{
			Link->SendHold(true);
		}
	}
	else if (bMine && !Link->IsBriefed() && !Snapshot.Over.bValid && Device)
	{
		Link->SetBriefed();
		OpenMenu(EForestMenu::Start);
	}
}

void AForestWalker::OpenMenu(EForestMenu Which)
{
	if (!Device)
	{
		return;
	}
	Menu = Which;
	MenuIndex = 0;
	Device->StopReading();
	ShowMenu();
	// Nothing in the forest moves while the device is being looked at.
	UForestLink* Link = GetLink(this);
	if (Link && Link->IsPlayer() && Link->IsLive() && !Link->IsOver() && !bHoldingServer)
	{
		Link->SendHold(true);
		bHoldingServer = true;
	}
}

void AForestWalker::MenuLines(TArray<EForestChoice>& Choices) const
{
	Choices.Reset();
	if (Menu == EForestMenu::Start)
	{
		Choices = { EForestChoice::Begin, EForestChoice::Language, EForestChoice::Quit };
	}
	else if (Menu == EForestMenu::Pause)
	{
		Choices = { EForestChoice::Continue, EForestChoice::NewForest, EForestChoice::Language, EForestChoice::Quit };
	}
}

void AForestWalker::ShowMenu()
{
	TArray<EForestChoice> Choices;
	MenuLines(Choices);
	TArray<FString> Lines;
	for (const EForestChoice Choice : Choices)
	{
		switch (Choice)
		{
		case EForestChoice::Begin: Lines.Add(Forest::Say(TEXT("BEGIN"), TEXT("开始"))); break;
		case EForestChoice::Continue: Lines.Add(Forest::Say(TEXT("GO ON"), TEXT("继续"))); break;
		case EForestChoice::NewForest: Lines.Add(Forest::Say(TEXT("ANOTHER FOREST"), TEXT("换一片林子"))); break;
		// The line names the language it is in; choosing it changes to the other.
		case EForestChoice::Language: Lines.Add(Forest::Say(TEXT("LANGUAGE: ENGLISH"), TEXT("语言：中文"))); break;
		case EForestChoice::Quit: Lines.Add(Forest::Say(TEXT("LEAVE"), TEXT("离开"))); break;
		}
	}
	if (Device)
	{
		Device->ShowMenu(MenuTitle, Lines, MenuIndex, Forest::Say(TEXT("W / S    CLICK"), TEXT("W / S 选择    点击确认")));
	}
}

void AForestWalker::CloseMenu()
{
	Menu = EForestMenu::None;
	if (Device)
	{
		Device->HideMenu();
	}
}

void AForestWalker::ChooseMenu()
{
	TArray<EForestChoice> Choices;
	MenuLines(Choices);
	if (!Choices.IsValidIndex(MenuIndex))
	{
		return;
	}
	UForestLink* Link = GetLink(this);
	AForestSound::Cue(this, EForestCue::MenuChoose);
	switch (Choices[MenuIndex])
	{
	case EForestChoice::Begin:
		CloseMenu();
		// Straight on, the device still held up: Yasmine speaks first.
		if (bBrief && Device)
		{
			const TArray<FString>& Pages = Forest::Chinese() && BriefingChinese.Num() > 0 ? BriefingChinese : Briefing;
			if (Pages.Num() > 0)
			{
				Device->Read(BriefingTitle, Pages);
			}
		}
		break;
	case EForestChoice::Continue:
		CloseMenu();
		break;
	case EForestChoice::NewForest:
		CloseMenu();
		if (Link && Link->IsPlayer() && Link->IsLive())
		{
			if (bHoldingServer)
			{
				Link->SendHold(false);
				bHoldingServer = false;
			}
			Link->SendReset();
		}
		break;
	case EForestChoice::Language:
		if (Link)
		{
			Link->SetLanguage(Forest::Chinese() ? TEXT("en") : TEXT("zh"));
		}
		ShowMenu();
		break;
	case EForestChoice::Quit:
		UKismetSystemLibrary::QuitGame(this, Cast<APlayerController>(GetController()), EQuitPreference::Quit, false);
		break;
	}
}

bool AForestWalker::Reading(APlayerController* Player, UForestLink* Link, float DeltaSeconds)
{
	const auto Pressed = [Player](const FKey& Key) { return Player && Player->WasInputKeyJustPressed(Key); };
	const bool bConfirm = Pressed(EKeys::LeftMouseButton) || Pressed(EKeys::SpaceBar) || Pressed(EKeys::Enter);
	// (Escape leaves a play-in-editor session, so Tab does the same thing.)
	const bool bMenuKey = Pressed(EKeys::Tab) || Pressed(EKeys::Escape) || bAutoMenu;
	bAutoMenu = false;

	if (Menu != EForestMenu::None)
	{
		TArray<EForestChoice> Choices;
		MenuLines(Choices);
		const int32 Count = FMath::Max(1, Choices.Num());
		int32 Step = 0;
		Step -= (Pressed(EKeys::W) || Pressed(EKeys::Up) || Pressed(EKeys::MouseScrollUp)) ? 1 : 0;
		Step += (Pressed(EKeys::S) || Pressed(EKeys::Down) || Pressed(EKeys::MouseScrollDown)) ? 1 : 0;
		if (Step != 0)
		{
			MenuIndex = (MenuIndex + Step + Count) % Count;
			ShowMenu();
			AForestSound::Cue(this, EForestCue::MenuMove);
		}
		if (AutoChoose >= 0)
		{
			MenuIndex = FMath::Clamp(AutoChoose, 0, Count - 1);
			AutoChoose = -1;
			ChooseMenu();
		}
		else if (bConfirm)
		{
			ChooseMenu();
		}
		else if (bMenuKey && Menu == EForestMenu::Pause)
		{
			CloseMenu();
		}
	}
	else if (Device && Device->IsReading())
	{
		bool bTurn = bConfirm;
		SinceTurn += DeltaSeconds;
		if (AutoRead > 0.f && SinceTurn >= AutoRead)
		{
			bTurn = true;
		}
		if (bTurn)
		{
			SinceTurn = 0.0;
			Device->TurnPage();
			AForestSound::Cue(this, EForestCue::PageTurn);
		}
	}
	else if (bMenuKey && bHasWorld && Link && Link->IsPlayer() && Link->IsLive())
	{
		OpenMenu(EForestMenu::Pause);
	}

	const bool bBusy = Menu != EForestMenu::None || (Device && Device->IsReading());
	if (bHoldingServer && !bBusy)
	{
		bHoldingServer = false;
		if (Link && Link->IsPlayer() && Link->IsLive())
		{
			Link->SendHold(false);
		}
	}
	return bBusy;
}
void AForestWalker::FeelTrees(double DeltaSeconds)
{
	BraceRest = FMath::Max(0.0, BraceRest - DeltaSeconds);
	AForestTrees* Wood = FindTrees();
	// The tree right in front of the chest, if there is one.
	const FIntPoint Here(FMath::FloorToInt32(X), FMath::FloorToInt32(Y));
	FIntPoint Front = Here;
	bool bTree = false;
	for (const double Ahead : { 0.35, 0.6, 0.85 })
	{
		const FIntPoint Cell(FMath::FloorToInt32(X + FMath::Cos(Heading) * Ahead), FMath::FloorToInt32(Y + FMath::Sin(Heading) * Ahead));
		if (Cell != Here && Wood && Wood->IsTree(Cell))
		{
			Front = Cell;
			bTree = true;
			break;
		}
	}
	const bool bAgainst = bBumped && bTree;
	if (bBracing)
	{
		BraceFor += DeltaSeconds;
		// The hand comes away when the tree is no longer in front, a while after the walker stops leaning on it,
		// or when the body has something more urgent to do.
		if (!bTree || Front != BraceCell || (BraceFor > BraceSeconds.X && !bAgainst) || BraceFor > BraceSeconds.Y || Trip > 0.0)
		{
			bBracing = false;
			BraceRest = 1.2;
		}
	}
	else if (bAgainst && !bWasBumped && BraceRest <= 0.0 && Trip <= 0.0 && FMath::FRand() < BraceChance)
	{
		bBracing = true;
		BraceCell = Front;
		BraceFor = 0.0;
	}
	bWasBumped = bAgainst;
}

void AForestWalker::UpdateCamera(float DeltaSeconds)
{
	const AController* MyController = GetController();
	const FRotator Aim = MyController ? MyController->GetControlRotation() : FRotator::ZeroRotator;
	const double AimPitch = FRotator::NormalizeAxis(Aim.Pitch);

	// The body turns; the camera strapped to it follows on a spring, a little late, and overshoots a little.
	double Remaining = FMath::Min(static_cast<double>(DeltaSeconds), 0.1);
	while (Remaining > 1e-5)
	{
		const double Step = FMath::Min(Remaining, 1.0 / 120.0);
		Remaining -= Step;
		CameraYawSpeed += (FMath::FindDeltaAngleDegrees(CameraYaw, Aim.Yaw) * CameraStiffness - CameraYawSpeed * CameraDamping) * Step;
		CameraPitchSpeed += ((AimPitch - CameraPitch) * CameraStiffness - CameraPitchSpeed * CameraDamping) * Step;
		CameraYaw = FRotator::NormalizeAxis(CameraYaw + CameraYawSpeed * Step);
		CameraPitch += CameraPitchSpeed * Step;
	}

	// Steps: the phase advances with ground covered, so the bob always matches the pace.
	const double Walked = FMath::Sqrt(FMath::Square(X - LastCameraX) + FMath::Square(Y - LastCameraY));
	LastCameraX = X;
	LastCameraY = Y;
	const double Pace = DeltaSeconds > 1e-5 ? FMath::Clamp(Walked / DeltaSeconds / Forest::WalkSpeed, 0.0, 1.0) : 0.0;
	StepAmount += (Pace - StepAmount) * FMath::Clamp(static_cast<double>(DeltaSeconds) * 7.0, 0.0, 1.0);
	// One step is half a turn of the phase; a stride (two steps) is StrideCells long.
	StepPhase = FMath::Fmod(StepPhase + Walked / FMath::Max(0.1f, StrideCells) * UE_DOUBLE_TWO_PI, UE_DOUBLE_TWO_PI * 64.0);

	const double Time = GetWorld()->GetTimeSeconds();
	const double Swing = FMath::Sin(StepPhase) * StepAmount;              // left, right
	const double Thump = -FMath::Abs(FMath::Sin(StepPhase)) * StepAmount; // down on every footfall
	const double Breath = FMath::Sin(Time * 1.5);

	// Never quite still: breathing, a hand-held drift, and a tremor while held fast.
	double Yaw = CameraYaw + FMath::PerlinNoise1D(static_cast<float>(Time * 0.55)) * 0.7 * Unsteadiness;
	double Pitch = CameraPitch + MountPitch
		+ FMath::PerlinNoise1D(static_cast<float>(Time * 0.47 + 31.0)) * 0.6 * Unsteadiness
		+ Breath * 0.22 * Unsteadiness
		+ FMath::Cos(StepPhase * 2.0) * 0.55 * StepAmount * BobScale;
	double Roll = Swing * 1.4 * BobScale
		+ FMath::Clamp(-CameraYawSpeed * 0.012, -3.0, 3.0)
		+ FMath::PerlinNoise1D(static_cast<float>(Time * 0.4 + 77.0)) * 0.5 * Unsteadiness;
	if (bStuck)
	{
		Yaw += FMath::PerlinNoise1D(static_cast<float>(Time * 11.0)) * 0.5;
		Pitch += FMath::PerlinNoise1D(static_cast<float>(Time * 9.0 + 5.0)) * 0.4;
	}

	// A stumble: the body pitches forward and to one side, drops, and catches itself.
	const double Along = 1.0 - Trip;
	const double Lurch = Trip > 0.0 ? FMath::Sin(Along * UE_DOUBLE_PI) * FMath::Sqrt(FMath::Max(0.0, 1.0 - Along)) * 1.3 : 0.0;
	LurchNow = Lurch;
	Pitch -= 11.0 * Lurch;
	Roll += TripSide * 6.0 * Lurch;

	const FRotator CameraRotation(FMath::Clamp(Pitch, -85.0, 85.0), Yaw, Roll);
	const FVector Sideways = FRotationMatrix(FRotator(0.0, CameraYaw, 0.0)).GetUnitAxis(EAxis::Y);
	// Wading, every step is heavier.
	const FVector Location = GetActorLocation()
		+ FVector(0.0, 0.0, CameraHeight + Thump * 4.5 * BobScale * (1.0 + 0.7 * Wade) + Breath * 0.5 * Unsteadiness - 10.0 * Lurch)
		+ Sideways * (Swing * 2.4 * BobScale * (1.0 + 0.4 * Wade));
	Camera->SetWorldLocationAndRotation(Location, CameraRotation);

	// In thin mist the beam shows as a shaft. In thick mist the same lamp would throw back a solid white ball
	// (it did), so the beam fades as the fog thickens and the lamp is left lighting only what it touches.
	if (!Edge.IsValid())
	{
		for (TActorIterator<AForestWall> It(GetWorld()); It; ++It)
		{
			Edge = *It;
			break;
		}
	}
	const bool bBeam = Edge.IsValid() && Edge->bVolumetricFog;
	const float Density = Edge.IsValid() ? Edge->GetFogDensity() : BeamFullDensity;
	Torch->SetVolumetricScatteringIntensity(bBeam ? BeamStrength * FMath::Min(1.f, BeamFullDensity / FMath::Max(Density, 0.01f)) : 0.f);

	UpdateWarp(DeltaSeconds);
	// The body faces where the walker means to go; the camera on it lags and overshoots.
	UpdateBody(Aim.Yaw, DeltaSeconds);
}

void AForestWalker::BuildBody()
{
	if (!bShowBody)
	{
		return;
	}
	BodyRoot = NewObject<USceneComponent>(this);
	BodyRoot->SetupAttachment(Root);
	BodyRoot->SetUsingAbsoluteLocation(true);
	BodyRoot->SetUsingAbsoluteRotation(true);
	BodyRoot->RegisterComponent();

	const auto Tint = [this](UMaterialInstanceDynamic* MID, const FName& Slot)
	{
		// One plain material for every slot; the slot's name says which cloth it is.
		FLinearColor Color = SuitColor;
		if (Slot == TEXT("CT_Shirt")) Color = ShirtColor;
		else if (Slot == TEXT("CT_Skin")) Color = SkinColor;
		else if (Slot == TEXT("CT_Tie")) Color = FLinearColor(0.012f, 0.012f, 0.014f);
		else if (Slot == TEXT("CT_Glove")) Color = SkinColor; // the hands are bare now; what is left of this slot is wrist
		else if (Slot == TEXT("CT_Shoe")) Color = FLinearColor(0.008f, 0.008f, 0.008f);
		else if (Slot == TEXT("CT_Hair")) Color = FLinearColor(0.012f, 0.01f, 0.008f);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetScalarParameterValue(TEXT("Glow"), 0.f);
	};
	const auto Make = [&](const TCHAR* Part, USceneComponent* Parent, const FVector& Place, bool bMirror) -> UStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Forest/Body/SM_Body_%s.SM_Body_%s"), Part, Part));
		if (!Mesh)
		{
			UE_LOG(LogForest, Warning, TEXT("Body part %s is missing"), Part);
		}
		UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetCanEverAffectNavigation(false);
		Piece->SetStaticMesh(Mesh);
		Piece->SetupAttachment(Parent);
		Piece->SetRelativeLocation(Place);
		// One arm, one thigh and one shin were modelled; the other side is their mirror.
		Piece->SetRelativeScale3D(FVector(1.0, bMirror ? -1.0 : 1.0, 1.0));
		Piece->RegisterComponent();
		const TArray<FName> Slots = Piece->GetMaterialSlotNames();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			if (UMaterialInstanceDynamic* MID = Piece->CreateDynamicMaterialInstance(Index))
			{
				Tint(MID, Slots[Index]);
			}
		}
		BodyParts.Add(Piece);
		return Piece;
	};
	// Measures of the model, cm: neck 153 up, shoulders 21.5 out and 145.5 up, elbow 30 below the shoulder,
	// hips 9.5 out and 93 up, knee 44 below the hip.
	// The head and the arms ride on the trunk, so they go with it when it turns and leans.
	UStaticMeshComponent* Chest = Make(TEXT("Torso"), BodyRoot, FVector::ZeroVector, false);
	UStaticMeshComponent* Head = Make(TEXT("Head"), Chest, FVector(0.0, 0.0, 153.0), false);
	UStaticMeshComponent* ArmRight = Make(TEXT("UpperArm"), Chest, FVector(0.0, 21.5, 145.5), false);
	UStaticMeshComponent* ArmLeft = Make(TEXT("UpperArm"), Chest, FVector(0.0, -21.5, 145.5), true);
	UStaticMeshComponent* ThighRight = Make(TEXT("Thigh"), BodyRoot, FVector(0.0, 9.5, 93.0), false);
	UStaticMeshComponent* ThighLeft = Make(TEXT("Thigh"), BodyRoot, FVector(0.0, -9.5, 93.0), true);
	Make(TEXT("Shin"), ThighRight, FVector(0.0, 0.0, -44.0), false);
	Make(TEXT("Shin"), ThighLeft, FVector(0.0, 0.0, -44.0), false);
	UStaticMeshComponent* ForeRight = Make(TEXT("Forearm"), ArmRight, FVector(0.8, 0.0, -30.0), false);
	UStaticMeshComponent* ForeLeft = Make(TEXT("Forearm"), ArmLeft, FVector(0.8, 0.0, -30.0), false);
	// The wrist is 31 below the elbow.
	Make(TEXT("Hand"), ForeRight, FVector(3.3, 0.0, -31.0), false);
	Make(TEXT("Hand"), ForeLeft, FVector(3.3, 0.0, -31.0), false);
	// His own head would fill the picture whenever he looked up. He does not see it; the light still does.
	Head->SetOwnerNoSee(true);
	Head->bCastHiddenShadow = true;
}

void AForestWalker::UpdateBody(double BodyYaw, float DeltaSeconds)
{
	if (!BodyRoot || BodyParts.Num() < 12)
	{
		return;
	}
	const FRotator Facing(0.0, BodyYaw, 0.0);
	BodyRoot->SetWorldLocationAndRotation(GetActorLocation() + Facing.RotateVector(BodyOffset), Facing);
	const double Time = GetWorld()->GetTimeSeconds();
	const double Delta = FMath::Min(static_cast<double>(DeltaSeconds), 0.1);

	// The same step that bobs the camera: one stride is a full turn of the phase, right leg first.
	const double Swing = FMath::Sin(StepPhase) * StepAmount;
	const double Through = FMath::Cos(StepPhase) * StepAmount;
	BodyParts[4]->SetRelativeRotation(FRotator(Gait.X * Swing, 0.0, 0.0));
	BodyParts[5]->SetRelativeRotation(FRotator(-Gait.X * Swing, 0.0, 0.0));
	// A knee bends while its leg is coming forward, and is straight when it lands.
	BodyParts[6]->SetRelativeRotation(FRotator(-Gait.Y * FMath::Max(0.0, Through), 0.0, 0.0));
	BodyParts[7]->SetRelativeRotation(FRotator(-Gait.Y * FMath::Max(0.0, -Through), 0.0, 0.0));

	const double Run = FMath::SmoothStep(0.35, 0.9, StepAmount);
	const double Flail = FMath::Clamp(LurchNow, 0.0, 1.0);

	// The trunk: the shoulders turn against the hips, it leans into a run, pitches with a stumble, and turns
	// its right shoulder toward a tree the hand is on. It turns about the hips, not about the ground.
	const FRotator Lean(-(1.0 + 2.0 * Run) - 4.0 * Flail - 4.0 * BraceWeight, TorsoTwist * Swing - 10.0 * BraceWeight, TripSide * 3.0 * Flail);
	const FVector Hips(0.0, 0.0, 93.0);
	BodyParts[0]->SetRelativeLocationAndRotation(Hips - Lean.RotateVector(Hips), Lean);

	// A hand on the tree: where the arm would have to be for the heel of the hand to lie on the bark.
	bool bSolved = false;
	if (bBracing && Trees.IsValid())
	{
		const double Radius = Trees->GetTrunkRadius(BraceCell);
		const FTransform Chest = BodyParts[0]->GetComponentTransform();
		const FVector Socket(0.0, 21.5, 145.5);
		const FVector Shoulder = Chest.TransformPosition(Socket);
		const FVector Foot = Forest::OnGround(BraceCell.X + 0.5, BraceCell.Y + 0.5);
		FVector Out = Shoulder - Foot;
		Out.Z = 0.0;
		const double Away = Out.Size();
		if (Radius > 4.0 && Away > Radius + 8.0 && Away - Radius <= BraceReach)
		{
			const FVector Normal = Out / Away; // out of the bark, toward the walker
			const FVector Wrist = FVector(Foot.X, Foot.Y, Shoulder.Z - 14.0) + Normal * (Radius + 3.0);
			const FVector Reach = Chest.InverseTransformPosition(Wrist) - Socket;
			const double Upper = 30.0;
			const double Fore = 31.2;
			const double Far = FMath::Clamp(Reach.Size(), 14.0, Upper + Fore - 0.4);
			const FVector Dir = Reach.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			const double CosAt = FMath::Clamp((Upper * Upper + Far * Far - Fore * Fore) / (2.0 * Upper * Far), -1.0, 1.0);
			// The elbow hangs down and out.
			FVector Pole(-0.25, 0.55, -1.0);
			Pole = (Pole - Dir * FVector::DotProduct(Pole, Dir)).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
			const FVector Humerus = Dir * CosAt + Pole * FMath::Sqrt(FMath::Max(0.0, 1.0 - CosAt * CosAt));
			const FVector Radial = (Dir * Far - Humerus * Upper).GetSafeNormal(UE_SMALL_NUMBER, Dir);
			const FVector Bend = (Radial - Humerus * FVector::DotProduct(Radial, Humerus)).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			// The arm's mesh hangs along -Z and bends toward +X.
			BraceUpper = FRotationMatrix::MakeFromZX(-Humerus, Bend).ToQuat();
			// (The two pieces already meet at a slight angle when the elbow reads zero.)
			BraceElbow = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Humerus, Radial), -1.0, 1.0))) - 4.0;
			// The hand: fingers up the trunk, flat to the bark.
			const FVector Fingers = (FVector::UpVector - Normal * 0.12).GetSafeNormal();
			BraceHand = FRotationMatrix::MakeFromZY(-Fingers, Normal).ToQuat();
			bSolved = true;
		}
		else if (BraceFor > 0.3)
		{
			// Out of reach: the thought is dropped.
			bBracing = false;
			BraceRest = 0.6;
		}
	}
	BraceWeight = FMath::FInterpTo(BraceWeight, bSolved ? 1.0 : 0.0, Delta, bSolved ? 9.0 : 6.0);

	// The arms. What each should be doing is worked out, and the arm is led to it on a spring.
	const double ArmSwing = FMath::Sin(StepPhase - 0.45) * StepAmount; // they trail the legs a little
	const double Hang = 8.0 + (ArmBend - 8.0) * Run;
	const double Breath = FMath::Sin(Time * 1.5);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const double Sign = Side == 0 ? 1.0 : -1.0; // right, left
		const double Forward = -Sign * ArmSwing;      // the right arm is back while the right leg is forward
		double Want[4] = {
			Gait.Z * Forward - 3.0 * Run + Breath * 0.8,
			4.0 + 3.0 * Run,
			6.0 + 14.0 * Run + 8.0 * Run * FMath::Max(0.0, Forward),
			Hang + 10.0 * Run * FMath::Max(0.0, Forward),
		};
		if (Flail > 0.0)
		{
			// Thrown forward and wide to catch the fall; wider on the side the body is going over to.
			const bool bFalling = TripSide * Sign > 0.0;
			const double Shake = FMath::Sin(Time * 23.0 + Side * 2.1) * 6.0;
			Want[0] += Flail * ((bFalling ? 62.0 : 38.0) + Shake);
			Want[1] += Flail * (bFalling ? 46.0 : 24.0);
			Want[2] *= 1.0 - Flail;
			Want[3] = FMath::Lerp(Want[3], 24.0, Flail);
		}
		double Left = Delta;
		while (Left > 1e-5)
		{
			const double Step = FMath::Min(Left, 1.0 / 120.0);
			Left -= Step;
			for (int32 K = 0; K < 4; ++K)
			{
				ArmSpeed[Side][K] += ((Want[K] - ArmPose[Side][K]) * ArmSpring.X - ArmSpeed[Side][K] * ArmSpring.Y) * Step;
				ArmPose[Side][K] += ArmSpeed[Side][K] * Step;
			}
		}
		// Turned in about its own length first, then swung forward, then lifted away from the body.
		FQuat Shoulder = FQuat(FRotator(0.0, 0.0, -Sign * ArmPose[Side][1])) * FQuat(FRotator(ArmPose[Side][0], 0.0, 0.0)) * FQuat(FRotator(0.0, -Sign * ArmPose[Side][2], 0.0));
		double Elbow = FMath::Clamp(ArmPose[Side][3], 0.0, 140.0);
		const FQuat Loose(FRotator(5.0 - 14.0 * Flail, 0.0, 0.0));
		const bool bHandOut = Side == 0 && BraceWeight > 0.001;
		if (bHandOut)
		{
			Shoulder = FQuat::Slerp(Shoulder, BraceUpper, BraceWeight);
			Elbow = FMath::Lerp(Elbow, BraceElbow, BraceWeight);
		}
		BodyParts[2 + Side]->SetRelativeRotation(Shoulder);
		BodyParts[8 + Side]->SetRelativeRotation(FRotator(Elbow, 0.0, 0.0));
		if (bHandOut)
		{
			const FQuat OnBark = BodyParts[8 + Side]->GetComponentQuat().Inverse() * BraceHand;
			BodyParts[10 + Side]->SetRelativeRotation(FQuat::Slerp(Loose, OnBark, BraceWeight));
		}
		else
		{
			BodyParts[10 + Side]->SetRelativeRotation(Loose);
		}
	}

	// The left arm is the one that carries the device: while it is held up, the arm on the screen is the device's own.
	const bool bLifted = Device && Device->GetRaise() > 0.02f;
	if (BodyParts[3]->IsVisible() == bLifted)
	{
		BodyParts[3]->SetVisibility(!bLifted);
		BodyParts[9]->SetVisibility(!bLifted);
		BodyParts[11]->SetVisibility(!bLifted);
	}
}
void AForestWalker::UpdateWarp(float DeltaSeconds)
{
	if (!WarpMID)
	{
		return;
	}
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

	double Wanted = 0.0;
	// Beyond the door there is no door: the forest it stood in is over.
	const double Pull = Door.IsValid() && !bInRoom ? Door->GetPull() : 0.0;
	if (Pull > 0.0)
	{
		const FVector Heart = Door->GetHeart();
		const FVector Eye = Camera->GetComponentLocation();
		// The way to it, as the camera sees it: X ahead, Y to the right, Z up.
		const FVector Local = Camera->GetComponentRotation().UnrotateVector(Heart - Eye);

		const double Cells = FVector::Dist2D(Heart, Eye) / Forest::CellSize;
		const double Near = 1.0 - FMath::Clamp((Cells - WarpNearCells) / FMath::Max(0.1f, WarpFarCells - WarpNearCells), 0.0, 1.0);
		Wanted = FMath::Pow(Near, static_cast<double>(WarpCurve)) * Pull * WarpStrength;

		double Aspect = 16.0 / 9.0;
		if (const APlayerController* Player = Cast<APlayerController>(GetController()))
		{
			int32 Width = 0;
			int32 Height = 0;
			Player->GetViewportSize(Width, Height);
			if (Width > 0 && Height > 0)
			{
				Aspect = static_cast<double>(Width) / Height;
			}
		}

		// Where it stands in the picture. Out of view, it sits just past the edge on its side, so half of the
		// bending shows there and turning that way brings it in.
		const double HalfWidth = FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * 0.5));
		const double Outside = 0.06;
		FVector2D Spot(Local.Y >= 0.0 ? 2.0 : -1.0, 0.5);
		if (Local.X > 1.0)
		{
			Spot.X = 0.5 + (Local.Y / Local.X) / (2.0 * HalfWidth);
			Spot.Y = 0.5 - (Local.Z / Local.X) / (2.0 * HalfWidth) * Aspect;
		}
		Spot.X = FMath::Clamp(Spot.X, -Outside, 1.0 + Outside);
		Spot.Y = FMath::Clamp(Spot.Y, 0.12, 0.88);
		WarpMID->SetVectorParameterValue(TEXT("Center"), FLinearColor(static_cast<float>(Spot.X), static_cast<float>(Spot.Y), 0.f, 0.f));
		WarpMID->SetScalarParameterValue(TEXT("Aspect"), static_cast<float>(Aspect));
	}

	Warp = FMath::FInterpTo(Warp, Wanted, static_cast<double>(DeltaSeconds), static_cast<double>(WarpEaseSpeed));
	WarpMID->SetScalarParameterValue(TEXT("Strength"), static_cast<float>(Warp));
}
double AForestWalker::PaceNow()
{
	// Water: how deep it stands where the body is.
	const double Depth = Forest::WaterLevel - Forest::GroundHeight(X, Y);
	Wade = FMath::Clamp((Depth - WadeFromCm) / FMath::Max(1.0, static_cast<double>(WadeFullCm - WadeFromCm)), 0.0, 1.0);
	double Share = FMath::Lerp(1.0, static_cast<double>(WadeSpeed), Wade);
	// A stumble: slowest at its start, back to full as it is recovered.
	if (Trip > 0.0)
	{
		Share *= FMath::Lerp(1.0, static_cast<double>(TripSpeed), Trip * Trip * (3.0 - 2.0 * Trip));
	}
	return Share;
}

void AForestWalker::FeelStones()
{
	if (!Ground.IsValid())
	{
		for (TActorIterator<AForestGround> It(GetWorld()); It; ++It)
		{
			Ground = *It;
			break;
		}
		if (!Ground.IsValid())
		{
			return;
		}
	}

	TSet<int64> Now;
	AForestGround::FStones Stones;
	const FIntPoint Here(FMath::FloorToInt32(X), FMath::FloorToInt32(Y));
	for (int32 OffY = -1; OffY <= 1; ++OffY)
	{
		for (int32 OffX = -1; OffX <= 1; ++OffX)
		{
			Stones.Reset();
			Ground->StonesIn(Here + FIntPoint(OffX, OffY), Stones);
			for (const FForestStone& Stone : Stones)
			{
				if (Stone.AcrossCm < TripMinCm)
				{
					continue;
				}
				const double Away = FMath::Sqrt(FMath::Square(X - Stone.X) + FMath::Square(Y - Stone.Y)) * Forest::CellSize;
				if (Away > Stone.AcrossCm * 0.5 + 12.0)
				{
					continue;
				}
				const int64 Key = (static_cast<int64>(FMath::RoundToInt32(Stone.X * 100.0)) << 32) ^ static_cast<uint32>(FMath::RoundToInt32(Stone.Y * 100.0));
				Now.Add(Key);
				// Only as it comes underfoot, not for as long as one stands on it.
				if (!Underfoot.Contains(Key) && TripRest <= 0.0 && FMath::FRand() < TripChance)
				{
					Trip = 1.0;
					TripSide = FMath::RandBool() ? 1.0 : -1.0;
					TripRest = TripRestSeconds;
					UE_LOG(LogForest, Log, TEXT("Tripped on a %.0f cm stone at (%.2f, %.2f)"), Stone.AcrossCm, Stone.X, Stone.Y);
				}
			}
		}
	}
	Underfoot = MoveTemp(Now);
}

void AForestWalker::DriveDevice(float DeltaSeconds)
{
	if (!Device)
	{
		return;
	}
	bool bRaise = bAutoRaise;
	double Notches = AutoTune * DeltaSeconds;
	// (While the menu is up, the wheel moves through it and the dial is left alone.)
	if (const APlayerController* Player = Menu == EForestMenu::None ? Cast<APlayerController>(GetController()) : nullptr)
	{
		bRaise |= Player->IsInputKeyDown(EKeys::RightMouseButton);
		// The dial: one notch per click of the wheel; Q and E turn it steadily.
		Notches += Player->WasInputKeyJustPressed(EKeys::MouseScrollUp) ? 1.0 : 0.0;
		Notches -= Player->WasInputKeyJustPressed(EKeys::MouseScrollDown) ? 1.0 : 0.0;
		Notches += Player->IsInputKeyDown(EKeys::E) ? 8.0 * DeltaSeconds : 0.0;
		Notches -= Player->IsInputKeyDown(EKeys::Q) ? 8.0 * DeltaSeconds : 0.0;
	}
	Device->Drive(bRaise, Notches, DeltaSeconds);
}

void AForestWalker::HandlePlayer(const FForestPlayerPose& Pose)
{
	FollowTarget = Pose;
	bHasTarget = true;
}

AForestTrees* AForestWalker::FindTrees()
{
	if (!Trees.IsValid())
	{
		for (TActorIterator<AForestTrees> It(GetWorld()); It; ++It)
		{
			Trees = *It;
			break;
		}
	}
	return Trees.Get();
}

void AForestWalker::SyncActor()
{
	// The server's world is flat; the ground it is drawn on is not. The body rides the ground.
	// (In the room beyond the door, X and Y are cells from the middle of its floor, and the floor is level.)
	SetActorLocation(bInRoom ? RoomOrigin + Forest::ToWorld(X, Y) : Forest::OnGround(X, Y));
}

bool AForestWalker::IsBlocked(const UForestLink& Link, double AtX, double AtY) const
{
	// The wall: you cannot step out of the space.
	if (!Link.GetSpace().Contains(AtX, AtY, WallMargin))
	{
		return true;
	}
	if (!Link.TreesBlock())
	{
		return false;
	}
	const FIntPoint Cell(FMath::FloorToInt32(AtX), FMath::FloorToInt32(AtY));
	// You can always leave the cell you are in, even if a tree has grown under your feet.
	if (Cell == FIntPoint(FMath::FloorToInt32(X), FMath::FloorToInt32(Y)))
	{
		return false;
	}
	return Trees.IsValid() && Trees->IsTree(Cell);
}

void AForestWalker::Look(APlayerController* Player, float DeltaSeconds)
{
	if (!Player)
	{
		return;
	}
	float MouseX = 0.f;
	float MouseY = 0.f;
	Player->GetInputMouseDelta(MouseX, MouseY);

	float Turn = MouseX * MouseSensitivity + AutoTurn * DeltaSeconds;
	if (Player->IsInputKeyDown(EKeys::Right))
	{
		Turn += KeyTurnSpeed * DeltaSeconds;
	}
	if (Player->IsInputKeyDown(EKeys::Left))
	{
		Turn -= KeyTurnSpeed * DeltaSeconds;
	}

	FRotator View = Player->GetControlRotation();
	View.Yaw = FRotator::NormalizeAxis(View.Yaw + Turn);
	View.Pitch = FMath::Clamp(FRotator::NormalizeAxis(View.Pitch) + MouseY * MouseSensitivity, -80.0, 80.0);
	View.Roll = 0.0;
	Player->SetControlRotation(View);
}

void AForestWalker::Follow(double DeltaSeconds)
{
	if (!bHasTarget)
	{
		return;
	}
	const double Blend = FMath::Min(1.0, DeltaSeconds * 10.0);
	X += (FollowTarget.X - X) * Blend;
	Y += (FollowTarget.Y - Y) * Blend;
	Heading = FollowTarget.H;
	bStuck = FollowTarget.bBlocked || FollowTarget.bWall;
	bAtWall = FollowTarget.bWall;
	bBumped = FollowTarget.bBlocked;

	// A recorded heading snaps in steps of 45 degrees (it came from arrow keys): ease the camera after it.
	if (AController* MyController = GetController())
	{
		FRotator View = MyController->GetControlRotation();
		const double Wanted = FMath::RadiansToDegrees(Heading);
		View.Yaw = FRotator::NormalizeAxis(View.Yaw + FMath::FindDeltaAngleDegrees(View.Yaw, Wanted) * FMath::Min(1.0, DeltaSeconds * 4.0));
		View.Roll = 0.0;
		MyController->SetControlRotation(View);
	}
}

void AForestWalker::Walk(APlayerController* Player, UForestLink& Link, double DeltaSeconds)
{
	const FForestSpace& Space = Link.GetSpace();

	// The space does not move with you: when its wall closes past you, it pushes you back inside.
	if (Space.bValid && !Space.Contains(X, Y, WallMargin))
	{
		const double Theta = FMath::Atan2(Y - Space.Cy, X - Space.Cx);
		const double Radius = FMath::Max(0.0, Space.WallAt(Theta) - WallPushBack);
		X = Space.Cx + FMath::Cos(Theta) * Radius;
		Y = Space.Cy + FMath::Sin(Theta) * Radius;
	}

	// In first person the heading is where you look; it is the server's atan2(dy, dx) and UE's yaw at once.
	const double Yaw = Player ? FMath::DegreesToRadians(Player->GetControlRotation().Yaw) : Heading;
	Heading = Yaw;

	double Forward = FMath::Clamp(AutoWalk.X, -1.0, 1.0);
	double Right = FMath::Clamp(AutoWalk.Y, -1.0, 1.0);
	if (Player)
	{
		Forward += (Player->IsInputKeyDown(EKeys::W) || Player->IsInputKeyDown(EKeys::Up)) ? 1.0 : 0.0;
		Forward -= (Player->IsInputKeyDown(EKeys::S) || Player->IsInputKeyDown(EKeys::Down)) ? 1.0 : 0.0;
		Right += Player->IsInputKeyDown(EKeys::D) ? 1.0 : 0.0;
		Right -= Player->IsInputKeyDown(EKeys::A) ? 1.0 : 0.0;
	}

	double Dx = FMath::Cos(Yaw) * Forward - FMath::Sin(Yaw) * Right;
	double Dy = FMath::Sin(Yaw) * Forward + FMath::Cos(Yaw) * Right;
	const double Length = FMath::Sqrt(Dx * Dx + Dy * Dy);

	bStuck = false;
	bAtWall = false;
	bBumped = false;
	if (Length > UE_DOUBLE_SMALL_NUMBER)
	{
		FindTrees();
		Dx /= Length;
		Dy /= Length;
		const double Pace = Forest::WalkSpeed * PaceNow();
		const double NextX = X + Dx * Pace * DeltaSeconds;
		const double NextY = Y + Dy * Pace * DeltaSeconds;
		bool bMoved = false;
		bool bMet = false;
		const double FromX = X;
		const double FromY = Y;
		// Each axis is tried on its own, so you slide along whatever is in the way.
		if (!FMath::IsNearlyZero(Dx, 1e-6))
		{
			if (!IsBlocked(Link, NextX, Y))
			{
				X = NextX;
				bMoved = true;
			}
			else
			{
				bMet = true;
				bBumped = bBumped || FMath::Abs(Dx) > 0.3;
			}
		}
		if (!FMath::IsNearlyZero(Dy, 1e-6))
		{
			if (!IsBlocked(Link, X, NextY))
			{
				Y = NextY;
				bMoved = true;
			}
			else
			{
				bMet = true;
				bBumped = bBumped || FMath::Abs(Dy) > 0.3;
			}
		}
		if (bMoved)
		{
			FeelStones();
		}
		// Trying to walk and getting nowhere. In first person nobody is ever stopped dead: there is always a little
		// slip sideways along the trunk, so "nothing moved" almost never happens (in thirteen recorded walks the
		// longest was 0.8 s, and the server's pushing and rescuing, which need a second or more, never happened).
		// So it is judged by ground made against ground meant over the last third of a second: with something in
		// the way and less than HinderedShare of it made, the walker is being held.
		const double Keep = FMath::Exp(-DeltaSeconds / 0.35);
		WantWalk = WantWalk * Keep + Pace * DeltaSeconds;
		GotWalk = GotWalk * Keep + FMath::Sqrt(FMath::Square(X - FromX) + FMath::Square(Y - FromY));
		// (Once held, a little more ground is needed to count as free again: no flicker at the threshold.)
		bHindered = bMet && WantWalk > 0.3 && GotWalk < WantWalk * (bHindered ? HinderedShare + 0.2 : HinderedShare);
		bStuck = !bMoved || bHindered;
		// It is the wall, not trees.
		bAtWall = bStuck && Space.bValid && !Space.Contains(NextX, NextY, WallMargin);
	}
	else
	{
		WantWalk = 0.0;
		GotWalk = 0.0;
		bHindered = false;
	}
	Trip = FMath::Max(0.0, Trip - DeltaSeconds / FMath::Max(0.1f, TripSeconds));
	TripRest = FMath::Max(0.0, TripRest - DeltaSeconds);

	SincePose += DeltaSeconds;
	if (SincePose >= PoseInterval)
	{
		SincePose = 0.0;
		Link.SendPose(X, Y, Heading, bStuck && !bAtWall, bAtWall);
	}
}

void AForestWalker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UForestLink* Link = GetLink(this);
	// Something on the device is to be read first: the feet wait for it.
	const bool bReading = Reading(Cast<APlayerController>(GetController()), Link, DeltaSeconds);
	if (bInRoom)
	{
		APlayerController* RoomPlayer = Cast<APlayerController>(GetController());
		Look(RoomPlayer, DeltaSeconds);
		bBracing = false;
		if (!bHeld && !bReading)
		{
			WalkRoom(RoomPlayer, FMath::Min(0.1, static_cast<double>(DeltaSeconds)));
		}
		// The walk is over and the server ignores poses. R still asks for a new forest.
		if (Link && Link->IsPlayer() && Link->IsLive() && RoomPlayer && RoomPlayer->WasInputKeyJustPressed(EKeys::R))
		{
			Link->SendReset();
		}
		SyncActor();
		UpdateCamera(DeltaSeconds);
		DriveDevice(DeltaSeconds);
		return;
	}
	if (!Link || !bHasWorld)
	{
		UpdateCamera(DeltaSeconds);
		DriveDevice(DeltaSeconds);
		return;
	}

	APlayerController* Player = Cast<APlayerController>(GetController());
	const double Step = FMath::Min(0.1, static_cast<double>(DeltaSeconds));
	const bool bWalking = Link->IsPlayer() && Link->IsLive();

	if (Link->IsOver())
	{
		// The walk has ended: the server ignores poses now. R asks for a new forest.
		bStuck = false;
		bAtWall = false;
		Look(Player, DeltaSeconds);
		if (bWalking && Player && Player->WasInputKeyJustPressed(EKeys::R))
		{
			Link->SendReset();
		}
	}
	else if (bWalking)
	{
		Look(Player, DeltaSeconds);
		bBumped = false;
		if (Link->IsConnected() && !bReading)
		{
			Walk(Player, *Link, Step);
		}
	}
	else
	{
		Follow(Step);
	}
	FeelTrees(Step);

	// Where they have been: half a cell at a time.
	if (Trail.Num() == 0 || FVector2D::DistSquared(Trail.Last(), FVector2D(X, Y)) > 0.25)
	{
		if (Trail.Num() < 12000)
		{
			Trail.Add(FVector2D(X, Y));
		}
	}

	SyncActor();
	UpdateCamera(DeltaSeconds);
	DriveDevice(DeltaSeconds);
}
