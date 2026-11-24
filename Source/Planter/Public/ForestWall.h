// The wall of the space and the ground inside it, as one procedural mesh that eases toward each new shape.
// Beyond the wall there is nothing, so the ground stops at the wall too.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestWall.generated.h"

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

	/** Inside the server's wall by at least Margin cells. Uses the exact server shape, not the eased visual one. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool Contains(double X, double Y, double Margin = 0.0) const { return Space.Contains(X, Y, Margin); }

	/** Unlit, translucent, two-sided; parameters "Color" (vector) and "Opacity" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> WallMaterial;

	/** Lit, two-sided; parameters "Color" (vector) and "Glow" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> GroundMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float WallHeightCells = 9.f;

	/** How fast the visual wall follows the server's shape (higher = snappier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float EaseSpeed = 4.f;

	/** The door can stand outside the wall and must stay visible through it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0, ClampMax = 1))
	float WallOpacity = 0.6f;

	/** The wall is unlit: this scales how strongly it glows next to the lit forest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float WallBrightness = 0.04f;

	/** Wall colour with room to spare, and close to collapse (same ramp as the 2D client). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FLinearColor CalmColor = FLinearColor::FromSRGBColor(FColor(120, 220, 230));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FLinearColor CollapseColor = FLinearColor::FromSRGBColor(FColor(224, 96, 80));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FLinearColor GroundColor = FLinearColor(0.035f, 0.045f, 0.035f);

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UProceduralMeshComponent> Mesh;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleSpace(const FForestSpace& InSpace);
	void Rebuild();
	double ShownRadius(double Theta) const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WallMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GroundMID;

	FForestSpace Space;
	/** The radii currently drawn, easing toward Space.R. */
	TArray<double> Shown;
	bool bSectionsCreated = false;
	bool bMoving = false;
};
