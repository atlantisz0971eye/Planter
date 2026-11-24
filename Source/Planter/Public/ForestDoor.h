// The door, and the one who keeps it.
// A small figure in a yellow robe and a pale mask stands on the ground and holds a rope; on the other end of the
// rope a door floats, torn out of some wall, and through it is another sky (Carcosa's: twin suns, black stars).
// It belongs to the law, not the forest, so the fog of this place does not cover that sky: far off it is a small
// upright patch of sick yellow light among the trunks, and that is how the door is found.
//
// The server decides everything: where it is (x, y is the ground under the opening), how far it has appeared (m),
// and when it jumps. This actor only shows it:
//   m low            the pair is seen in glimpses, a fraction of a second at a time
//   m rising         the glimpses lengthen until it simply stands there
//   position drifts  the keeper walks, the door trails on its rope
//   jumpFrom         no fade: it is gone, the opening shuts like an eye where it was, and it is already
//                    standing somewhere else with the door still swinging

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestDoor.generated.h"

class UCableComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UStaticMesh;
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

	/** Current appearance from the server, 0..1. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetManifest() const { return static_cast<float>(Manifest); }

	/** Whether the pair is on screen this frame (false between glimpses). */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsSeen() const { return bSeen; }

	// ---------- meshes (centimetres, pivot on the ground, facing +X) ----------

	/** Material slots CT_Robe, CT_Mask, CT_Skin, CT_Void. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Meshes")
	TSoftObjectPtr<UStaticMesh> KeeperMesh;

	/** Material slots CT_Wood, CT_Sky, CT_Iron. X is the way through, Y the width; the sill is 14 cm above the pivot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Meshes")
	TSoftObjectPtr<UStaticMesh> DoorMesh;

	/** Lit; parameters "Color" (vector) and "Glow" (scalar). For the rope. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Meshes")
	TSoftObjectPtr<UMaterialInterface> SolidMaterial;

	// ---------- how they stand ----------

	/** How high the door hangs in the air. The player walks into it, so not so high that it cannot be stepped into. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	float FloatHeight = 38.f;

	/** It rises and sinks this much, slowly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	float BobHeight = 5.f;

	/** Where the keeper stands, from the point under the door (X toward the viewer, Y along the door's width). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector KeeperOffset = FVector(-4.0, 134.0, 0.0);

	/** The keeper's size against the mesh (which is 125 cm tall). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	float KeeperScale = 1.f;

	/** The hand that holds the rope, in the keeper mesh's own space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector GripOffset = FVector(42.5, 27.0, 101.5);

	/** The iron ring the rope is tied to, in the door mesh's own space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector RingOffset = FVector(15.0, 55.5, 106.0);

	/** Rope length, as a multiple of the straight distance from hand to ring at rest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose", meta = (ClampMin = 1))
	float RopeSlack = 1.18f;

	// ---------- colours ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor RobeColor = FLinearColor(0.23f, 0.14f, 0.012f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor MaskColor = FLinearColor(0.72f, 0.69f, 0.6f);

	/** The mask is faintly its own light, so it is the last thing to go into the dark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float MaskGlow = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor SkinColor = FLinearColor(0.035f, 0.045f, 0.03f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor RopeColor = FLinearColor(0.09f, 0.07f, 0.045f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float WoodBrightness = 0.28f;

	/**
	 * How bright the other sky is. This is the signal: it is not fogged, so it is what shows through the mist
	 * from far away. (Fog colour is about 0.04; the picture's own values run 0..1.) At 1.4 it burned out to a
	 * blank yellow sheet; at 0.5 the towers, the lake and the black stars can be read.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float SkyBrightness = 0.5f;

	/** The sky's light falling on the keeper, the ground and the nearest trunks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor LightColor = FLinearColor(1.f, 0.74f, 0.26f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float LightIntensity = 2.5f;

	// ---------- appearing ----------

	/** Below this m the pair is only glimpsed; from here up it stands there. (The server lets it be entered at 0.5.) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Appearing", meta = (ClampMin = 0.01, ClampMax = 1))
	float SteadyAt = 0.35f;

	/** One glimpse at most in every stretch of this many seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Appearing", meta = (ClampMin = 0.2))
	float GlimpseEvery = 1.4f;

	/** The shortest and the longest glimpse, in seconds (at m near 0 and just under SteadyAt). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Appearing")
	FVector2D GlimpseSeconds = FVector2D(0.07, 1.1);

	/** Seconds the opening takes to shut where the door jumped away from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Appearing", meta = (ClampMin = 0.05))
	float GhostSeconds = 0.4f;

	/** How long the keeper's shape stays behind after a jump: a few frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Appearing", meta = (ClampMin = 0))
	float AfterimageSeconds = 0.09f;

	// ---------- moving ----------

	/** How fast the keeper walks when the server drifts the door (the server's lure is 0.9 cells a second). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Moving", meta = (ClampMin = 0.1))
	float WalkCellsPerSecond = 1.15f;

	/** How fast the pair turns to keep facing whoever is looking, degrees a second per degree off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Moving", meta = (ClampMin = 0))
	float TurnSpeed = 5.f;

	/** The door swings on its rope like a slow pendulum: how stiff, and how soon it settles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Moving", meta = (ClampMin = 0))
	float SwingStiffness = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Moving", meta = (ClampMin = 0))
	float SwingDamping = 0.7f;

	/** Degrees a second it is thrown into when it arrives from a jump. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Moving", meta = (ClampMin = 0))
	float ArrivalSwing = 55.f;

	/** Degrees it trails back per cm/s while the keeper walks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Moving")
	float TrailPerSpeed = 0.045f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Root;

	/** The door's pivot in the air: it bobs and swings here. */
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Hang;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Door;

	/** Where the keeper stands; it steps and sways here. */
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Stand;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Keeper;

	/** The hand: the rope starts here. */
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Grip;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UCableComponent> Rope;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UPointLightComponent> SkyLight;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleDoor(const FForestDoor& InDoor);
	void Dress();
	void Arrive();
	bool Glimpsed(double Now) const;
	void TurnToViewer(float DeltaSeconds, bool bAtOnce);
	void Pose(float DeltaSeconds, double Now, const FVector& Velocity);
	void Shine(double Strength, double Now);
	void TickGhost(double Now);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SkyMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MaskMID;

	FVector Target = FVector::ZeroVector;
	double Manifest = 0.0;
	bool bSeen = false;

	/** The door's swing, degrees: X is sideways (roll), Y is toward and away (pitch). */
	FVector2D Swing = FVector2D::ZeroVector;
	FVector2D SwingSpeed = FVector2D::ZeroVector;
	/** How far along its step the keeper is, in radians. */
	double Stride = 0.0;
	/** 0 standing .. 1 walking, eased. */
	double Walking = 0.0;

	/** A ghost is what is left at jumpFrom for a moment: the opening shutting. */
	bool bGhost = false;
	double GhostStart = 0.0;
};
