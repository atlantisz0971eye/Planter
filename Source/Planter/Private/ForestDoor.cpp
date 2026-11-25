#include "ForestDoor.h"

#include "CableComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "ForestLink.h"
#include "ForestWall.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	/** The same number in, the same 0..1 out. */
	double Hash01(double N)
	{
		return FMath::Frac(FMath::Sin(N * 12.9898 + 4.1414) * 43758.5453);
	}

	double Smooth(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}
}

AForestDoor::AForestDoor()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	const auto MakeMesh = [this](const TCHAR* Name, USceneComponent* Parent)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Parent);
		// Nothing here is solid: walking is decided by the server's rules, not by physics.
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		return Part;
	};

	// Local X is the way through the door (it is turned toward whoever is looking), local Y runs along its width.
	Hang = CreateDefaultSubobject<USceneComponent>(TEXT("Hang"));
	Hang->SetupAttachment(Root);
	Door = MakeMesh(TEXT("Door"), Hang);

	Stand = CreateDefaultSubobject<USceneComponent>(TEXT("Stand"));
	Stand->SetupAttachment(Root);
	Keeper = MakeMesh(TEXT("Keeper"), Stand);
	Grip = CreateDefaultSubobject<USceneComponent>(TEXT("Grip"));
	Grip->SetupAttachment(Stand);

	Rope = CreateDefaultSubobject<UCableComponent>(TEXT("Rope"));
	Rope->SetupAttachment(Grip);
	Rope->bAttachStart = true;
	Rope->bAttachEnd = true;
	Rope->NumSegments = 12;
	Rope->NumSides = 6;
	Rope->CableWidth = 2.4f;
	Rope->SolverIterations = 6;
	Rope->TileMaterial = 4.f;
	// A jump is not a pull: the rope is simply there too, hanging as it was. The swing comes from the door.
	Rope->bResetAfterTeleport = true;
	Rope->TeleportDistanceThreshold = 300.f;
	Rope->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// The other sky's light, a little in front of the opening.
	SkyLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(Hang);
	SkyLight->SetRelativeLocation(FVector(45.0, 0.0, 125.0));
	SkyLight->bUseInverseSquaredFalloff = false;
	SkyLight->SetLightFalloffExponent(3.f);
	SkyLight->SetAttenuationRadius(520.f);
	SkyLight->SetIntensity(0.f);
	SkyLight->SetCastShadows(true);
	SkyLight->SetVolumetricScatteringIntensity(0.f);

	// What comes through the fog. None of it is lit, none of it throws a shadow.
	const auto Unshadowed = [](UStaticMeshComponent* Part)
	{
		Part->SetCastShadow(false);
		Part->SetVisibility(false);
		return Part;
	};
	Face = Unshadowed(MakeMesh(TEXT("Face"), Keeper));
	// Behind the door as the viewer sees it (local +X is toward them), so that door and keeper stand against it.
	Halo = Unshadowed(MakeMesh(TEXT("Halo"), Root));
	Flare = Unshadowed(MakeMesh(TEXT("Flare"), Root));
	// The planes sort by their middles: keep the face in front of both glows.
	Face->SetTranslucentSortPriority(2);
	Halo->SetTranslucentSortPriority(1);

	GlowMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Plane.Plane")));
	GlowMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_FogGlow.M_FogGlow")));
	ThroughFogMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ThroughFog.M_ThroughFog")));

	KeeperMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Forest/Door/SM_Goblin.SM_Goblin")));
	DoorMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Forest/Door/SM_CarcosaDoor.SM_CarcosaDoor")));
	SolidMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestSolid.M_ForestSolid")));
}

