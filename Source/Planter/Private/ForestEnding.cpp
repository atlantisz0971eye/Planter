#include "ForestEnding.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDevice.h"
#include "ForestLink.h"
#include "ForestTrees.h"
#include "ForestWalker.h"
#include "ForestWall.h"
#include "ForestYasmine.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	UForestLink* EndingLink(const AActor* Actor)
	{
		const UGameInstance* GameInstance = Actor ? Actor->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}

	template <typename T>
	T* FindOne(UWorld* World)
	{
		for (TActorIterator<T> It(World); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}
}

AForestEnding::AForestEnding()
{
	PrimaryActorTick.bCanEverTick = true;

	Room = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Room"));
	SetRootComponent(Room);
	Room->SetMobility(EComponentMobility::Movable);
	// The walker keeps inside the walls by arithmetic, like everything else here.
	Room->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Room->SetCanEverAffectNavigation(false);

	Yarn = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Yarn"));
	Yarn->SetupAttachment(Room);
	Yarn->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Yarn->SetCanEverAffectNavigation(false);

	Mist = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mist"));
	Mist->SetupAttachment(Room);
	Mist->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mist->SetCanEverAffectNavigation(false);
	Mist->SetCastShadow(false);
	MistMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_CeilingMist.M_CeilingMist")));

	Bulb = CreateDefaultSubobject<UPointLightComponent>(TEXT("Bulb"));
	Bulb->SetupAttachment(Room);
	Bulb->bUseInverseSquaredFalloff = false;
	Bulb->SetLightFalloffExponent(2.f);
	Bulb->SetAttenuationRadius(1100.f);
	Bulb->SetIntensity(0.f);
	Bulb->SetCastShadows(true);
	Bulb->SetVolumetricScatteringIntensity(0.f);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	BulbGlass = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BulbGlass"));
	BulbGlass->SetupAttachment(Room);
	BulbGlass->SetStaticMesh(Sphere.Object);
	BulbGlass->SetRelativeScale3D(FVector(0.075, 0.075, 0.1));
	BulbGlass->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BulbGlass->SetCastShadow(false);

	BrickMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_EndingBrick.M_EndingBrick")));
	SolidMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestSolid.M_ForestSolid")));
	YasmineClass = AForestYasmine::StaticClass();
}

void AForestEnding::BeginPlay()
{
	Super::BeginPlay();

	SetActorLocation(FVector(0.0, 0.0, Altitude));
	BuildRoom();

	if (UMaterialInterface* Material = SolidMaterial.LoadSynchronous())
	{
		YarnMID = UMaterialInstanceDynamic::Create(Material, this);
		YarnMID->SetVectorParameterValue(TEXT("Color"), YarnColor);
		YarnMID->SetScalarParameterValue(TEXT("Glow"), 0.f);
		UMaterialInstanceDynamic* Glass = UMaterialInstanceDynamic::Create(Material, this);
		Glass->SetVectorParameterValue(TEXT("Color"), BulbColor);
		Glass->SetScalarParameterValue(TEXT("Glow"), 40.f);
		BulbGlass->SetMaterial(0, Glass);
	}
	const FVector BulbPlace(0.0, 0.0, RoomSize.Z - BulbDrop);
	Bulb->SetRelativeLocation(BulbPlace);
	Bulb->SetLightColor(BulbColor);
	BulbGlass->SetRelativeLocation(BulbPlace);
	SetActorHiddenInGame(true);

	if (UForestLink* Link = EndingLink(this))
	{
		Link->OnSnapshot.AddUObject(this, &AForestEnding::HandleSnapshot);
		Link->OnOver.AddUObject(this, &AForestEnding::HandleOver);
		Link->OnEpilogue.AddUObject(this, &AForestEnding::HandleEpilogue);
		Link->OnMind.AddUObject(this, &AForestEnding::HandleMind);
	}
}

