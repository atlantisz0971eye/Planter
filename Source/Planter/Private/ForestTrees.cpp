#include "ForestTrees.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "ForestLink.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr int32 NumTreeFloats = 6;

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

	/** A stable pseudo-random 0..1 per cell, so trees do not all face the same way. */
	float CellNoise(const FIntPoint& Cell)
	{
		return (GetTypeHash(Cell) & 0xffff) / 65535.f;
	}
}

AForestTrees::AForestTrees()
{
	PrimaryActorTick.bCanEverTick = true;

	Instances = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Instances"));
	SetRootComponent(Instances);
	Instances->SetMobility(EComponentMobility::Movable);
	// The walker collides against the cell table, never against these meshes.
	Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Instances->SetGenerateOverlapEvents(false);
	Instances->SetCanEverAffectNavigation(false);
	Instances->SetNumCustomDataFloats(NumTreeFloats);

	TreeMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
	TreeMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestTree.M_ForestTree")));
}

void AForestTrees::BeginPlay()
{
	Super::BeginPlay();

	if (UStaticMesh* Mesh = TreeMesh.LoadSynchronous())
	{
		Instances->SetStaticMesh(Mesh);
	}
	if (UMaterialInterface* Material = TreeMaterial.LoadSynchronous())
	{
		Instances->SetMaterial(0, Material);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Tree material %s is missing: trees will not show their lineage colour"), *TreeMaterial.ToString());
	}
	Instances->SetNumCustomDataFloats(NumTreeFloats);

	// Fill the pool with hidden instances.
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
	const int32 Index = Instances->AddInstance(FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector));
	if (Trees.Num() <= Index)
	{
		Trees.SetNum(Index + 1);
	}
	return Index;
}

void AForestTrees::Release(int32 Index)
{
	// "Removing" a tree only hides its instance, so instance indices never shift.
	Trees[Index] = FTree();
	Instances->UpdateInstanceTransform(Index, FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector), false, true, true);
	Animating.Remove(Index);
	Free.Add(Index);
}

void AForestTrees::Plant(const FForestCell& Cell, double BirthTime)
{
	const FIntPoint Key(Cell.X, Cell.Y);
	int32 Index;
	if (const int32* Existing = Live.Find(Key))
	{
		// A birth on a live cell overwrites it in place; it does not grow again.
		Index = *Existing;
		BirthTime = Trees[Index].BirthTime;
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
	WriteData(Index);
	Animating.Add(Index);
}

void AForestTrees::Kill(const FIntPoint& Cell, double Now)
{
	int32 Index;
	if (Live.RemoveAndCopyValue(Cell, Index))
	{
		Trees[Index].DeathTime = Now;
		WriteData(Index);
		Animating.Add(Index);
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
	Instances->SetCustomData(Index, MakeArrayView(Data, NumTreeFloats), true);
}

void AForestTrees::WriteTransform(int32 Index, double Now)
{
	const FTree& Tree = Trees[Index];
	const double Age = FMath::Max(0, Gen - Tree.Born);
	const double Size = FMath::Min(1.0, FMath::Loge(1.0 + Age) / FMath::Loge(1.0 + FMath::Max(1.f, FullGrownGens)));
	const double Grow = GrowSeconds > 0.f ? FMath::Clamp((Now - Tree.BirthTime) / GrowSeconds, 0.0, 1.0) : 1.0;
	const double Alive = Tree.DeathTime > 0.0 && WitherSeconds > 0.f ? 1.0 - FMath::Clamp((Now - Tree.DeathTime) / WitherSeconds, 0.0, 1.0)
		: (Tree.DeathTime > 0.0 ? 0.0 : 1.0);

	const double Width = Forest::CellSize * FMath::Lerp(WidthCells.X, WidthCells.Y, Size) * FMath::Lerp(0.6, 1.0, Alive);
	const double Ragged = 1.0 + (CellNoise(Tree.Cell) - 0.5) * 2.0 * HeightVariation;
	const double Height = Forest::CellSize * FMath::Lerp(HeightCells.X, HeightCells.Y, Size) * Ragged * Grow * Alive;

	// The engine cube is 100 cm with its pivot in the centre. Trees stay square to the grid so neighbours close up.
	const FVector Location = Forest::ToWorld(Tree.Cell.X + 0.5, Tree.Cell.Y + 0.5, Height * 0.5);
	const FRotator Rotation = FRotator::ZeroRotator;
	const FVector Scale(Width / 100.0, Width / 100.0, Height / 100.0);
	Instances->UpdateInstanceTransform(Index, FTransform(Rotation, Location, Scale), false, true, true);
}

void AForestTrees::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const double Now = GetWorld()->GetTimeSeconds();

	if (bAllDirty)
	{
		// A new generation: every tree is one generation older.
		bAllDirty = false;
		for (const TPair<FIntPoint, int32>& Pair : Live)
		{
			WriteTransform(Pair.Value, Now);
		}
	}

	for (auto It = Animating.CreateIterator(); It; ++It)
	{
		const int32 Index = *It;
		const FTree& Tree = Trees[Index];
		if (Tree.DeathTime > 0.0)
		{
			if (Now - Tree.DeathTime >= WitherSeconds)
			{
				It.RemoveCurrent();
				Trees[Index] = FTree();
				Instances->UpdateInstanceTransform(Index, FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector), false, true, true);
				Free.Add(Index);
				continue;
			}
		}
		else if (Now - Tree.BirthTime >= GrowSeconds)
		{
			WriteTransform(Index, Now);
			It.RemoveCurrent();
			continue;
		}
		WriteTransform(Index, Now);
	}
}

void AForestTrees::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	const double Now = GetWorld()->GetTimeSeconds();

	// Clear everything, then load: no wither animation for a forest that is being replaced.
	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		if (Trees[Index].bUsed)
		{
			Release(Index);
		}
	}
	Live.Reset();
	Animating.Reset();
	Forgotten.Reset();
	SpeciesHue = Snapshot.SpeciesHue;
	Gen = Snapshot.Gen;

	for (const FForestCell& Cell : Snapshot.Cells)
	{
		// Already standing: skip the growing animation.
		Plant(Cell, Now - GrowSeconds - 1.0);
	}
	bAllDirty = true;
}

void AForestTrees::HandleDiff(int32 InGen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births)
{
	const double Now = GetWorld()->GetTimeSeconds();
	// Deaths first, then births: the protocol's order.
	for (const FIntPoint& Cell : Deaths)
	{
		Kill(Cell, Now);
	}
	for (const FForestCell& Cell : Births)
	{
		Plant(Cell, Now);
	}
	if (InGen != Gen)
	{
		Gen = InGen;
		bAllDirty = true;
	}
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
