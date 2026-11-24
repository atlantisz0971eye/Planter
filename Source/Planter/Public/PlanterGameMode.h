// Sets the walk up: the walker pawn, the forest's actors, the end screen, and the connection to the mind server.
// It holds no game rules. Those live in forest/server.js.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "PlanterGameMode.generated.h"

class AForestDoor;
class AForestTrees;
class AForestWall;
class UForestEndScreen;

UCLASS()
class PLANTER_API APlanterGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APlanterGameMode();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Where the mind server listens. Use port 8792 with ?role=viewer to watch a replay.
	 * Override without recompiling: console variable forest.Url, or -ForestUrl=... on the command line.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Config, Category = "Forest")
	FString ServerUrl = TEXT("ws://127.0.0.1:8791/ws?role=player");

	/**
	 * The language of the game: "en" or "zh". The kin's sentences come from the server in this language (it is
	 * asked for when we join as the walker). The client's own text (the end screen, the device) is English.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Config, Category = "Forest")
	FString Language = TEXT("en");

	/** Spawned at begin play unless the level already contains one. Point these at Blueprint subclasses to restyle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSubclassOf<AForestTrees> TreesClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSubclassOf<AForestWall> WallClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSubclassOf<AForestDoor> DoorClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	TSubclassOf<UForestEndScreen> EndScreenClass;

private:
	UPROPERTY(Transient)
	TObjectPtr<UForestEndScreen> EndScreen;
};
