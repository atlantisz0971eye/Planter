#include "ForestTrees.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "ForestLink.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr int32 NumTreeFloats = 6;

	const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);

	/** Same lineage colours as the 2D client: human amber, AI blue-violet, wild green. */
	FLinearColor LineageColor(const FForestCell& Cell)
	{
		const FVector3f Human(232.f, 160.f, 74.f);
		const FVector3f Ai(122.f, 156.f, 255.f);
		const FVector3f Wild(79.f, 154.f, 90.f);
		const FVector3f Mix = Human * Cell.H + Ai * Cell.A + Wild * Cell.W;
		return FLinearColor::FromSRGBColor(FColor(
			static_cast<uint8>(FMath::Clamp(Mix.X, 0.f, 255.f)),
			static_cast<uint8>(FMath::Clamp(Mix.Y, 0.f, 255.f)),
			static_cast<uint8>(FMath::Clamp(Mix.Z, 0.f, 255.f))));
	}

	/** Slow at both ends. */
	double Ease(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	/** A small repeatable random stream, seeded by the cell. */
	struct FCellRandom
	{
		uint32 State;

		explicit FCellRandom(const FIntPoint& Cell)
			: State(GetTypeHash(Cell) * 2654435761u + 0x9e3779b9u)
		{
		}

		double Next()
		{
			State = State * 1664525u + 1013904223u;
			return ((State >> 8) & 0xffff) / 65535.0;
		}
	};

	void SetUpInstances(UInstancedStaticMeshComponent* Component)
	{
		Component->SetMobility(EComponentMobility::Movable);
		// The walker collides against the cell table, never against these meshes.
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
	}
}

AForestTrees::AForestTrees()
{
	PrimaryActorTick.bCanEverTick = true;

	Trunks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Trunks"));
	SetRootComponent(Trunks);
	Limbs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Limbs"));
	Limbs->SetupAttachment(Trunks);
	BeyondTrunks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BeyondTrunks"));
	BeyondTrunks->SetupAttachment(Trunks);
	BeyondLimbs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BeyondLimbs"));
	BeyondLimbs->SetupAttachment(Trunks);

	for (UInstancedStaticMeshComponent* Component : { Trunks.Get(), Limbs.Get(), BeyondTrunks.Get(), BeyondLimbs.Get() })
	{
		SetUpInstances(Component);
	}
	Trunks->SetNumCustomDataFloats(NumTreeFloats);
	Limbs->SetNumCustomDataFloats(NumTreeFloats);
	// Scenery in the fog does not need shadows.
	BeyondTrunks->SetCastShadow(false);
	BeyondLimbs->SetCastShadow(false);

	TrunkMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
	LimbMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cone.Cone")));
	TreeMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestTree.M_ForestTree")));
	BeyondMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestSolid.M_ForestSolid")));
}

void AForestTrees::BeginPlay()
{
	Super::BeginPlay();

	UStaticMesh* Trunk = TrunkMesh.LoadSynchronous();
	UStaticMesh* Limb = LimbMesh.LoadSynchronous();
	Trunks->SetStaticMesh(Trunk);
	BeyondTrunks->SetStaticMesh(Trunk);
	Limbs->SetStaticMesh(Limb);
	BeyondLimbs->SetStaticMesh(Limb);

	if (UMaterialInterface* Material = TreeMaterial.LoadSynchronous())
	{
		Trunks->SetMaterial(0, Material);
		Limbs->SetMaterial(0, Material);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Tree material %s is missing: trees will not show their lineage colour"), *TreeMaterial.ToString());
	}
	if (UMaterialInterface* Material = BeyondMaterial.LoadSynchronous())
	{
		BeyondMID = UMaterialInstanceDynamic::Create(Material, this);
		BeyondMID->SetVectorParameterValue(TEXT("Color"), BeyondColor);
		BeyondMID->SetScalarParameterValue(TEXT("Glow"), 0.f);
		BeyondTrunks->SetMaterial(0, BeyondMID);
		BeyondLimbs->SetMaterial(0, BeyondMID);
	}
	Trunks->SetNumCustomDataFloats(NumTreeFloats);
	Limbs->SetNumCustomDataFloats(NumTreeFloats);

	// Fill the pool with hidden trees.
	TArray<int32> Prefilled;
	Prefilled.Reserve(PoolSize);
	for (int32 I = 0; I < PoolSize; ++I)
	{
		Prefilled.Add(Acquire());
	}
	Free.Append(Prefilled);

	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.AddUObject(this, &AForestTrees::HandleSnapshot);
		Link->OnDiff.AddUObject(this, &AForestTrees::HandleDiff);
		Link->OnSpace.AddUObject(this, &AForestTrees::HandleSpace);
		Link->OnSpecies.AddUObject(this, &AForestTrees::HandleSpecies);
		Link->OnForget.AddUObject(this, &AForestTrees::HandleForget);
	}
}

