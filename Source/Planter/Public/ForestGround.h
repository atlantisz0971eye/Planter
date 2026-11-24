// The ground. The server's world is a flat grid; this is only how its floor is drawn.
// It rolls (Forest::GroundHeight, which the trees, the walker and the door ask too), water stands wherever it
// dips below Forest::WaterLevel, and stones lie scattered on it. None of it blocks anyone: walking is decided by
// the server's rules, so nothing here is taller than can be stepped over.
//
// The fog never lets anyone see further than a dozen cells, so only a patch of ground exists at a time. It is
// rebuilt around the walker whenever they have gone a few cells from its middle; its edges are far in the fog.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestGround.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** One stone lying on the ground. Where and how big is decided by the cell it lies in, so it is always the same stone. */
struct FForestStone
{
	/** Its middle, in cells. */
	double X = 0.0;
	double Y = 0.0;
	/** 0..1: which of the stone meshes it is. */
	double Pick = 0.0;
	double AcrossCm = 0.0;
	double Yaw = 0.0;
	FVector Uneven = FVector::OneVector;
	double Sunk = 0.0;
	FVector Tilt = FVector::ZeroVector;
};

UCLASS()
class PLANTER_API AForestGround : public AActor
{
	GENERATED_BODY()

public:
	AForestGround();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	using FStones = TArray<FForestStone, TInlineAllocator<3>>;

	/** The stones lying in one cell (none, or up to three), added to Out. The walker asks, to trip on them. */
	void StonesIn(const FIntPoint& Cell, FStones& Out) const;

	// ---------- the earth ----------

	/**
	 * Forest litter, tiled on UVs that are in cells. Parameters: "Tint" (vector); "WaterLevel" and "WetBand"
	 * (scalars, cm): the ground is dark and slick from the water up to WetBand above it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Earth")
	TSoftObjectPtr<UMaterialInterface> GroundMaterial;

	/** Multiplies the ground texture: darker and a touch colder than the photographs it came from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Earth")
	FLinearColor GroundTint = FLinearColor(0.42f, 0.42f, 0.4f);

	/** The patch reaches this many cells each way from its middle. Sight never passes 12, and the walker can be RecentreCells off the middle; the rest is slack. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Earth", meta = (ClampMin = 8, ClampMax = 80))
	int32 PatchHalfCells = 22;

	/**
	 * Points along one cell's side. The bumps themselves need only two, but a pool's shore is where the ground
	 * cuts the water, and at two (75 cm between points) the shore showed as straight-edged notches up close.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Earth", meta = (ClampMin = 1, ClampMax = 6))
	int32 PatchResolution = 3;

	/** The patch is laid again once the walker is this many cells from its middle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Earth", meta = (ClampMin = 1))
	int32 RecentreCells = 6;

	// ---------- water ----------

	/** Still, dark, and a mirror. Parameters: "Color" (vector), "Roughness" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Water")
	TSoftObjectPtr<UMaterialInterface> WaterMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Water")
	FLinearColor WaterColor = FLinearColor(0.006f, 0.008f, 0.007f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Water", meta = (ClampMin = 0, ClampMax = 1))
	float WaterRoughness = 0.05f;

	/** How far above the water (cm of height) the ground and the stones are wet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Water", meta = (ClampMin = 0.1))
	float WetBand = 12.f;

	// ---------- stones ----------

	/**
	 * Stone meshes, at any scale and with the pivot anywhere (they are placed by their bounds). Left empty,
	 * StoneVariants rough lumps are built at run time instead.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones")
	TArray<TSoftObjectPtr<UStaticMesh>> StoneMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones", meta = (ClampMin = 1, ClampMax = 12))
	int32 StoneVariants = 6;

	/** Parameters: "Brightness", "WaterLevel", "WetBand" (scalars). Must be usable with instanced meshes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones")
	TSoftObjectPtr<UMaterialInterface> StoneMaterial;

	/** At 0.55 the stones were pale blobs, far lighter than the litter they lie in; they should sit in the ground's tone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones", meta = (ClampMin = 0))
	float StoneBrightness = 0.2f;

	/** Stones are laid this many cells each way from the patch's middle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones", meta = (ClampMin = 0))
	int32 StoneRangeCells = 19;

	/** The chance that a cell has any stones (it then has one to three). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones", meta = (ClampMin = 0, ClampMax = 1))
	float StoneChance = 0.3f;

	/**
	 * The smallest and the largest stone, in cm across. Nothing here stops the walker, so the largest must still
	 * read as something stepped over: with half of it in the earth, 60 cm across stands about a hand high.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones")
	FVector2D StoneSizeCm = FVector2D(8.0, 60.0);

	/** Above 1, most stones are near the smallest size and the large ones are rare. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones", meta = (ClampMin = 0.2))
	float StoneSizeBias = 2.6f;

	/** How much of a stone's height is in the earth: the least and the most. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Stones")
	FVector2D StoneSink = FVector2D(0.3, 0.6);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UProceduralMeshComponent> Earth;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Water;

private:
	void Lay(const FIntPoint& Around);
	void Scatter();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GroundMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WaterMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> StoneMID;

	/** One instanced component per stone mesh. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Stones;

	/** The lumps built at run time, kept alive here. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> BuiltStones;

	TArray<FVector> StoneOrigins;
	TArray<FVector> StoneExtents;

	FIntPoint Middle = FIntPoint::ZeroValue;
	int32 LaidSide = 0;
};
