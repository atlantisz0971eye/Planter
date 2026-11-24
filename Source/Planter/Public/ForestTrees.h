// Draws every live cell as a tree: a trunk, limbs in a rough spiral, and boughs of needles, all instanced.
// Holds the local cell table the walker collides against. Beyond the edge of the space it also draws a forest
// that is only scenery, so the woods never seem to end; the fog (AForestWall) hides where one becomes the other.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestTrees.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/** One kind of undergrowth. Every tree may carry one of each. */
USTRUCT(BlueprintType)
struct FForestBrush
{
	GENERATED_BODY()

	/** Any scale, pivot anywhere: it is placed by its bounds. Its material reads per-instance float 0 (0 alive .. 1 gone) and "Brightness". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UStaticMesh> Mesh;

	/** How wide it is made, in cells. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float SizeCells = 1.f;

	/** Extra height on top of that. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float Stretch = 1.f;

	/** Degrees it is tipped up from lying flat, leaning in toward the trunk (for piles of branches). 0 = it stands as modelled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 90))
	float Lean = 0.f;

	/** How far from the trunk it stands, in cells. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float Reach = 0.4f;

	/** Share of the trees that have it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1))
	float Chance = 1.f;
};

UCLASS()
class PLANTER_API AForestTrees : public AActor
{
	GENERATED_BODY()

public:
	/** Limb slots per tree. Slot 0 is the leader at the top of the trunk; the rest are side limbs. Each can carry one bough. */
	static constexpr int32 LimbsPerTree = 12;

	AForestTrees();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Any live cell counts as a tree, including one born this generation. */
	bool IsTree(const FIntPoint& Cell) const { return Live.Contains(Cell); }

	UFUNCTION(BlueprintPure, Category = "Forest")
	int32 GetTreeCount() const { return Live.Num(); }

	/** How thick the trunk in this cell is through its body, as drawn right now (radius, cm). 0 where no tree stands. */
	double GetTrunkRadius(const FIntPoint& Cell) const;

	/**
	 * Leave empty to use the trunk generated in code (a crooked column, flared at the root).
	 * A replacement must be upright, 100 cm tall and 100 cm across at the root, pivot in the centre,
	 * with U running once around and V down its length (the bark and the decay both rely on it).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UStaticMesh> TrunkMesh;

	/** Leave empty to use the generated branch. A replacement: 100 cm long along +Z, thick end at the bottom, pivot in the centre, same UVs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UStaticMesh> LimbMesh;

	/** The bark. Reads per-instance custom data (see NumTreeFloats in the .cpp); scalar parameters "Brightness", "TileCm". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> TreeMaterial;

	/** The needles: a photographed fir bough on crossed cards, masked. Per-instance float 0 is how far gone it is; scalar parameter "Brightness". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> NeedleMaterial;

	/** For the scenery forest beyond the edge. Parameters "Color" (vector) and "Glow" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> BeyondMaterial;

	/** Trees created up front. The pool grows if a forest ever needs more. */
	UPROPERTY(EditAnywhere, Category = "Forest", meta = (ClampMin = 1))
	int32 PoolSize = 384;

	/**
	 * Seconds a newborn takes to come up: a thin shoot rises, then it thickens, then the limbs swing out from
	 * the bottom up and the needles come in last.
	 * (The server blocks the cell from the first moment; this is only how it looks.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float GrowSeconds = 8.f;

	/**
	 * Seconds a dead tree takes to go. Nothing shrinks or keels over (that looked fake): the needles brown,
	 * hang and drop; the limbs are eaten back from their tips; last the trunk is eaten down from the top,
	 * its edge charred. The eating is done in the bark material.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float WitherSeconds = 10.f;

	/** Generations until a tree is fully grown. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float FullGrownGens = 150.f;

	/** How fast a tree eases toward the size its age calls for (higher = snappier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float AgeEaseSpeed = 0.35f;

	/** Trunk thickness at the root, in cells. A real trunk does not fill its cell; the undergrowth around it does. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float TrunkWidthCells = 0.58f;

	/**
	 * The undergrowth: what makes a cell look as impassable as the server says it is.
	 * Change before play begins (one instanced component is made per entry at begin play).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TArray<FForestBrush> Brush;

	/** How dark the undergrowth is. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float BrushBrightness = 0.5f;

	/** Trunk height in cells: newborn and fully grown. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FVector2D HeightCells = FVector2D(3.2, 7.0);

	/** Each tree's height varies by up to this fraction, so the treeline is ragged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1))
	float HeightVariation = 0.25f;

	/** Limb length in cells: at the top of the crown and at its base. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FVector2D LimbLengthCells = FVector2D(0.6, 2.1);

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

	/** How dark the needles are. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float NeedleBrightness = 0.45f;

	/** Size of the boughs of needles (1 = as designed, 0 = bare trees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float NeedleAmount = 1.f;

	/** Scenery trees are drawn this many cells around the walker, outside the edge of the space only. 0 turns them off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Beyond", meta = (ClampMin = 0))
	int32 BeyondRangeCells = 18;

	/** Share of the cells beyond the edge that hold a scenery tree. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Beyond", meta = (ClampMin = 0, ClampMax = 1))
	float BeyondDensity = 0.36f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Beyond")
	FLinearColor BeyondColor = FLinearColor(0.02f, 0.022f, 0.02f);

	/**
	 * Hangs a small copy of every tree that is alive right now upside down from a ceiling (the room beyond the
	 * door). Ceiling is the point they hang from; Scale is the size of the copies against the real trees; Centre is
	 * the place in the forest (cm) that hangs from that point. Returns how many trees were hung.
	 */
	int32 Hang(const FVector& Ceiling, double Scale, const FVector& Centre);

	/** Takes them down again. */
	void Unhang();

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Trunks;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Limbs;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Needles;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> BeyondTrunks;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> BeyondLimbs;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> BeyondNeedles;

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

	/** Where every piece of one tree goes, and how far gone each is (0 alive .. 1 gone). */
	struct FShape
	{
		FTransform Trunk;
		float TrunkWither = 0.f;
		FTransform Limbs[LimbsPerTree];
		float LimbWither[LimbsPerTree];
		FTransform Boughs[LimbsPerTree];
		float BoughWither[LimbsPerTree];
		/** One per entry of Brush. */
		TArray<FTransform, TInlineAllocator<12>> Brush;
		float BrushWither = 0.f;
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
	 * The whole look of one tree. Size 0..1 is its age, Grow 0..1 its first seconds, Decay 0..1 its last ones.
	 * Everything random comes from the cell, so a tree keeps its shape for as long as it stands.
	 */
	void Shape(const FIntPoint& Cell, double Size, double Grow, double Decay, FShape& Out) const;

	void RebuildBeyond();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeyondMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BarkMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> NeedleMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeyondNeedleMID;

	/** The copies hung in the room beyond the door: trunks, limbs, needles. Made the first time they are needed. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Hung;

	/** One per entry of Brush, with that mesh's bounds alongside. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> BrushInstances;

	TArray<FVector> BrushOrigins;
	TArray<FVector> BrushExtents;

	/** Tree i owns trunk instance i, and limb and needle instances i * LimbsPerTree onward. Instances are hidden, never removed. */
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