void AForestTrees::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnDiff.RemoveAll(this);
		Link->OnSpace.RemoveAll(this);
		Link->OnSpecies.RemoveAll(this);
		Link->OnForget.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

int32 AForestTrees::Acquire()
{
	if (Free.Num() > 0)
	{
		return Free.Pop(EAllowShrinking::No);
	}
	const int32 Index = Trunks->AddInstance(Hidden);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		Limbs->AddInstance(Hidden);
	}
	if (Trees.Num() <= Index)
	{
		Trees.SetNum(Index + 1);
	}
	return Index;
}

void AForestTrees::Release(int32 Index)
{
	// "Removing" a tree only hides its instances, so instance indices never shift.
	Trees[Index] = FTree();
	Trunks->UpdateInstanceTransform(Index, Hidden, false, false, true);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		Limbs->UpdateInstanceTransform(Index * LimbsPerTree + J, Hidden, false, false, true);
	}
	Free.Add(Index);
}

double AForestTrees::SizeForAge(int32 Born) const
{
	const double Age = FMath::Max(0, Gen - Born);
	return FMath::Min(1.0, FMath::Loge(1.0 + Age) / FMath::Loge(1.0 + FMath::Max(1.f, FullGrownGens)));
}

void AForestTrees::Plant(const FForestCell& Cell, double BirthTime, bool bFullSize)
{
	const FIntPoint Key(Cell.X, Cell.Y);
	int32 Index;
	double ShownSize = bFullSize ? SizeForAge(Cell.Born) : 0.0;
	if (const int32* Existing = Live.Find(Key))
	{
		// A birth on a live cell overwrites it in place; it does not sprout again.
		Index = *Existing;
		BirthTime = Trees[Index].BirthTime;
		ShownSize = Trees[Index].ShownSize;
	}
	else
	{
		Index = Acquire();
		Live.Add(Key, Index);
	}

	FTree& Tree = Trees[Index];
	Tree.bUsed = true;
	Tree.Cell = Key;
	Tree.Born = Cell.Born;
	Tree.Species = Cell.Species;
	Tree.Lineage = LineageColor(Cell);
	Tree.BirthTime = BirthTime;
	Tree.DeathTime = 0.0;
	Tree.ShownSize = ShownSize;
	WriteData(Index);
}

void AForestTrees::Kill(const FIntPoint& Cell, double Now)
{
	int32 Index;
	if (Live.RemoveAndCopyValue(Cell, Index))
	{
		Trees[Index].DeathTime = Now;
		WriteData(Index);
	}
}

void AForestTrees::WriteData(int32 Index)
{
	const FTree& Tree = Trees[Index];
	FLinearColor Color = Tree.Lineage.Desaturate(1.f - ColorSaturation) * ColorBrightness;
	if (Tree.Species != 0 && Forgotten.Contains(Tree.Species))
	{
		// A forgotten species fades to grey before its trees die.
		Color = FMath::Lerp(Color, FLinearColor(0.04f, 0.04f, 0.04f), 0.75f);
	}
	const float* Hue = Tree.Species != 0 ? SpeciesHue.Find(Tree.Species) : nullptr;
	const float Data[NumTreeFloats] = {
		static_cast<float>(Tree.BirthTime), Color.R, Color.G, Color.B, Hue ? *Hue : -1.f, static_cast<float>(Tree.DeathTime) };
	const TArrayView<const float> View = MakeArrayView(Data, NumTreeFloats);
	Trunks->SetCustomData(Index, View, true);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		Limbs->SetCustomData(Index * LimbsPerTree + J, View, true);
	}
}