void AForestDoor::BeginPlay()
{
	Super::BeginPlay();

	if (UStaticMesh* Mesh = DoorMesh.LoadSynchronous())
	{
		Door->SetStaticMesh(Mesh);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Door mesh %s is missing"), *DoorMesh.ToString());
	}
	if (UStaticMesh* Mesh = KeeperMesh.LoadSynchronous())
	{
		Keeper->SetStaticMesh(Mesh);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Keeper mesh %s is missing"), *KeeperMesh.ToString());
	}
	Dress();

	// The mesh lifts its arm on its +Y side; mirrored, the arm is on the side the door is on.
	const FVector Hand = FVector(GripOffset.X, -GripOffset.Y, GripOffset.Z) * KeeperScale;
	Hang->SetRelativeLocation(FVector(0.0, 0.0, FloatHeight));
	Stand->SetRelativeLocation(KeeperOffset);
	Keeper->SetRelativeScale3D(FVector(KeeperScale, -KeeperScale, KeeperScale));
	Grip->SetRelativeLocation(Hand);

	Rope->SetAttachEndToComponent(Door);
	Rope->EndLocation = RingOffset;
	Rope->CableLength = static_cast<float>(FVector::Dist(KeeperOffset + Hand, FVector(0.0, 0.0, FloatHeight) + RingOffset) * RopeSlack);

	SkyLight->SetLightColor(LightColor);

	// The face: the keeper's own mesh a second time, every part of it clear except the mask. (The material pushes
	// it three centimetres toward the eye, so that it does not fight the mask it lies on for the same depth.)
	if (UMaterialInterface* Through = ThroughFogMaterial.LoadSynchronous())
	{
		Face->SetStaticMesh(Keeper->GetStaticMesh());
		UMaterialInstanceDynamic* Nothing = UMaterialInstanceDynamic::Create(Through, this);
		Nothing->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		FaceMID = UMaterialInstanceDynamic::Create(Through, this);
		FaceMID->SetVectorParameterValue(TEXT("Color"), MaskColor * FaceBrightness);
		FaceMID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		const int32 MaskSlot = Face->GetMaterialIndex(TEXT("CT_Mask"));
		for (int32 Slot = 0; Slot < Face->GetNumMaterials(); ++Slot)
		{
			Face->SetMaterial(Slot, Slot == MaskSlot ? FaceMID.Get() : Nothing);
		}
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Through-fog material %s is missing"), *ThroughFogMaterial.ToString());
	}

	// The two glows: upright discs turned to the viewer with the rest.
	UStaticMesh* Plane = GlowMesh.LoadSynchronous();
	UMaterialInterface* Glow = GlowMaterial.LoadSynchronous();
	if (Plane && Glow)
	{
		const auto Disc = [this, Plane, Glow](UStaticMeshComponent* Part, const FVector& Where, float Radius, const FLinearColor& Color)
		{
			Part->SetStaticMesh(Plane);
			Part->SetRelativeLocationAndRotation(Where, FRotator(90.0, 0.0, 0.0));
			Part->SetRelativeScale3D(FVector(Radius / 50.0));
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Glow, this);
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetScalarParameterValue(TEXT("Strength"), 0.f);
			Part->SetMaterial(0, MID);
			return MID;
		};
		HaloMID = Disc(Halo, FVector(-110.0, 0.0, FloatHeight + 118.0), HaloRadius, HaloColor);
		FlareMID = Disc(Flare, FVector(-230.0, 0.0, FloatHeight + 150.0), FlashRadius, FlashColor);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Glow mesh %s or material %s is missing"), *GlowMesh.ToString(), *GlowMaterial.ToString());
	}

	SetShown(false);
	SetActorHiddenInGame(true);

	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.AddUObject(this, &AForestDoor::HandleSnapshot);
		Link->OnDoor.AddUObject(this, &AForestDoor::HandleDoor);
	}
}

