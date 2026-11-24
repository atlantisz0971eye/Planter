// Grey-box door: a pale frame with a dark star (a sphere) in its opening.
// It belongs to the law, not the forest, so it can stand outside the wall and still be seen.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestDoor.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;

UCLASS()
class PLANTER_API AForestDoor : public AActor
{
	GENERATED_BODY()

public:
	AForestDoor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Lit; parameters "Color" (vector) and "Glow" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> DoorMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FLinearColor FrameColor = FLinearColor::FromSRGBColor(FColor(232, 226, 208));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FLinearColor StarColor = FLinearColor(0.002f, 0.002f, 0.003f);

	/** How fast the door glides to a new position while the imp is luring (it never glides on a jump). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float GlideSpeed = 6.f;

	/** Seconds the door takes to implode where it jumped away from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float GhostSeconds = 0.9f;

	/** Current appearance, 0..1. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetManifest() const { return static_cast<float>(Manifest); }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> LeftPost;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> RightPost;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Lintel;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Star;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleDoor(const FForestDoor& Door);
	void Apply(double InManifest, double Now);
	void FacePlayer();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FrameMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> StarMID;

	FVector Target = FVector::ZeroVector;
	double Manifest = 0.0;

	/** A ghost is the copy left behind at jumpFrom: it implodes and destroys itself. */
	bool bGhost = false;
	double GhostStart = 0.0;
	double GhostManifest = 0.0;
};