void AForestTrees::Shape(const FIntPoint& Cell, double Size, double Grow, double Alive, FTransform& OutTrunk, FTransform* OutLimbs) const
{
	FCellRandom Random(Cell);
	const double CellSize = Forest::CellSize;

	// --- the trunk: a thin shoot goes up first, and only then does it fill out
	const double Ragged = 1.0 + (Random.Next() - 0.5) * 2.0 * HeightVariation;
	const double FullHeight = CellSize * FMath::Lerp(HeightCells.X, HeightCells.Y, Size) * Ragged;
	const double Rise = Ease(Grow / 0.55);
	const double Fill = 0.1 + 0.9 * Ease((Grow - 0.2) / 0.8);
	// Dying, it sags and thins away to nothing.
	const double Height = FullHeight * Rise * FMath::Lerp(0.45, 1.0, Alive);
	const double Width = CellSize * TrunkWidthCells * Fill * Alive;

	// No trunk stands quite straight; a dying one keels over.
	const double LeanYaw = Random.Next() * UE_DOUBLE_TWO_PI;
	const double LeanAngle = FMath::DegreesToRadians(Random.Next() * 4.0 + (1.0 - Alive) * 22.0);
	const FVector Up(FMath::Cos(LeanYaw) * FMath::Sin(LeanAngle), FMath::Sin(LeanYaw) * FMath::Sin(LeanAngle), FMath::Cos(LeanAngle));
	const FQuat UpRotation = FRotationMatrix::MakeFromZ(Up).ToQuat();
	const FVector Base = Forest::ToWorld(Cell.X + 0.5, Cell.Y + 0.5);

	if (Height < 1.0 || Width < 0.5)
	{
		OutTrunk = Hidden;
		for (int32 J = 0; J < LimbsPerTree; ++J)
		{
			OutLimbs[J] = Hidden;
		}
		return;
	}

	// Both meshes are 100 cm long and 100 cm across with the pivot in the centre.
	OutTrunk = FTransform(UpRotation, Base + Up * (Height * 0.5), FVector(Width / 100.0, Width / 100.0, Height / 100.0));

	// --- slot 0: the trunk tapers to a point instead of ending in a flat cut
	const double TipLength = CellSize * FMath::Lerp(0.6, 1.3, Random.Next()) * Rise * Alive;
	OutLimbs[0] = TipLength > 1.0
		? FTransform(UpRotation, Base + Up * (Height + TipLength * 0.5), FVector(Width / 100.0, Width / 100.0, TipLength / 100.0))
		: Hidden;

	// --- side limbs: they open one after another once the trunk stands, and an older tree carries more of them
	for (int32 J = 1; J < LimbsPerTree; ++J)
	{
		// Draw the same numbers every time, whether or not this limb shows yet.
		const double HeightShare = FMath::Lerp(0.5, 0.97, Random.Next());
		const double Yaw = Random.Next() * UE_DOUBLE_TWO_PI;
		const double RestElevation = FMath::Lerp(14.0, 58.0, Random.Next());
		const double LengthCells = FMath::Lerp(LimbLengthCells.X, LimbLengthCells.Y, Random.Next());
		const double Thickness = FMath::Lerp(0.16, 0.32, Random.Next());

		const double NeedsSize = 0.55 * (J - 1) / FMath::Max(1, LimbsPerTree - 2);
		const double Grown = FMath::Clamp((Size - NeedsSize) / 0.2 + (J <= 2 ? 1.0 : 0.0), 0.0, 1.0);
		const double Open = Ease((Grow - (0.4 + 0.07 * J)) / 0.35) * Grown;
		const double AttachHeight = FMath::Max(HeightShare * Height, static_cast<double>(MinLimbHeight));
		const double Length = CellSize * LengthCells * Open * FMath::Lerp(0.55, 1.0, Size) * FMath::Lerp(0.3, 1.0, Alive);

		if (Length < 2.0 || AttachHeight > Height)
		{
			OutLimbs[J] = Hidden;
			continue;
		}

		// A limb starts folded up against the trunk and swings out; a dying one droops.
		const double Elevation = FMath::DegreesToRadians(FMath::Lerp(84.0, RestElevation, Open) - (1.0 - Alive) * 75.0);
		const FVector Direction(FMath::Cos(Yaw) * FMath::Cos(Elevation), FMath::Sin(Yaw) * FMath::Cos(Elevation), FMath::Sin(Elevation));
		const double Girth = Width * Thickness;
		OutLimbs[J] = FTransform(FRotationMatrix::MakeFromZ(Direction).ToQuat(),
			Base + Up * AttachHeight + Direction * (Length * 0.5), FVector(Girth / 100.0, Girth / 100.0, Length / 100.0));
	}
}