void AForestDoor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnDoor.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AForestDoor::Dress()
{
	// Each slot keeps the material the mesh asset gives it; here it only gets its colours.
	const auto Tint = [](UStaticMeshComponent* Part, const TCHAR* Slot) -> UMaterialInstanceDynamic*
	{
		const int32 Index = Part->GetMaterialIndex(FName(Slot));
		return Index == INDEX_NONE ? nullptr : Part->CreateDynamicMaterialInstance(Index);
	};
	const auto Solid = [](UMaterialInstanceDynamic* MID, const FLinearColor& Color, float Glow)
	{
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetScalarParameterValue(TEXT("Glow"), Glow);
		}
	};

	if (UMaterialInstanceDynamic* Robe = Tint(Keeper, TEXT("CT_Robe")))
	{
		Robe->SetVectorParameterValue(TEXT("Color"), RobeColor);
	}
	MaskMID = Tint(Keeper, TEXT("CT_Mask"));
	Solid(MaskMID, MaskColor, MaskGlow);
	Solid(Tint(Keeper, TEXT("CT_Skin")), SkinColor, 0.f);
	Solid(Tint(Keeper, TEXT("CT_Void")), FLinearColor(0.001f, 0.001f, 0.001f), 0.f);

	if (UMaterialInstanceDynamic* Wood = Tint(Door, TEXT("CT_Wood")))
	{
		Wood->SetScalarParameterValue(TEXT("Brightness"), WoodBrightness);
	}
	Solid(Tint(Door, TEXT("CT_Iron")), FLinearColor(0.012f, 0.011f, 0.01f), 0.f);
	SkyMID = Tint(Door, TEXT("CT_Sky"));
	if (SkyMID)
	{
		SkyMID->SetScalarParameterValue(TEXT("Brightness"), 0.f);
	}

	if (UMaterialInterface* Material = SolidMaterial.LoadSynchronous())
	{
		UMaterialInstanceDynamic* RopeMID = UMaterialInstanceDynamic::Create(Material, this);
		Solid(RopeMID, RopeColor, 0.f);
		Rope->SetMaterial(0, RopeMID);
	}
}

void AForestDoor::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	if (bGhost)
	{
		Destroy();
		return;
	}
	Manifest = 0.0;
	HandleDoor(Snapshot.Door);
}

void AForestDoor::HandleDoor(const FForestDoor& InDoor)
{
	if (bGhost)
	{
		return;
	}

	const bool bWasShown = Manifest > 0.0;

	if (InDoor.bJumped && bWasShown && bSeen)
	{
		// What is left where it was: the keeper's shape for a few frames, and the opening shutting.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AForestDoor* Ghost = GetWorld()->SpawnActor<AForestDoor>(GetClass(), FTransform(GetActorRotation(), GetActorLocation()), Params))
		{
			Ghost->bGhost = true;
			Ghost->GhostStart = GetWorld()->GetTimeSeconds();
			Ghost->Hang->SetRelativeTransform(Hang->GetRelativeTransform());
			Ghost->Stand->SetRelativeTransform(Stand->GetRelativeTransform());
			Ghost->SetShown(true);
			Ghost->Rope->SetVisibility(false);
			Ghost->Face->SetVisibility(false);
			Ghost->SetActorHiddenInGame(false);
		}
	}

	Manifest = InDoor.M;
	if (Manifest <= 0.0)
	{
		bSeen = false;
		SetShown(false);
		SetActorHiddenInGame(true);
		return;
	}
	// The actor itself stays on from here: only its parts come and go with the glimpses, so that the flash of
	// an arrival shows even while the pair is not yet to be seen.
	SetActorHiddenInGame(false);

	Target = Forest::OnGround(InDoor.X, InDoor.Y);
	if (InDoor.bJumped || !bWasShown)
	{
		// A jump (or a first appearance) is instant. Only the lure is a walk.
		SetActorLocation(Target);
		TurnToViewer(0.f, true);
		Arrive();
		FlashStart = GetWorld()->GetTimeSeconds();
	}
}

void AForestDoor::SetShown(bool bShown)
{
	Hang->SetVisibility(bShown, true);
	Stand->SetVisibility(bShown, true);
	if (!bShown)
	{
		Halo->SetVisibility(false);
	}
	// The face is only ever switched on by Veil.
	Face->SetVisibility(false);
}

