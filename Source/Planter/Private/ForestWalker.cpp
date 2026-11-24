#include "ForestWalker.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDoor.h"
#include "ForestLink.h"
#include "ForestTrees.h"
#include "ForestWall.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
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

void AForestWalker::HandleSnapshot(const FForestSnapshot& Snapshot)
{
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

	const FRotator CameraRotation(FMath::Clamp(Pitch, -85.0, 85.0), Yaw, Roll);
	const FVector Sideways = FRotationMatrix(FRotator(0.0, CameraYaw, 0.0)).GetUnitAxis(EAxis::Y);
	const FVector Location = GetActorLocation()
		+ FVector(0.0, 0.0, CameraHeight + Thump * 4.5 * BobScale + Breath * 0.5 * Unsteadiness)
		+ Sideways * (Swing * 2.4 * BobScale);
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
	const double Pull = Door.IsValid() ? Door->GetPull() : 0.0;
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
	SetActorLocation(Forest::OnGround(X, Y));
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
	if (Length > UE_DOUBLE_SMALL_NUMBER)
	{
		FindTrees();
		Dx /= Length;
		Dy /= Length;
		const double NextX = X + Dx * Forest::WalkSpeed * DeltaSeconds;
		const double NextY = Y + Dy * Forest::WalkSpeed * DeltaSeconds;
		bool bMoved = false;
		// Each axis is tried on its own, so you slide along whatever is in the way.
		if (!FMath::IsNearlyZero(Dx, 1e-6) && !IsBlocked(Link, NextX, Y))
		{
			X = NextX;
			bMoved = true;
		}
		if (!FMath::IsNearlyZero(Dy, 1e-6) && !IsBlocked(Link, X, NextY))
		{
			Y = NextY;
			bMoved = true;
		}
		// Trying to walk, and something stands in every direction pushed.
		bStuck = !bMoved;
		// It is the wall, not trees.
		bAtWall = bStuck && Space.bValid && !Space.Contains(NextX, NextY, WallMargin);
	}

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
	if (!Link || !bHasWorld)
	{
		UpdateCamera(DeltaSeconds);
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
		if (Link->IsConnected())
		{
			Walk(Player, *Link, Step);
		}
	}
	else
	{
		Follow(Step);
	}

	SyncActor();
	UpdateCamera(DeltaSeconds);
}
