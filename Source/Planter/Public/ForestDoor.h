// The door, and the one who keeps it.
// A small figure in a yellow robe and a pale mask stands on the ground and holds a rope; on the other end of the
// rope a door floats, torn out of some wall, and through it is another sky (Carcosa's: twin suns, black stars).
// The opening is a hole, not a picture: what shows in it depends only on which way one is looking, so the frame
// can swing and the world beyond it stays where it is, and coming nearer shows more of it round the edges.
// The fog covers it like everything else. It is found by feel: the walker's picture bends toward it.
// (In thick fog three things let it be seen at all, none of them from far or for long: see "in thick fog" below.)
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

	/**
	 * How hard the door pulls at the picture, 0..1, from how far it has appeared (not from how near it is: the
	 * walker's camera adds that). It pulls whether or not it is being glimpsed: it is felt before it is seen.
	 */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetPull() const;

	/** The middle of the opening, in the world: what the picture bends toward. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	FVector GetHeart() const;

	/** The copy left behind for a moment where the door jumped from. */
	bool IsGhost() const { return bGhost; }

	/** The pull is at its full strength from this m up (the server lets the door be entered at 0.5). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Appearing", meta = (ClampMin = 0.01, ClampMax = 1))
	float PullFullAt = 0.5f;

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
	 * How bright the other sky is. It is in the fog like everything else: an earlier version was left unfogged
	 * as a signal, and it became a beacon the walker simply ran to (the user's verdict, 2026-11-24). The door is
	 * now found by the bending of the picture (AForestWalker's warp), not by seeing it.
	 * (Fog colour is about 0.04; at 1.4 the sky burned out to a blank yellow sheet.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float SkyBrightness = 0.6f;

	/**
	 * The other sky gives no light at all to anyone further than Y cells away, and all of it from X cells in.
	 * The fog alone was not enough: a lit opening still showed as a pale slab from 18 cells, and anything that can
	 * be seen from that far is simply walked to. The pull is felt from further out than the light is seen
	 * (AForestWalker::WarpFarCells), so the door is felt first and seen only once one is nearly on it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FVector2D GlowCells = FVector2D(4.0, 9.0);

	/** The sky's light falling on the keeper, the ground and the nearest trunks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor LightColor = FLinearColor(1.f, 0.74f, 0.26f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float LightIntensity = 2.5f;

	// ---------- in thick fog ----------
	// When the space has closed in, the fog lets one see three or four cells, and the door stands further off than
	// that: it was walked into without ever being seen (a filmed walk, 2026-11-25). It must still not be a beacon.
	// So it shows in three ways, each only for a moment or only from near:
	//   it arrives (first showing, or a jump): the fog where it now stands lights up once, without a sound
	//   5 to 9 cells: the mask alone comes through the fog, a pale face with nothing under it
	//   nearer: the fog draws back from it (AForestWall), and the mist behind the door glows, so door and keeper
	//           stand dark against it

	/** A plane, 100 cm, facing +Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	TSoftObjectPtr<UStaticMesh> GlowMesh;

	/** Additive, unlit, not covered by the fog: a soft disc. Parameters "Color" (vector) and "Strength" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	TSoftObjectPtr<UMaterialInterface> GlowMaterial;

	/** Translucent, unlit, not covered by the fog. Parameters "Color" (vector) and "Opacity" (scalar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	TSoftObjectPtr<UMaterialInterface> ThroughFogMaterial;

	/**
	 * The glow in the mist behind the door, at its middle. (The fog's own colour is about 0.04. At 0.09 and a
	 * radius of 270 it was a round lamp hung behind the door; it should be mist with light in it.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0))
	float HaloBrightness = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FLinearColor HaloColor = FLinearColor(1.f, 0.72f, 0.3f);

	/** Its radius, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 10))
	float HaloRadius = 340.f;

	/** All of the glow from X cells in, none of it beyond Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FVector2D HaloCells = FVector2D(6.0, 9.5);

	/** How bright the mask is where it comes through the fog (times MaskColor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0))
	float FaceBrightness = 0.07f;

	/**
	 * The face is all there from X cells in, and not at all beyond Y. It is seen from a little further than the
	 * glow (HaloCells), so that for a few steps there is only a face. At nine cells it is five pixels across.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FVector2D FaceFarCells = FVector2D(9.0, 11.5);

	/** Nearer than Y it gives way to the keeper itself, standing in the cleared air; it is gone inside X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FVector2D FaceNearCells = FVector2D(3.0, 5.0);

	/** The flash where it arrives, at its brightest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 0))
	float FlashBrightness = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FLinearColor FlashColor = FLinearColor(1.f, 0.86f, 0.58f);

	/** Its radius, cm: a patch of fog, not a point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog", meta = (ClampMin = 10))
	float FlashRadius = 800.f;

	/** The flash is whole to anyone within X cells and cannot be seen from beyond Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Fog")
	FVector2D FlashCells = FVector2D(12.0, 34.0);

	/** For trying the flash: set, and it flashes once where it stands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	bool bFlashNow = false;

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

	/** The keeper's mesh again, with only the mask drawn, and that not covered by the fog. */
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Face;

	/** The glow in the mist behind the door. */
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Halo;

	/** The flash of an arrival. */
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Flare;

private:
	/** Door, keeper, rope and light, on or off together (a glimpse). The flash is not part of this. */
	void SetShown(bool bShown);
	/** What comes through the fog: the face and the glow, by how far off the viewer is. */
	void Veil(double Cells, double Present, double Now);
	/** The flash, by how long ago it arrived. */
	void Flash(double Cells, double Now);
	/** How much of something this far off the fog hides, 0..1. */
	double Covered(double Cells);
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

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FaceMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HaloMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlareMID;

	TWeakObjectPtr<class AForestWall> Edge;
	/** When it last arrived somewhere (world seconds); long ago if never. */
	double FlashStart = -1000.0;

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
