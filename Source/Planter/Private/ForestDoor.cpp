#include "ForestDoor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "ForestLink.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

AForestDoor::AForestDoor()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	// The door is one cell wide and two cells tall; (x, y) from the server is the point under its opening.
	// Local X is the way through the door, local Y runs along its width.
	const double Cell = Forest::CellSize;
	const double Thick = 14.0;
	const double Half = Cell * 0.5;
	const double Tall = Cell * 2.0;

	const auto MakePart = [this](const TCHAR* Name, UStaticMesh* Mesh, const FVector& Location, const FVector& Size)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Root);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocation(Location);
		// Engine basic shapes are 100 cm across.
		Part->SetRelativeScale3D(Size / 100.0);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		return Part;
	};

	LeftPost = MakePart(TEXT("LeftPost"), Cube.Object, FVector(0.0, -(Half - Thick * 0.5), Tall * 0.5), FVector(Thick, Thick, Tall));
	RightPost = MakePart(TEXT("RightPost"), Cube.Object, FVector(0.0, Half - Thick * 0.5, Tall * 0.5), FVector(Thick, Thick, Tall));
	Lintel = MakePart(TEXT("Lintel"), Cube.Object, FVector(0.0, 0.0, Tall - Thick * 0.5), FVector(Thick, Cell, Thick));
	// The black star hangs a little above the middle of the opening, as in the 2D drawing.
	Star = MakePart(TEXT("Star"), Sphere.Object, FVector(0.0, 0.0, Tall * 0.55), FVector(Cell * 0.76));

	DoorMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestSolid.M_ForestSolid")));
}

void AForestDoor::BeginPlay()
{
	Super::BeginPlay();

	if (UMaterialInterface* Material = DoorMaterial.LoadSynchronous())
	{
		FrameMID = UMaterialInstanceDynamic::Create(Material, this);
		FrameMID->SetVectorParameterValue(TEXT("Color"), FrameColor);
		StarMID = UMaterialInstanceDynamic::Create(Material, this);
		StarMID->SetVectorParameterValue(TEXT("Color"), StarColor);
		StarMID->SetScalarParameterValue(TEXT("Glow"), 0.f);
		LeftPost->SetMaterial(0, FrameMID);
		RightPost->SetMaterial(0, FrameMID);
		Lintel->SetMaterial(0, FrameMID);
		Star->SetMaterial(0, StarMID);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Door material %s is missing"), *DoorMaterial.ToString());
	}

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

void AForestDoor::HandleDoor(const FForestDoor& Door)
{
	if (bGhost)
	{
		return;
	}

	const bool bWasShown = Manifest > 0.0;

	if (Door.bJumped && bWasShown)
	{
		// Leave a copy imploding where the door vanished from.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AForestDoor* Ghost = GetWorld()->SpawnActor<AForestDoor>(GetClass(), FTransform(GetActorRotation(), Forest::ToWorld(Door.JumpX, Door.JumpY)), Params))
		{
			Ghost->bGhost = true;
			Ghost->GhostStart = GetWorld()->GetTimeSeconds();
			Ghost->GhostManifest = Manifest;
			Ghost->SetActorHiddenInGame(false);
		}
	}

	Manifest = Door.M;
	if (Manifest <= 0.0)
	{
		SetActorHiddenInGame(true);
		return;
	}

	Target = Forest::ToWorld(Door.X, Door.Y);
	if (Door.bJumped || !bWasShown)
	{
		// A jump (or a first appearance) is instant; only the imp's luring drift is a glide.
		SetActorLocation(Target);
	}
	SetActorHiddenInGame(false);
}

void AForestDoor::FacePlayer()
{
	if (const APlayerController* Controller = UGameplayStatics::GetPlayerController(this, 0))
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		const FVector ToViewer = ViewLocation - GetActorLocation();
		if (!ToViewer.IsNearlyZero(1.0))
		{
			SetActorRotation(FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(ToViewer.Y, ToViewer.X)), 0.0));
		}
	}
}

void AForestDoor::Apply(double InManifest, double Now)
{
	// Faint and small while it is only drawing near; the same slow flicker as the 2D door.
	const double Flicker = 0.82 + 0.18 * FMath::Sin(Now / 0.34) * FMath::Sin(Now / 0.91);
	SetActorScale3D(FVector(FMath::Lerp(0.25, 1.0, FMath::Clamp(InManifest, 0.0, 1.0))));
	if (FrameMID)
	{
		FrameMID->SetScalarParameterValue(TEXT("Glow"), static_cast<float>(InManifest * Flicker * 3.0));
	}
}

void AForestDoor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const double Now = GetWorld()->GetTimeSeconds();

	if (bGhost)
	{
		const double Left = 1.0 - (Now - GhostStart) / FMath::Max(0.01f, GhostSeconds);
		if (Left <= 0.0)
		{
			Destroy();
			return;
		}
		Apply(GhostManifest * Left, Now);
		SetActorScale3D(GetActorScale3D() * Left);
		return;
	}

	if (Manifest <= 0.0)
	{
		return;
	}

	const FVector Location = GetActorLocation();
	SetActorLocation(Location + (Target - Location) * FMath::Clamp(static_cast<double>(DeltaSeconds) * GlideSpeed, 0.0, 1.0));
	FacePlayer();
	Apply(Manifest, Now);
}
