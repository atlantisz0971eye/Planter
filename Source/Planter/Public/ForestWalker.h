// The person walking. First-person camera, movement and collision ported line by line from the 2D client
// (forest/web/client.js: blocked() and move()), and the 15 Hz pose the server lives on.
// No physics: the position is corrected with the server's own rules, so both sides always agree.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "ForestTypes.h"
#include "ForestWalker.generated.h"

class AForestTrees;
class UCameraComponent;
class UForestLink;
class USpotLightComponent;

UCLASS()
class PLANTER_API AForestWalker : public APawn
{
	GENERATED_BODY()

public:
	AForestWalker();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Eye height in centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float EyeHeight = 160.f;

	/**
	 * Turn speed for the mouse. The engine already scales raw mouse counts by 0.07 (AxisConfig in DefaultInput.ini),
	 * so 0.7 here is about 0.05 degrees per count: a full turn in ~11 cm at 1600 DPI.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float MouseSensitivity = 0.7f;

	/** Degrees per second when turning with the arrow keys. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float KeyTurnSpeed = 110.f;

	/** Seconds between poses. The server expects 10-20 Hz, also while standing still. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float PoseInterval = 0.066f;

	/**
	 * Testing aid: walks as if keys were held (X forward, Y right, each -1..1). Leave at zero for normal play.
	 * Lets an automated session (e.g. the Unreal MCP) drive the walker by setting a property on the live pawn.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	FVector2D AutoWalk = FVector2D::ZeroVector;

	/** Testing aid: turns at this many degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	float AutoTurn = 0.f;

	/** Position in server cells. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	FVector2D GetCellPosition() const { return FVector2D(X, Y); }

	/** Pushing against trees with no way through. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsBlockedByTrees() const { return bStuck && !bAtWall; }

	/** Pushing against the wall of the space. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsAtWall() const { return bAtWall; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Forest")
	TObjectPtr<UCameraComponent> Camera;

	/** The only light that really reaches anything: a weak torch on the body camera. Tune it here or in a Blueprint subclass. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Forest")
	TObjectPtr<USpotLightComponent> Torch;

private:
	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandlePlayer(const FForestPlayerPose& Pose);

	void Look(APlayerController* Player, float DeltaSeconds);
	void Walk(APlayerController* Player, UForestLink& Link, double DeltaSeconds);
	void Follow(double DeltaSeconds);
	bool IsBlocked(const UForestLink& Link, double AtX, double AtY) const;
	AForestTrees* FindTrees();
	void SyncActor();

	TWeakObjectPtr<AForestTrees> Trees;

	/** Position in cells, heading in radians: exactly what goes into the pose. */
	double X = 0.5;
	double Y = 0.5;
	double Heading = 0.0;
	bool bStuck = false;
	bool bAtWall = false;
	bool bHasWorld = false;
	double SincePose = 0.0;

	/** As a viewer (or in a replay) we follow the walker the server reports. */
	bool bHasTarget = false;
	FForestPlayerPose FollowTarget;
};
