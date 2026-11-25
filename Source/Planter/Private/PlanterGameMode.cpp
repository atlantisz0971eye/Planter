#include "PlanterGameMode.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDoor.h"
#include "ForestEndScreen.h"
#include "ForestEnding.h"
#include "ForestGround.h"
#include "ForestLink.h"
#include "ForestSound.h"
#include "ForestTrees.h"
#include "ForestWalker.h"
#include "ForestWall.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

static TAutoConsoleVariable<FString> CVarForestUrl(
	TEXT("forest.Url"),
	TEXT(""),
	TEXT("WebSocket URL of the mind server. Empty uses the game mode's ServerUrl. Read when play begins.\n")
	TEXT("Example (watch a replay): forest.Url ws://127.0.0.1:8792/ws?role=viewer"));

namespace
{
	template <typename T>
	void SpawnUnlessPresent(UWorld* World, TSubclassOf<T> Class)
	{
		if (TActorIterator<T>(World))
		{
			return;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World->SpawnActor<T>(Class ? *Class : T::StaticClass(), FTransform::Identity, Params);
	}
}

APlanterGameMode::APlanterGameMode()
{
	DefaultPawnClass = AForestWalker::StaticClass();
	TreesClass = AForestTrees::StaticClass();
	WallClass = AForestWall::StaticClass();
	DoorClass = AForestDoor::StaticClass();
	EndScreenClass = UForestEndScreen::StaticClass();
}

void APlanterGameMode::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	SpawnUnlessPresent<AForestGround>(World, AForestGround::StaticClass());
	SpawnUnlessPresent<AForestTrees>(World, TreesClass);
	SpawnUnlessPresent<AForestWall>(World, WallClass);
	SpawnUnlessPresent<AForestDoor>(World, DoorClass);
	SpawnUnlessPresent<AForestEnding>(World, AForestEnding::StaticClass());
	SpawnUnlessPresent<AForestSound>(World, AForestSound::StaticClass());

	EndScreen = CreateWidget<UForestEndScreen>(World, EndScreenClass ? *EndScreenClass : UForestEndScreen::StaticClass());
	if (EndScreen)
	{
		EndScreen->AddToViewport(10);
	}

	FString Url = ServerUrl;
	bool bGiven = false;
	if (const FString FromConsole = CVarForestUrl.GetValueOnGameThread(); !FromConsole.IsEmpty())
	{
		Url = FromConsole;
		bGiven = true;
	}
	bGiven |= FParse::Value(FCommandLine::Get(), TEXT("ForestUrl="), Url);

	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		// Outside the editor, and told of no server to use: the one that came with the game, if one did.
		if (!bGiven && !GIsEditor)
		{
			if (const FString Own = Link->StartOwnServer(); !Own.IsEmpty())
			{
				Url = Own;
			}
		}
		// The language chosen in the menu last time, if there was a last time.
		Link->UseSavedLanguage(Language);
		Link->Connect(Url);
	}
}

void APlanterGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->Disconnect();
	}
	Super::EndPlay(EndPlayReason);
}