double AForestDoor::Covered(double Cells)
{
	if (!Edge.IsValid())
	{
		Edge = Cast<AForestWall>(UGameplayStatics::GetActorOfClass(this, AForestWall::StaticClass()));
	}
	if (!Edge.IsValid())
	{
		return 1.0;
	}
	// Height fog lets through exp(-density * 0.001 * cm) of what is behind it.
	return 1.0 - FMath::Exp(-static_cast<double>(Edge->GetFogDensity()) * 0.001 * Cells * Forest::CellSize);
}

void AForestDoor::Veil(double Cells, double Present, double Now)
{
	// Neither is there in clear air: there is no fog for the mask to come through, or for the light to hang in.
	const double Fogged = bSeen ? Covered(Cells) : 0.0;

	// The face: from far it fades in, and near, where the fog has drawn back, the keeper itself takes its place.
	const double In = 1.0 - Smooth((Cells - FaceFarCells.X) / FMath::Max(0.1, FaceFarCells.Y - FaceFarCells.X));
	const double Out = Smooth((Cells - FaceNearCells.X) / FMath::Max(0.1, FaceNearCells.Y - FaceNearCells.X));
	const double Seen = Fogged * In * Out * Present;
	if (FaceMID)
	{
		FaceMID->SetScalarParameterValue(TEXT("Opacity"), static_cast<float>(Seen));
		Face->SetVisibility(Seen > 0.004);
	}

	// The glow behind the door, with the door's own slow flicker.
	const double Near = 1.0 - Smooth((Cells - HaloCells.X) / FMath::Max(0.1, HaloCells.Y - HaloCells.X));
	const double Lit = Fogged * Near * Present * (0.86 + 0.14 * FMath::Sin(Now / 0.34) * FMath::Sin(Now / 0.91));
	if (HaloMID)
	{
		HaloMID->SetScalarParameterValue(TEXT("Strength"), static_cast<float>(HaloBrightness * Lit));
		Halo->SetVisibility(Lit > 0.004);
	}
}

void AForestDoor::Flash(double Cells, double Now)
{
	if (bFlashNow)
	{
		bFlashNow = false;
		FlashStart = Now;
	}
	if (!FlareMID)
	{
		return;
	}
	// Sheet lightning with no thunder: up at once, down in a fifth of a second, and a weaker flicker after it.
	const double Age = Now - FlashStart;
	double Lit = 0.0;
	if (Age >= 0.0 && Age < 0.7)
	{
		Lit = FMath::Exp(-Age / 0.085);
		if (Age > 0.17)
		{
			Lit += 0.55 * FMath::Exp(-(Age - 0.17) / 0.06);
		}
		Lit *= FMath::Min(1.0, Age / 0.025);
	}
	const double Reach = 1.0 - Smooth((Cells - FlashCells.X) / FMath::Max(0.1, FlashCells.Y - FlashCells.X));
	const double Strength = FlashBrightness * Lit * Reach * Covered(Cells);
	FlareMID->SetScalarParameterValue(TEXT("Strength"), static_cast<float>(Strength));
	Flare->SetVisibility(Strength > 0.002);
}

float AForestDoor::GetPull() const
{
	return bGhost || Manifest <= 0.0 ? 0.f : static_cast<float>(Smooth(Manifest / PullFullAt));
}

FVector AForestDoor::GetHeart() const
{
	// The sill is 14 cm above the mesh's pivot and the opening is 208 cm tall.
	return Hang->GetComponentTransform().TransformPosition(FVector(0.0, 0.0, 118.0));
}

void AForestDoor::Arrive()
{
	// It is already there, and the door has not caught up with having moved.
	const auto Either = []() { return FMath::RandBool() ? 1.0 : -1.0; };
	SwingSpeed = FVector2D(Either() * FMath::FRandRange(0.6, 1.0), Either() * FMath::FRandRange(0.3, 0.7)) * ArrivalSwing;
	Walking = 0.0;
}

