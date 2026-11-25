// The only connection to the mind server. Parses each JSON message and re-broadcasts it as a typed delegate.
// Nothing here simulates anything: the server is the single source of truth.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ForestTypes.h"
#include "ForestLink.generated.h"

class IWebSocket;
class FJsonObject;

UCLASS()
class PLANTER_API UForestLink : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** Connect (or reconnect) to e.g. ws://127.0.0.1:8791/ws?role=player. Retries every 3 s after a drop. */
	UFUNCTION(BlueprintCallable, Category = "Forest")
	void Connect(const FString& InUrl);

	UFUNCTION(BlueprintCallable, Category = "Forest")
	void Disconnect();

	/** x, y in cells, h in radians. Send at ~15 Hz, also while standing still. */
	void SendPose(double X, double Y, double H, bool bBlocked, bool bWall);

	/**
	 * The language of the whole game: "en" or "zh" (anything else is "en"). It is what the kin speaks in (sent to
	 * the server each time we join as the walker, and at once if we already are), what every screen writes in
	 * (Forest::Chinese()), and it is remembered for the next time the game is started.
	 */
	UFUNCTION(BlueprintCallable, Category = "Forest")
	void SetLanguage(const FString& InLanguage, bool bSave = true);

	/** The language chosen the last time the game was played, or Default if none was ever chosen. Call before Connect. */
	void UseSavedLanguage(const FString& Default);

	UFUNCTION(BlueprintPure, Category = "Forest")
	const FString& GetLanguage() const { return Language; }

	/** Ask the server for a new forest. */
	UFUNCTION(BlueprintCallable, Category = "Forest")
	void SendReset();

	/**
	 * Ask the server to wait (nothing grows, the space does not move, poses are ignored), or to go on.
	 * Only the walker is listened to. Letting go of a walk that had not begun starts it afresh, clocks at zero.
	 */
	void SendHold(bool bOn);

	/** The walker has been told how the game is played, once since the game was started. */
	bool IsBriefed() const { return bBriefed; }
	void SetBriefed() { bBriefed = true; }

	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsConnected() const { return bConnected; }

	/** We are the one walking (the server grants a single player; later connections become viewers). */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsPlayer() const { return Role == TEXT("player"); }

	/** False while watching a recording. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsLive() const { return Mode == TEXT("live"); }

	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsOver() const { return bOver; }

	/** The replay finished. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	bool HasEnded() const { return bEnded; }

	UFUNCTION(BlueprintPure, Category = "Forest")
	int32 GetGen() const { return Gen; }

	UFUNCTION(BlueprintPure, Category = "Forest")
	const FString& GetUrl() const { return Url; }

	/** config.block: trees stand in the way. */
	bool TreesBlock() const { return bBlock; }

	/** Latest wall shape exactly as the server sent it. Collision uses this, never the smoothed visual wall. */
	const FForestSpace& GetSpace() const { return Space; }

	TMulticastDelegate<void(const FForestSnapshot&)> OnSnapshot;
	TMulticastDelegate<void(int32 /*Gen*/, const TArray<FIntPoint>& /*Deaths*/, const TArray<FForestCell>& /*Births*/)> OnDiff;
	TMulticastDelegate<void(const FForestSpace&)> OnSpace;
	TMulticastDelegate<void(const FForestDoor&)> OnDoor;
	TMulticastDelegate<void(const FForestMind&)> OnMind;
	TMulticastDelegate<void(const FForestOver&)> OnOver;
	/** What Yasmine says beyond the door: a few short lines, once, some seconds after OnOver. */
	TMulticastDelegate<void(const TArray<FString>&)> OnEpilogue;
	TMulticastDelegate<void(const FForestPlayerPose&)> OnPlayer;
	TMulticastDelegate<void(int32 /*Id*/, float /*Hue*/)> OnSpecies;
	TMulticastDelegate<void(int32 /*Id*/)> OnForget;
	/** Raw plant / forage / rescue messages, for later milestones (sentences, whispers). */
	TMulticastDelegate<void(const FString& /*Type*/, const TSharedRef<FJsonObject>&)> OnEvent;
	/** Connection, role, mode or ended changed. */
	TMulticastDelegate<void()> OnStateChanged;

private:
	void Open();
	void ScheduleReconnect();
	void Dispatch(const FString& Text);
	void Send(const FString& Text);

	TSharedPtr<IWebSocket> Socket;
	/** Bumped on every Open(), so callbacks from an abandoned socket are ignored. */
	int32 Serial = 0;
	FTimerHandle ReconnectTimer;

	FString Url;
	FString Language;
	FString Role;
	FString Mode;
	bool bWanted = false;
	bool bConnected = false;
	bool bOver = false;
	bool bEnded = false;
	bool bBlock = true;
	bool bBriefed = false;
	int32 Gen = 0;
	FForestSpace Space;
};
