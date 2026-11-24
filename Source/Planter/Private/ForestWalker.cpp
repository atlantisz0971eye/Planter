#include "ForestWalker.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestLink.h"
#include "ForestTrees.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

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

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetRelativeLocation(FVector(0.0, 0.0, EyeHeight));
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(100.f);

	// Held a little low and to the right of the lens, so trunks throw shadows you can see.
	Torch = CreateDefaultSubobject<USpotLightComponent>(TEXT("Torch"));
	Torch->SetupAttachment(Camera);
	Torch->SetRelativeLocation(FVector(10.0, 18.0, -22.0));
	// No inverse-square falloff: with it, a trunk at arm's length burns out to white (tried 2026-11-24).
	Torch->bUseInverseSquaredFalloff = false;
	Torch->SetLightFalloffExponent(2.5f);
	Torch->SetIntensity(2.5f);
	Torch->SetLightColor(FLinearColor(1.f, 0.93f, 0.82f));
	Torch->SetInnerConeAngle(14.f);
	Torch->SetOuterConeAngle(42.f);
	Torch->SetAttenuationRadius(1900.f);
	Torch->SetCastShadows(true);

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
}

void AForestWalker::BeginPlay()
{
	Super::BeginPlay();

	Camera->SetRelativeLocation(FVector(0.0, 0.0, EyeHeight));
	// No motion blur for now: the camera look is its own milestone (M5).
	Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;
	Camera->PostProcessSettings.MotionBlurAmount = 0.f;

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
	SetActorLocation(Forest::ToWorld(X, Y));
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
}
