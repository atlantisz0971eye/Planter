// Draws every live cell as a tree: one trunk and a handful of limbs, all instanced. Holds the local cell table
// the walker collides against. Beyond the edge of the space it also draws a forest that is only scenery, so the
// woods never seem to end; the fog (AForestWall) hides where one becomes the other.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestTrees.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

UCLASS()
class PLANTER_API AForestTrees : public AActor
{
	GENERATED_BODY()

public:
	/** Limb slots per tree. Slot 0 is the tapering top of the trunk; the rest are side limbs. */
	static constexpr int32 LimbsPerTree = 7;

	AForestTrees();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Any live cell counts as a tree, including one born this generation. */
	bool IsTree(const FIntPoint& Cell) const { return Live.Contains(Cell); }

	UFUNCTION(BlueprintPure, Category = "Forest")
	int32 GetTreeCount() const { return Live.Num(); }

	/**
	 * Leave empty to use the trunk generated in code (a crooked, faceted column: plain cylinders looked like pencils).
	 * A replacement must be upright, 100 cm tall and 100 cm across at the root, pivot in the centre.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UStaticMesh> TrunkMesh;

	/** Leave empty to use the generated branch. A replacement: 100 cm long along +Z, thick end at the bottom, pivot in the centre. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UStaticMesh> LimbMesh;

	/** The bark. Reads per-instance custom data (see NumTreeFloats in the .cpp); scalar parameters "Brightness", "TileCm". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> TreeMaterial;

	/** For the scenery forest beyond the edge. Parameters "Color" (vector) and "Glow" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> BeyondMaterial;

	/** Trees created up front. The pool grows if a forest ever needs more. */
	UPROPERTY(EditAnywhere, Category = "Forest", meta = (ClampMin = 1))
	int32 PoolSize = 384;

	/**
	 * Seconds a newborn takes to come up: a thin shoot rises, then it thickens, then the limbs open one by one.
	 * (The server blocks the cell from the first moment; this is only how it looks.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float GrowSeconds = 8.f;

	/** Seconds a dead tree takes to droop, thin out and fall in on itself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float WitherSeconds = 5.f;

	/** Generations until a tree is fully grown. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float FullGrownGens = 150.f;

	/** How fast a tree eases toward the size its age calls for (higher = snappier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float AgeEaseSpeed = 0.35f;

	/** Trunk thickness in cells. Near 1, neighbouring trunks close into a wall with only slits between them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float TrunkWidthCells = 1.08f;

	/** Trunk height in cells: newborn and fully grown. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FVector2D HeightCells = FVector2D(2.6, 6.0);

	/** Each tree's height varies by up to this fraction, so the treeline is ragged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1))
	float HeightVariation = 0.3f;

	/** Limb length in cells: shortest and longest. Long limbs reach over the paths and close the sky. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FVector2D LimbLengthCells = FVector2D(0.7, 1.9);

	/** Limbs never start lower than this (cm), so nothing pokes through the walker's head. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float MinLimbHeight = 235.f;

	/**
	 * Lineage is told by the bark itself, not by a tint: wild trees are dark and mossy, the human's are a warm
	 * reddish pine, the AI's are pale and a little too smooth. Mixed trees are in between. This only darkens it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float BarkBrightness = 0.6f;

	/** Size of one repeat of the bark texture, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 10))
	float BarkTileCm = 150.f;

	/** Scenery trees are drawn this many cells around the walker, outside the edge of the space only. 0 turns them off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Beyond", meta = (ClampMin = 0))
	int32 BeyondRangeCells = 18;

	/** Share of the cells beyond the edge that hold a scenery tree. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Beyond", meta = (ClampMin = 0, ClampMax = 1))
	float BeyondDensity = 0.36f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Beyond")
	FLinearColor BeyondColor = FLinearColor(0.02f, 0.022f, 0.02f);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Trunks;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Limbs;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> BeyondTrunks;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> BeyondLimbs;

private:
	struct FTree
	{
		/** False while the tree's instances sit hidden in the pool. */
		bool bUsed = false;
		FIntPoint Cell = FIntPoint::ZeroValue;
		int32 Born = 0;
		int32 Species = 0;
		/** Lineage shares from the server; they sum to 1. */
		float Human = 0.f;
		float Ai = 0.f;
		float Wild = 1.f;
		double BirthTime = 0.0;
		/** 0 while alive. */
		double DeathTime = 0.0;
		/** 0..1 size currently drawn; eases toward the size the tree's age calls for. */
		double ShownSize = 0.0;
	};

	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleDiff(int32 InGen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births);
	void HandleSpace(const FForestSpace& Space);
	void HandleSpecies(int32 Id, float Hue);
	void HandleForget(int32 Id);

	void Plant(const FForestCell& Cell, double BirthTime, bool bFullSize);
	void Kill(const FIntPoint& Cell, double Now);
	void Release(int32 Index);
	int32 Acquire();
	void WriteData(int32 Index);
	void WriteTransforms(int32 Index, double Now);
	double SizeForAge(int32 Born) const;

	/**
	 * The whole look of one tree. Size 0..1 is its age, Grow 0..1 its first seconds, Alive 1..0 its last ones.
	 * Everything random comes from the cell, so a tree keeps its shape for as long as it stands.
	 */
	void Shape(const FIntPoint& Cell, double Size, double Grow, double Alive, FTransform& OutTrunk, FTransform* OutLimbs) const;

	void RebuildBeyond();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeyondMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BarkMID;

	/** Tree i owns trunk instance i and limb instances i * LimbsPerTree onward. Instances are hidden, never removed. */
	TArray<FTree> Trees;
	TMap<FIntPoint, int32> Live;
	TArray<int32> Free;
	TMap<int32, float> SpeciesHue;
	TSet<int32> Forgotten;
	int32 Gen = 0;

	bool bBeyondDirty = false;
	double LastBeyondTime = -1000.0;
	FIntPoint BeyondCentre = FIntPoint(MAX_int32, MAX_int32);
};