void AForestTrees::WriteTransforms(int32 Index, double Now)
{
	const FTree& Tree = Trees[Index];
	const double Grow = GrowSeconds > 0.f ? FMath::Clamp((Now - Tree.BirthTime) / GrowSeconds, 0.0, 1.0) : 1.0;
	double Alive = 1.0;
	if (Tree.DeathTime > 0.0)
	{
		Alive = WitherSeconds > 0.f ? 1.0 - Ease((Now - Tree.DeathTime) / WitherSeconds) : 0.0;
	}

	FTransform Trunk;
	FTransform TreeLimbs[LimbsPerTree];
	Shape(Tree.Cell, Tree.ShownSize, Grow, Alive, Trunk, TreeLimbs);

	Trunks->UpdateInstanceTransform(Index, Trunk, false, false, true);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		Limbs->UpdateInstanceTransform(Index * LimbsPerTree + J, TreeLimbs[J], false, false, true);
	}
}

void AForestTrees::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const double Now = GetWorld()->GetTimeSeconds();
	const double Blend = FMath::Clamp(static_cast<double>(DeltaSeconds) * AgeEaseSpeed, 0.0, 1.0);
	bool bChanged = false;

	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		FTree& Tree = Trees[Index];
		if (!Tree.bUsed)
		{
			continue;
		}
		if (Tree.DeathTime > 0.0)
		{
			if (Now - Tree.DeathTime >= WitherSeconds)
			{
				Release(Index);
				bChanged = true;
				continue;
			}
		}
		else
		{
			// Growing older is gradual, not a step every generation.
			const double Wanted = SizeForAge(Tree.Born);
			const bool bSettled = FMath::IsNearlyEqual(Tree.ShownSize, Wanted, 0.0005) && Now - Tree.BirthTime > GrowSeconds + 0.1;
			if (bSettled)
			{
				continue;
			}
			Tree.ShownSize += (Wanted - Tree.ShownSize) * Blend;
		}
		WriteTransforms(Index, Now);
		bChanged = true;
	}

	if (bChanged)
	{
		Trunks->MarkRenderStateDirty();
		Limbs->MarkRenderStateDirty();
	}

	// The scenery forest follows the walker and the edge of the space, a few times a second at most.
	if (BeyondRangeCells > 0 && Now - LastBeyondTime > 0.35)
	{
		FIntPoint Centre = BeyondCentre;
		if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			const FVector Location = Pawn->GetActorLocation();
			Centre = FIntPoint(FMath::FloorToInt32(Location.X / Forest::CellSize), FMath::FloorToInt32(Location.Y / Forest::CellSize));
		}
		const bool bWalkedFar = FMath::Abs(Centre.X - BeyondCentre.X) + FMath::Abs(Centre.Y - BeyondCentre.Y) >= 2;
		if (bBeyondDirty || bWalkedFar)
		{
			BeyondCentre = Centre;
			bBeyondDirty = false;
			LastBeyondTime = Now;
			RebuildBeyond();
		}
	}
}

