// The edge of the space. In first person it is not a wall you can see: it is fog. The mist thickens as you near
// the edge and is solid where the server stops you, and it thickens everywhere as the space closes in.
// This actor drives the level's Exponential Height Fog from the server's shape. (The ground is AForestGround.)
// (The old visible wall is still here behind bShowWall, for debugging against the 2D view.)

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestWall.generated.h"

class UExponentialHeightFogComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;

UCLASS()
class PLANTER_API AForestWall : public AActor
{
	GENERATED_BODY()

public:
	AForestWall();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Inside the server's edge by at least Margin cells. Uses the exact server shape. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool Contains(double X, double Y, double Margin = 0.0) const { return Space.Contains(X, Y, Margin); }

	/** Cells between the walker and the edge, straight outward. Negative once the edge has passed them. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetEdgeDistance() const { return static_cast<float>(EdgeDistance); }

	/** The room beyond the door has no mist in it. While this is set the fog thins to almost nothing. */
	void SetStill(bool bInStill) { bStill = bInStill; }

	/** The fog density being applied right now. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetFogDensity() const { return static_cast<float>(ShownDensity); }

	/**
	 * How far the space alone lets one see, in cells: the fog's one rule, before the door clears the air round
	 * itself. (What the walker's device shows as FOG: it measures the wood closing in, not how near the door is.)
	 */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetRuleSightCells() const { return static_cast<float>(RuleSightCells); }

	// ---------- fog ----------

	/**
	 * The one rule of the fog: you can see this share of the way to the edge, and no further.
	 * So the edge itself, and whatever stands beyond it, is never in view; the mist closes in evenly with every
	 * step toward it and is solid where the server stops you; and a smaller space is simply a foggier one.
	 * (Height fog is the same in every direction. A version tried on 2026-11-24 kept the fog thin until 7 cells
	 * from the edge: the trees beyond the edge showed first, then the fog slammed shut within two steps.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0.05, ClampMax = 1))
	float FogSightShare = 0.8f;

	/** However wide the space, you never see further than this many cells. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0.5))
	float FogMaxSightCells = 12.f;

	/** At the edge itself sight shrinks to this: less than an arm's length. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0.02))
	float FogMinSightCells = 0.12f;

	/** Share of sight lost at full pressure from the space (server pressure 0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0, ClampMax = 1))
	float FogPressure = 0.2f;

	/** Share of sight lost as the space comes to the point of collapse. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0, ClampMax = 1))
	float FogCollapse = 0.5f;

	/** Within X cells of the door the fog has drawn right back; beyond Y it has not moved at all. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FVector2D DoorClearCells = FVector2D(3.5, 6.5);

	/** How far one sees where the fog has drawn back from the door. (It never thickens the fog.) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0))
	float DoorClearSightCells = 6.5f;

	/**
	 * Volumetric fog: the lamp's beam and the shadows of trunks show in the mist. OFF by default.
	 * Tried on 2026-11-24 and rejected in play: the beam smears and wobbles behind the camera (the fog volume
	 * is blended over many frames, and the lamp moves with the camera every frame), and the lamp's light thrown
	 * back by the fog hides the scene. Needs r.VolumetricFog.* tuning and a steadier lamp before trying again.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	bool bVolumetricFog = false;

	/** How far from the camera the fog is volumetric (beyond it, plain height fog of the same colour). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 1))
	float VolumetricDistanceCells = 20.f;

	/** Scales the volumetric fog's own glow so that thick fog settles on FogColorCalm. Found by eye. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0))
	float FogGlow = 0.15f;

	/** How fast the fog follows (higher = snappier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	float FogEaseSpeed = 2.5f;

	/**
	 * A grey mist, lighter than the trees: they must read as dark shapes against it. With near-black fog
	 * (tried first) dark trunks vanish into it a few steps away and the forest looks empty.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FLinearColor FogColorCalm = FLinearColor(0.036f, 0.044f, 0.048f);

	/** The mist takes this tint as the space nears collapse. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FLinearColor FogColorCollapse = FLinearColor(0.03f, 0.007f, 0.005f);

	// ---------- the old visible wall (debug) ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	bool bShowWall = false;

	/** Unlit, translucent, two-sided; parameters "Color" (vector) and "Opacity" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	TSoftObjectPtr<UMaterialInterface> WallMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	float WallHeightCells = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	float EaseSpeed = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug", meta = (ClampMin = 0, ClampMax = 1))
	float WallOpacity = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug", meta = (ClampMin = 0))
	float WallBrightness = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	FLinearColor CalmColor = FLinearColor::FromSRGBColor(FColor(120, 220, 230));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	FLinearColor CollapseColor = FLinearColor::FromSRGBColor(FColor(224, 96, 80));

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UProceduralMeshComponent> Mesh;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleSpace(const FForestSpace& InSpace);
	void Rebuild();
	void UpdateFog(float DeltaSeconds);
	double ShownRadius(double Theta) const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WallMID;

	UPROPERTY(Transient)
	TObjectPtr<UExponentialHeightFogComponent> Fog;

	FForestSpace Space;
	/** The radii currently drawn, easing toward Space.R. */
	TArray<double> Shown;
	bool bSectionsCreated = false;
	bool bMoving = false;

	TWeakObjectPtr<class AForestDoor> Door;

	double EdgeDistance = 0.0;
	double RuleSightCells = 12.0;
	double ShownDensity = 0.0;
	bool bFogStarted = false;
	bool bStill = false;
};