void AForestEnding::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = EndingLink(this))
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnOver.RemoveAll(this);
		Link->OnEpilogue.RemoveAll(this);
		Link->OnMind.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AForestEnding::BuildRoom()
{
	// Six faces seen from inside, each with UVs in metres so the bricks are their real size and course round the corners.
	const double HX = RoomSize.X * 0.5;
	const double HY = RoomSize.Y * 0.5;
	const double H = RoomSize.Z;
	struct FFace
	{
		FVector Corner;
		FVector Along;
		FVector Up;
		FVector Inward;
	};
	const FFace Faces[] = {
		{ FVector(-HX, -HY, 0.0), FVector(2 * HX, 0.0, 0.0), FVector(0.0, 2 * HY, 0.0), FVector(0.0, 0.0, 1.0) },   // floor
		{ FVector(-HX, -HY, H), FVector(2 * HX, 0.0, 0.0), FVector(0.0, 2 * HY, 0.0), FVector(0.0, 0.0, -1.0) },    // ceiling
		{ FVector(-HX, -HY, 0.0), FVector(2 * HX, 0.0, 0.0), FVector(0.0, 0.0, H), FVector(0.0, 1.0, 0.0) },        // the long walls
		{ FVector(-HX, HY, 0.0), FVector(2 * HX, 0.0, 0.0), FVector(0.0, 0.0, H), FVector(0.0, -1.0, 0.0) },
		{ FVector(-HX, -HY, 0.0), FVector(0.0, 2 * HY, 0.0), FVector(0.0, 0.0, H), FVector(1.0, 0.0, 0.0) },        // the end walls
		{ FVector(HX, -HY, 0.0), FVector(0.0, 2 * HY, 0.0), FVector(0.0, 0.0, H), FVector(-1.0, 0.0, 0.0) },
	};

	TArray<FVector> Points;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FProcMeshTangent> Tangents;
	for (const FFace& Face : Faces)
	{
		const int32 First = Points.Num();
		const FVector2D Size(Face.Along.Size() / 100.0, Face.Up.Size() / 100.0);
		Points.Append({ Face.Corner, Face.Corner + Face.Along, Face.Corner + Face.Along + Face.Up, Face.Corner + Face.Up });
		UVs.Append({ FVector2D(0.0, Size.Y), FVector2D(Size.X, Size.Y), FVector2D(Size.X, 0.0), FVector2D(0.0, 0.0) });
		for (int32 I = 0; I < 4; ++I)
		{
			Normals.Add(Face.Inward);
			Tangents.Add(FProcMeshTangent(Face.Along.GetSafeNormal(), false));
		}
		// Unreal's front faces wind so that (B-A)x(C-A) points into the surface, away from the side that is seen.
		const bool bFlip = FVector::DotProduct(FVector::CrossProduct(Face.Along, Face.Up), Face.Inward) > 0.0;
		if (bFlip)
		{
			Triangles.Append({ First, First + 2, First + 1, First, First + 3, First + 2 });
		}
		else
		{
			Triangles.Append({ First, First + 1, First + 2, First, First + 2, First + 3 });
		}
	}
	Room->CreateMeshSection_LinearColor(0, Points, Triangles, Normals, UVs, TArray<FLinearColor>(), Tangents, false);
	if (UMaterialInterface* Material = BrickMaterial.LoadSynchronous())
	{
		Room->SetMaterial(0, Material);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Brick material %s is missing"), *BrickMaterial.ToString());
	}
}

void AForestEnding::HandleMind(const FForestMind& Mind)
{
	Concepts = FMath::Max(Concepts, Mind.Nodes);
}

void AForestEnding::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	// A new forest empties the room. Joining a walk that already ended at the door opens it again.
	Close();
	Concepts = 0;
	if (Snapshot.Over.bValid)
	{
		HandleOver(Snapshot.Over);
	}
}

void AForestEnding::HandleOver(const FForestOver& Over)
{
	if (Over.Reason != TEXT("door"))
	{
		return;
	}
	Words = Over.Epilogue;
	// Opened on the next tick, when everyone else has heard that the walk is over.
	bWanted = true;
}

void AForestEnding::HandleEpilogue(const TArray<FString>& Lines)
{
	Words = Lines;
	bSpoken = false;
}