void AForestTrees::RebuildBeyond()
{
	BeyondTrunks->ClearInstances();
	BeyondLimbs->ClearInstances();

	const UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr;
	if (!Link || !Link->GetSpace().bValid)
	{
		return;
	}
	const FForestSpace& Space = Link->GetSpace();

	TArray<FTransform> TrunkTransforms;
	TArray<FTransform> LimbTransforms;
	FTransform Trunk;
	FTransform TreeLimbs[LimbsPerTree];

	for (int32 Y = BeyondCentre.Y - BeyondRangeCells; Y <= BeyondCentre.Y + BeyondRangeCells; ++Y)
	{
		for (int32 X = BeyondCentre.X - BeyondRangeCells; X <= BeyondCentre.X + BeyondRangeCells; ++X)
		{
			// Only where nothing real can stand: a full cell beyond the edge. The fog is solid there.
			if (Space.Contains(X + 0.5, Y + 0.5, -1.0))
			{
				continue;
			}
			const FIntPoint Cell(X, Y);
			FCellRandom Random(FIntPoint(X * 7 + 3, Y * 13 - 5));
			if (Random.Next() > BeyondDensity)
			{
				continue;
			}
			Shape(Cell, FMath::Lerp(0.35, 1.0, Random.Next()), 1.0, 1.0, Trunk, TreeLimbs);
			TrunkTransforms.Add(Trunk);
			for (const FTransform& Limb : TreeLimbs)
			{
				if (!Limb.GetScale3D().IsNearlyZero())
				{
					LimbTransforms.Add(Limb);
				}
			}
		}
	}

	if (TrunkTransforms.Num() > 0)
	{
		BeyondTrunks->AddInstances(TrunkTransforms, false, false);
	}
	if (LimbTransforms.Num() > 0)
	{
		BeyondLimbs->AddInstances(LimbTransforms, false, false);
	}
}

void AForestTrees::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	const double Now = GetWorld()->GetTimeSeconds();

	// Clear everything, then load: no withering for a forest that is being replaced.
	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		if (Trees[Index].bUsed)
		{
			Release(Index);
		}
	}
	Live.Reset();
	Forgotten.Reset();
	SpeciesHue = Snapshot.SpeciesHue;
	Gen = Snapshot.Gen;

	for (const FForestCell& Cell : Snapshot.Cells)
	{
		// Already standing: no sprouting.
		Plant(Cell, Now - GrowSeconds - 1.0, true);
	}
	for (const TPair<FIntPoint, int32>& Pair : Live)
	{
		WriteTransforms(Pair.Value, Now);
	}
	Trunks->MarkRenderStateDirty();
	Limbs->MarkRenderStateDirty();
	bBeyondDirty = true;
}

void AForestTrees::HandleDiff(int32 InGen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births)
{
	const double Now = GetWorld()->GetTimeSeconds();
	Gen = InGen;
	// Deaths first, then births: the protocol's order.
	for (const FIntPoint& Cell : Deaths)
	{
		Kill(Cell, Now);
	}
	for (const FForestCell& Cell : Births)
	{
		Plant(Cell, Now, false);
	}
}

void AForestTrees::HandleSpace(const FForestSpace& Space)
{
	// The edge moved: the scenery beyond it has to follow.
	bBeyondDirty = true;
}

void AForestTrees::HandleSpecies(int32 Id, float Hue)
{
	SpeciesHue.Add(Id, Hue);
}

void AForestTrees::HandleForget(int32 Id)
{
	Forgotten.Add(Id);
	for (const TPair<FIntPoint, int32>& Pair : Live)
	{
		if (Trees[Pair.Value].Species == Id)
		{
			WriteData(Pair.Value);
		}
	}
}
