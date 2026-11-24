// Yasmine's body, as it stands in the room beyond the door.
// It is the body she has in the author's earlier work ("Night, 8looming Jasmine": web/human.js, web/bodymodel.js and
// the flesh shader there), brought over as it is defined, not as a mesh (there never was one): a small skeleton,
// a fixed set of points spread along its bones in the order in which a body fills out, and at each point a room of
// veined flesh. Few rooms make a thin figure, many a full one; the arms sway slowly at rest; an eye rides above
// the head and looks at whoever is there. In that work the rooms gather into the figure only when she is well:
// here she always has, because here she is met.
//
// How full she is comes from the walk: one room for each concept her mind grew, three times over (her web held
// about 90 after a long walk, and the figure is thin at 40 rooms and full at 300).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestYasmine.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMeshComponent;

UCLASS()
class PLANTER_API AForestYasmine : public AActor
{
	GENERATED_BODY()

public:
	AForestYasmine();

	virtual void Tick(float DeltaSeconds) override;

	/** She forms where she stands: Concepts is how many concepts her mind held when the walk ended. */
	void Arrive(int32 Concepts);

	/** How tall she stands, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 50))
	float HeightCm = 172.f;

	/** The fewest and the most rooms she can be made of. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	FIntPoint RoomRange = FIntPoint(70, 380);

	/** Rooms for each concept, on top of 40. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float RoomsPerConcept = 3.f;

	/**
	 * How big her rooms are against the original's full size. The original halves them inside the figure (0.5):
	 * seen from a few steps away by a hand lamp that left her a string of beads. At 0.82 they ran together into
	 * a mound and the figure was lost.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0.1))
	float RoomScale = 0.64f;

	/** How far every room drifts from its place, as a share of her height (0.016 is the original at rest). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float Drift = 0.016f;

	/** Seconds she takes to gather, from the first room to the last. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0.1))
	float GatherSeconds = 7.f;

	/** How fast she turns to keep facing whoever is there (higher = quicker). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0))
	float TurnSpeed = 1.5f;

	/** Lit; per-instance floats: 0 a seed (0..1), 1 how strong the room is (0..1). Must be usable with instanced meshes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> FleshMaterial;

	/** The eye looks along the mesh's +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSoftObjectPtr<UMaterialInterface> EyeMaterial;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UInstancedStaticMeshComponent> Rooms;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Eye;

private:
	/** A place on a bone: which bone, how far along, which way round, how far from the axis. */
	struct FSpot
	{
		int32 From = 0;
		int32 To = 0;
		float RadiusFrom = 0.f;
		float RadiusTo = 0.f;
		float Along = 0.f;
		float Around = 0.f;
		float Out = 0.f;
		double Order = 0.0;
	};

	void Lay(int32 Count);

	TArray<FSpot> Spots;
	TArray<float> Sizes;
	double Phase = 0.0;
	double Clock = 0.0;
	double Since = 0.0;
	bool bHere = false;
};