void AForestEnding::Open()
{
	UWorld* World = GetWorld();
	AForestWalker* Walker = Cast<AForestWalker>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!World || !Walker)
	{
		return;
	}
	bWanted = false;
	bOpen = true;
	bSpoken = false;
	OpenedAt = World->GetTimeSeconds();
	SetActorHiddenInGame(false);
	Bulb->SetIntensity(BulbIntensity);

	const FVector Floor = GetActorLocation();
	const UForestLink* Link = EndingLink(this);
	const FForestSpace* Space = Link ? &Link->GetSpace() : nullptr;

	// The forest as it stood, hung from the ceiling: sized so that the whole space fits between the walls.
	FVector2D Centre(0.5, 0.5);
	double Reach = 16.0;
	if (Space && Space->bValid)
	{
		Centre = FVector2D(Space->Cx, Space->Cy);
		Reach = 4.0;
		for (const double Radius : Space->R)
		{
			Reach = FMath::Max(Reach, Radius);
		}
	}
	for (const FVector2D& Step : Walker->GetTrail())
	{
		Reach = FMath::Max(Reach, FVector2D::Distance(Step, Centre));
	}
	const double CmPerCell = (FMath::Min(RoomSize.X, RoomSize.Y) * 0.5 - CeilingMargin) / (Reach + 1.0);
	int32 Hung = 0;
	if (AForestTrees* Trees = FindOne<AForestTrees>(World))
	{
		Hung = Trees->Hang(Floor + FVector(0.0, 0.0, RoomSize.Z - 0.5), CmPerCell / Forest::CellSize, Forest::ToWorld(Centre.X, Centre.Y));
	}
	LayYarn(Walker->GetTrail(), Centre, CmPerCell);
	LayMist(Space, CmPerCell);

	if (AForestWall* Wall = FindOne<AForestWall>(World))
	{
		Wall->SetStill(true);
	}

	// Yasmine, toward the far wall; the walker arrives at the near one, facing her.
	if (!Yasmine)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Yasmine = World->SpawnActor<AForestYasmine>(YasmineClass ? *YasmineClass : AForestYasmine::StaticClass(), FTransform::Identity, Params);
	}
	if (Yasmine)
	{
		Yasmine->SetActorLocationAndRotation(Floor + FVector(RoomSize.X * 0.5 - Standing.X, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
		Yasmine->SetActorHiddenInGame(false);
		Yasmine->Arrive(Concepts);
	}
	Walker->EnterRoom(Floor, FVector2D(-RoomSize.X * 0.5 + Standing.Y, 0.0), 0.0, FVector2D(RoomSize.X * 0.5 - 45.0, RoomSize.Y * 0.5 - 45.0));
	// They stand where they arrived until she has gathered and been read.
	Walker->SetHeld(true);
	bHolding = true;
	if (AForestDevice* Device = Walker->GetDevice())
	{
		Device->SetMood(TEXT("YASMINE"));
		Device->SetQuiet(true);
	}
	UE_LOG(LogForest, Log, TEXT("The room beyond the door: %d trees hung, %d steps of yarn, %.1f cm to a cell"), Hung, Walker->GetTrail().Num(), CmPerCell);
}

void AForestEnding::Close()
{
	bWanted = false;
	Words.Reset();
	if (!bOpen)
	{
		return;
	}
	bOpen = false;
	bHolding = false;
	SetActorHiddenInGame(true);
	Bulb->SetIntensity(0.f);
	Yarn->ClearAllMeshSections();
	Mist->ClearAllMeshSections();
	if (const AForestWalker* Walker = Cast<AForestWalker>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		if (AForestDevice* Device = Walker->GetDevice())
		{
			Device->StopReading();
			Device->SetQuiet(false);
		}
	}
	if (UWorld* World = GetWorld())
	{
		if (AForestTrees* Trees = FindOne<AForestTrees>(World))
		{
			Trees->Unhang();
		}
		if (AForestWall* Wall = FindOne<AForestWall>(World))
		{
			Wall->SetStill(false);
		}
	}
	if (Yasmine)
	{
		Yasmine->Destroy();
		Yasmine = nullptr;
	}
}

void AForestEnding::LayYarn(const TArray<FVector2D>& Trail, const FVector2D& Centre, double CmPerCell)
{
	Yarn->ClearAllMeshSections();
	if (Trail.Num() < 2)
	{
		return;
	}
	// At most a couple of thousand points: a long walk is thinned, not cut short.
	const int32 Every = FMath::Max(1, FMath::CeilToInt32(Trail.Num() / 2400.0));
	TArray<FVector> Line;
	for (int32 I = 0; I < Trail.Num(); I += Every)
	{
		// The forest was turned over to hang it: its y runs the other way up here. The yarn is slack between steps.
		const FVector2D Off = (Trail[I] - Centre) * CmPerCell;
		const double Slack = FMath::Square(FMath::Sin(I * 0.37)) * 0.6 + 0.4 * FMath::Square(FMath::Sin(I * 0.05 + 1.0));
		Line.Add(FVector(Off.X, -Off.Y, RoomSize.Z - 1.5 - YarnSag * Slack));
	}

	const int32 Sides = 5;
	const double Radius = YarnThickness * 0.5;
	TArray<FVector> Points;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	for (int32 I = 0; I < Line.Num(); ++I)
	{
		const FVector Way = (Line[FMath::Min(I + 1, Line.Num() - 1)] - Line[FMath::Max(I - 1, 0)]).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector Side = FVector::CrossProduct(Way, FVector::UpVector).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
		const FVector Other = FVector::CrossProduct(Way, Side);
		for (int32 S = 0; S < Sides; ++S)
		{
			const double Angle = static_cast<double>(S) / Sides * UE_DOUBLE_TWO_PI;
			const FVector Out = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
			Points.Add(Line[I] + Out * Radius);
			Normals.Add(Out);
			UVs.Add(FVector2D(I * 0.25, static_cast<double>(S) / Sides));
		}
		if (I > 0)
		{
			const int32 A = (I - 1) * Sides;
			const int32 B = I * Sides;
			for (int32 S = 0; S < Sides; ++S)
			{
				const int32 Next = (S + 1) % Sides;
				// The material is two-sided, so one winding serves.
				Triangles.Append({ A + S, B + S, A + Next, A + Next, B + S, B + Next });
			}
		}
	}
	Yarn->CreateMeshSection_LinearColor(0, Points, Triangles, Normals, UVs, TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	if (YarnMID)
	{
		Yarn->SetMaterial(0, YarnMID);
	}
}

void AForestEnding::Speak()
{
	const AForestWalker* Walker = Cast<AForestWalker>(UGameplayStatics::GetPlayerPawn(this, 0));
	AForestDevice* Device = Walker ? Walker->GetDevice() : nullptr;
	if (!Device)
	{
		return;
	}
	// Her lines, a few to a page, with a gap between them.
	TArray<FString> Pages;
	FString Page;
	int32 Rows = 0;
	for (const FString& Line : Words)
	{
		// (a Chinese character is as wide as two letters)
		int32 Wide = 0;
		for (const TCHAR Letter : Line)
		{
			Wide += Letter >= 0x2E80 ? 2 : 1;
		}
		const int32 Need = Wide / 16 + 2;
		if (!Page.IsEmpty() && Rows + Need > 9)
		{
			Pages.Add(Page);
			Page.Reset();
			Rows = 0;
		}
		Page += (Page.IsEmpty() ? TEXT("") : TEXT("\n\n")) + Line;
		Rows += Need;
	}
	if (!Page.IsEmpty())
	{
		Pages.Add(Page);
	}
	Device->Read(TEXT("YASMINE"), Pages);
	bSpoken = true;
}

void AForestEnding::LayMist(const FForestSpace* Space, double CmPerCell)
{
	Mist->ClearAllMeshSections();
	UMaterialInterface* Material = MistMaterial.IsNull() ? nullptr : MistMaterial.LoadSynchronous();
	if (!Material || MistLayers <= 0 || CmPerCell <= 0.0)
	{
		return;
	}
	const bool bShape = Space && Space->bValid && Space->R.Num() > 0;
	// The space starts 16 cells across the radius and is lost at 3: the nearer to lost, the more mist everywhere.
	const double Closed = bShape ? FMath::Clamp(1.0 - (Space->REq - 3.0) / 13.0, 0.0, 1.0) : 0.3;
	const int32 AcrossX = 40;
	const int32 AcrossY = 32;
	const double HalfX = RoomSize.X * 0.5 - 1.0;
	const double HalfY = RoomSize.Y * 0.5 - 1.0;

	TArray<FVector> Points;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	for (int32 Layer = 0; Layer < MistLayers; ++Layer)
	{
		const double Drop = FMath::Lerp(MistDepth.X, MistDepth.Y, MistLayers > 1 ? static_cast<double>(Layer) / (MistLayers - 1) : 0.0);
		const int32 First = Points.Num();
		for (int32 IY = 0; IY <= AcrossY; ++IY)
		{
			for (int32 IX = 0; IX <= AcrossX; ++IX)
			{
				const double PX = FMath::Lerp(-HalfX, HalfX, static_cast<double>(IX) / AcrossX);
				const double PY = FMath::Lerp(-HalfY, HalfY, static_cast<double>(IY) / AcrossY);
				// How far out toward the edge of the space this point hangs (the forest was turned over: its y is the other way).
				double Share = 1.2;
				if (bShape)
				{
					const FVector2D Off(PX / CmPerCell, -PY / CmPerCell);
					const double Edge = Space->WallAt(FMath::Atan2(Off.Y, Off.X));
					Share = Edge > 0.1 ? Off.Size() / Edge : 1.2;
				}
				const double Thick = FMath::SmoothStep(0.45, 1.05, Share);
				const double Alpha = FMath::Lerp(MistThickness.X, MistThickness.Y, Thick) * FMath::Lerp(0.6, 1.5, Closed);
				Points.Add(FVector(PX, PY, RoomSize.Z - Drop));
				Normals.Add(FVector(0.0, 0.0, -1.0));
				UVs.Add(FVector2D(static_cast<double>(IX) / AcrossX, static_cast<double>(IY) / AcrossY));
				Colors.Add(FLinearColor(1.f, 1.f, 1.f, static_cast<float>(FMath::Clamp(Alpha, 0.0, 1.0))));
			}
		}
		for (int32 IY = 0; IY < AcrossY; ++IY)
		{
			for (int32 IX = 0; IX < AcrossX; ++IX)
			{
				const int32 A = First + IY * (AcrossX + 1) + IX;
				const int32 B = A + 1;
				const int32 C = A + AcrossX + 1;
				const int32 D = C + 1;
				Triangles.Append({ A, C, B, B, C, D });
			}
		}
	}
	Mist->CreateMeshSection_LinearColor(0, Points, Triangles, Normals, UVs, Colors, TArray<FProcMeshTangent>(), false);
	if (!MistMID)
	{
		MistMID = UMaterialInstanceDynamic::Create(Material, this);
	}
	MistMID->SetVectorParameterValue(TEXT("Color"), MistColor);
	MistMID->SetScalarParameterValue(TEXT("Opacity"), 1.f);
	Mist->SetMaterial(0, MistMID);
	UE_LOG(LogForest, Log, TEXT("Mist under the ceiling: %d sheets, the space was %.0f%% closed"), MistLayers, Closed * 100.0);
}

void AForestEnding::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bWanted && !bOpen)
	{
		Open();
	}
	if (!bOpen)
	{
		return;
	}
	// She speaks once she has gathered, or as soon after that as the server has her words: the device is lifted
	// for the walker and what she says is read from it.
	const double Since = GetWorld()->GetTimeSeconds() - OpenedAt;
	if (!bSpoken && Words.Num() > 0 && Since >= SpeakAfter)
	{
		Speak();
	}
	// Then the room is theirs to walk. (If her words never come, nobody is kept standing for ever.)
	if (bHolding)
	{
		AForestWalker* Walker = Cast<AForestWalker>(UGameplayStatics::GetPlayerPawn(this, 0));
		const AForestDevice* Device = Walker ? Walker->GetDevice() : nullptr;
		if (!Walker || (bSpoken && (!Device || !Device->IsReading())) || (!bSpoken && Since > SpeakAfter + 20.0))
		{
			if (Walker)
			{
				Walker->SetHeld(false);
			}
			bHolding = false;
		}
	}
}
