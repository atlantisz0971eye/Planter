// Beyond the door: a small room of brick, with Yasmine in it.
// When the server ends the walk at the door, the walker is taken out of the forest and stands in this room. Nothing
// is in it but the two of them. Hung upside down from its ceiling are the trees that were alive when the door was
// reached, each in its place, and a length of yarn laid along every step the walker took. Yasmine answers the whole
// walk once (the server's 'epilogue' message): her lines come up on the device, which the walker lifts to read.
//
// The room stands far above the forest, so nothing has to be unloaded: the forest is simply out of sight below.
// A new forest (R) empties the room and puts the walker back on the ground.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestEnding.generated.h"

class AForestYasmine;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;

UCLASS()
class PLANTER_API AForestEnding : public AActor
{
	GENERATED_BODY()

public:
	AForestEnding();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsOpen() const { return bOpen; }

	/** Inside measure of the room, cm: length (the way the walker faces on arriving), width, height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	FVector RoomSize = FVector(720.0, 560.0, 330.0);

	/** How far above the forest the room's floor is, cm. Out of sight and out of the fog's reach. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	float Altitude = 40000.f;

	/** Brick for walls, floor and ceiling alike. UVs are in metres; the texture is one metre square. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	TSoftObjectPtr<UMaterialInterface> BrickMaterial;

	/** Lit; "Color" and "Glow". For the yarn and the bulb. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	TSoftObjectPtr<UMaterialInterface> SolidMaterial;

	/** One bare bulb. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	FLinearColor BulbColor = FLinearColor(1.f, 0.72f, 0.42f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room", meta = (ClampMin = 0))
	float BulbIntensity = 1.6f;

	/** How far the bulb hangs below the ceiling, cm: low enough to light the trees from underneath. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room", meta = (ClampMin = 0))
	float BulbDrop = 150.f;

	// ---------- the ceiling ----------

	/** The hung forest keeps this far from the walls, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling", meta = (ClampMin = 0))
	float CeilingMargin = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling")
	FLinearColor YarnColor = FLinearColor(0.5f, 0.3f, 0.03f);

	/** Thickness of the yarn, cm across. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling", meta = (ClampMin = 0.1))
	float YarnThickness = 1.1f;

	/** How far the yarn hangs below the ceiling at its slackest, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling", meta = (ClampMin = 0))
	float YarnSag = 7.f;

	// The mist the forest ended in, hung with it: thin where one could still see, thicker toward the edge of the
	// space and past it, and thicker altogether the closer the space had drawn in. Thin enough everywhere that
	// the yarn above it shows through.

	/** Unlit, translucent; opacity = vertex alpha x "Opacity" x its own drifting noise; "Color". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling")
	TSoftObjectPtr<UMaterialInterface> MistMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling")
	FLinearColor MistColor = FLinearColor(0.06f, 0.064f, 0.068f);

	/** Sheets of it, one under another. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling", meta = (ClampMin = 0, ClampMax = 8))
	int32 MistLayers = 3;

	/** The first sheet hangs X cm under the ceiling, the last Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling")
	FVector2D MistDepth = FVector2D(13.0, 46.0);

	/** How much one sheet hides in the open middle (X) and at the edge of the space (Y), 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Ceiling")
	FVector2D MistThickness = FVector2D(0.06, 0.24);

	// ---------- the two of them ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	TSubclassOf<AForestYasmine> YasmineClass;

	/** Yasmine stands this far from the far wall, and the walker arrives this far from the near one, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room")
	FVector2D Standing = FVector2D(190.0, 130.0);

	/** Seconds between the walker's arrival and her first line (she gathers first). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Room", meta = (ClampMin = 0))
	float SpeakAfter = 6.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UProceduralMeshComponent> Room;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UProceduralMeshComponent> Yarn;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UProceduralMeshComponent> Mist;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UPointLightComponent> Bulb;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> BulbGlass;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleOver(const FForestOver& Over);
	void HandleEpilogue(const TArray<FString>& Lines);
	void HandleMind(const FForestMind& Mind);

	void BuildRoom();
	void Open();
	void Close();
	void LayYarn(const TArray<FVector2D>& Trail, const FVector2D& Centre, double CmPerCell);
	void LayMist(const FForestSpace* Space, double CmPerCell);
	void Speak();

	UPROPERTY(Transient)
	TObjectPtr<AForestYasmine> Yasmine;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> YarnMID;

	bool bWanted = false;
	bool bOpen = false;
	bool bSpoken = false;
	/** The walker is kept where they arrived until she has been read. */
	bool bHolding = false;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MistMID;
	double OpenedAt = 0.0;
	int32 Concepts = 0;
	TArray<FString> Words;
};
