// Draws every live cell as one instance of a single mesh. Holds the local cell table the walker collides against.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestTrees.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

UCLASS()
class PLANTER_API AForestTrees : public AActor
{
	GENERATED_BODY()

public:
	AForestTrees();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Any live cell counts as a tree, including one born this generation. */
	bool IsTree(const FIntPoint& Cell) const { return Live.Contains(Cell); }

	UFUNCTION(BlueprintPure, Category = "Forest")
	int32 GetTreeCount() const { return Live.Num(); }

	/** Grey-box tree. Swap for a low-poly tree later; the pivot is expected at the mesh centre (like the engine cube). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UStaticMesh> TreeMesh;

	/** Reads per-instance custom data: 0 birth time, 1-3 lineage colour, 4 species hue, 5 wither time (0 = alive). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> TreeMaterial;

	/** Instances created up front. The pool grows if a forest ever needs more. */
	UPROPERTY(EditAnywhere, Category = "Forest", meta = (ClampMin = 1))
	int32 PoolSize = 512;

	/** Seconds a newborn tree takes to rise out of the ground. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float GrowSeconds = 0.3f;

	/** Seconds a dead tree takes to sink. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float WitherSeconds = 0.5f;

	/** Generations until a tree is fully grown. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float FullGrownGens = 150.f;

	/**
	 * Width in cells: newborn and fully grown. A live cell blocks the whole cell from the moment it is born,
	 * so the tree fills its cell: what stops you is what you see, and a thicket closes the view.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FVector2D WidthCells = FVector2D(0.86, 1.0);

	/** Height in cells: newborn and fully grown. Even a newborn stands above eye level. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FVector2D HeightCells = FVector2D(1.7, 5.5);

	/** Each tree's height varies by up to this fraction, so the treeline is ragged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1))
	float HeightVariation = 0.3f;

	/** How much of the lineage hue survives (0 = grey). The forest is dark; only the hue tells the lineages apart. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1))
	float ColorSaturation = 0.5f;

	/** Overall darkness of the bark colour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float ColorBrightness = 0.3f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Instances;

private:
	struct FTree
	{
		/** False while the instance sits hidden in the pool. */
		bool bUsed = false;
		FIntPoint Cell = FIntPoint::ZeroValue;
		int32 Born = 0;
		int32 Species = 0;
		FLinearColor Lineage = FLinearColor::White;
		double BirthTime = 0.0;
		/** 0 while alive. */
		double DeathTime = 0.0;
	};

	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleDiff(int32 InGen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births);
	void HandleSpecies(int32 Id, float Hue);
	void HandleForget(int32 Id);

	void Plant(const FForestCell& Cell, double BirthTime);
	void Kill(const FIntPoint& Cell, double Now);
	void Release(int32 Index);
	int32 Acquire();
	void WriteData(int32 Index);
	void WriteTransform(int32 Index, double Now);

	TArray<FTree> Trees;
	TMap<FIntPoint, int32> Live;
	TArray<int32> Free;
	/** Instances still growing or withering: their transforms change every frame. */
	TSet<int32> Animating;
	TMap<int32, float> SpeciesHue;
	TSet<int32> Forgotten;
	int32 Gen = 0;
	bool bAllDirty = false;
};