bool AForestDoor::Glimpsed(double Now) const
{
	if (Manifest >= SteadyAt)
	{
		return true;
	}
	// Time is cut into stretches; each stretch holds one glimpse or none. The nearer m is to SteadyAt,
	// the fewer stretches are empty and the longer the glimpse lasts.
	const double Near = Manifest / SteadyAt;
	const double Slot = Now / GlimpseEvery;
	const double Index = FMath::FloorToDouble(Slot);
	const double Along = Slot - Index;
	if (Hash01(Index) > FMath::Lerp(0.35, 1.0, Near))
	{
		return false;
	}
	const double Length = FMath::Min(1.0, FMath::Lerp(GlimpseSeconds.X, GlimpseSeconds.Y, Near * Near) / GlimpseEvery);
	const double Start = Hash01(Index * 7.0 + 3.0) * (1.0 - Length);
	return Along >= Start && Along <= Start + Length;
}

void AForestDoor::TurnToViewer(float DeltaSeconds, bool bAtOnce)
{
	const APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0);
	if (!Player)
	{
		return;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	Player->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector ToViewer = ViewLocation - GetActorLocation();
	if (ToViewer.IsNearlyZero(1.0))
	{
		return;
	}
	const FRotator Wanted(0.0, FMath::RadiansToDegrees(FMath::Atan2(ToViewer.Y, ToViewer.X)), 0.0);
	SetActorRotation(bAtOnce ? Wanted : FMath::RInterpTo(GetActorRotation(), Wanted, DeltaSeconds, TurnSpeed));
}

void AForestDoor::Pose(float DeltaSeconds, double Now, const FVector& Velocity)
{
	const double Step = FMath::Min(static_cast<double>(DeltaSeconds), 0.05);
	const FVector Local = GetActorRotation().UnrotateVector(Velocity);
	const double Speed = Local.Size2D();
	Walking = FMath::FInterpTo(Walking, Speed > 8.0 ? 1.0 : 0.0, Step, 5.0);

	// The door: a slow pendulum. Dragged, its top trails behind the way it is pulled.
	const FVector2D Trailing(-Local.Y * TrailPerSpeed, Local.X * TrailPerSpeed);
	SwingSpeed += ((Trailing - Swing) * SwingStiffness - SwingSpeed * SwingDamping) * Step;
	Swing += SwingSpeed * Step;
	Swing.X = FMath::Clamp(Swing.X, -28.0, 28.0);
	Swing.Y = FMath::Clamp(Swing.Y, -28.0, 28.0);
	// It is never quite still.
	const FVector2D Idle(1.4 * FMath::Sin(Now * 0.61), 1.0 * FMath::Sin(Now * 0.47 + 1.3));
	Hang->SetRelativeLocationAndRotation(
		FVector(0.0, 0.0, FloatHeight + BobHeight * FMath::Sin(Now * 0.8)),
		FRotator(Swing.Y + Idle.Y, 0.0, Swing.X + Idle.X));

	// The keeper. Walking: short quick steps, rocking from foot to foot, leaning the way it goes, and all the
	// while turned to whoever is looking. Standing: it breathes.
	Stride += Step * Speed / 26.0 * UE_DOUBLE_PI;
	const FVector Way = Local.GetSafeNormal2D();
	const double Lean = 7.0 * Walking;
	// The ground under the keeper is not the ground under the door.
	const FVector Feet = GetActorLocation() + GetActorRotation().RotateVector(KeeperOffset);
	const double Footing = Forest::GroundHeightAt(Feet) - GetActorLocation().Z;
	Stand->SetRelativeLocationAndRotation(
		KeeperOffset + FVector(0.0, 0.0, Footing + FMath::Abs(FMath::Sin(Stride)) * 3.0 * Walking),
		FRotator(-Way.X * Lean, 0.0, Way.Y * Lean + 4.0 * FMath::Sin(Stride) * Walking + 1.2 * FMath::Sin(Now * 0.9)));
	Keeper->SetRelativeScale3D(FVector(KeeperScale, -KeeperScale, KeeperScale * (1.0 + 0.012 * FMath::Sin(Now * 1.7))));
}

void AForestDoor::Shine(double Strength, double Now)
{
	// The same slow flicker as the 2D door.
	const double Lit = Strength * (0.86 + 0.14 * FMath::Sin(Now / 0.34) * FMath::Sin(Now / 0.91));
	if (SkyMID)
	{
		SkyMID->SetScalarParameterValue(TEXT("Brightness"), static_cast<float>(SkyBrightness * Lit));
	}
	SkyLight->SetIntensity(static_cast<float>(LightIntensity * Lit));
}

void AForestDoor::TickGhost(double Now)
{
	const double Age = Now - GhostStart;
	const double T = Age / FMath::Max(0.01f, GhostSeconds);
	if (T >= 1.0)
	{
		Destroy();
		return;
	}
	Keeper->SetVisibility(Age < AfterimageSeconds);

	// The opening shuts like an eye: the door narrows to a line of light, then the line shortens to nothing.
	const double Wide = FMath::Max(0.012, 1.0 - Smooth(T / 0.55));
	const double Tall = FMath::Max(0.01, 1.0 - Smooth((T - 0.45) / 0.55));
	Door->SetRelativeScale3D(FVector(1.0, Wide, Tall));
	Door->SetRelativeLocation(FVector(0.0, 0.0, (1.0 - Tall) * 118.0));
	if (SkyMID)
	{
		SkyMID->SetScalarParameterValue(TEXT("Brightness"), static_cast<float>(SkyBrightness * (1.0 + 4.0 * T)));
	}
	SkyLight->SetIntensity(static_cast<float>(LightIntensity * 2.0 * (1.0 - T)));
}

void AForestDoor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const double Now = GetWorld()->GetTimeSeconds();

	if (bGhost)
	{
		TickGhost(Now);
		return;
	}
	if (Manifest <= 0.0)
	{
		return;
	}

	const FVector Before = GetActorLocation();
	FVector After = FMath::VInterpConstantTo(Before, Target, DeltaSeconds, WalkCellsPerSecond * Forest::CellSize);
	After.Z = Forest::GroundHeightAt(After);
	if (FVector::Dist2D(After, Target) > 4.0 * Forest::CellSize)
	{
		// Left far behind (a long hitch, a reconnect): be there.
		After = Target;
		Arrive();
		SetActorLocation(After);
		TurnToViewer(0.f, true);
		Pose(DeltaSeconds, Now, FVector::ZeroVector);
	}
	else
	{
		SetActorLocation(After);
		TurnToViewer(DeltaSeconds, false);
		Pose(DeltaSeconds, Now, DeltaSeconds > UE_KINDA_SMALL_NUMBER ? (After - Before) / DeltaSeconds : FVector::ZeroVector);
	}

	const bool bNow = Glimpsed(Now);
	if (bNow != bSeen)
	{
		bSeen = bNow;
		SetShown(bSeen);
	}
	// Dark to anyone far off (see GlowCells).
	double Cells = 0.0;
	if (const APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0))
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		Player->GetPlayerViewPoint(ViewLocation, ViewRotation);
		Cells = FVector::Dist2D(ViewLocation, GetActorLocation()) / Forest::CellSize;
	}
	const double Glow = 1.0 - Smooth((Cells - GlowCells.X) / FMath::Max(0.1, GlowCells.Y - GlowCells.X));
	// Dimmer while it is still only arriving; full once the server would let it be walked through and beyond.
	const double Present = FMath::Lerp(0.55, 1.0, Smooth((Manifest - SteadyAt) / FMath::Max(0.01, 1.0 - SteadyAt)));
	Shine(Glow * Present, Now);
	Veil(Cells, Present, Now);
	Flash(Cells, Now);
}
