// The device on the walker's wrist: an old instrument with a round tube for a screen. It is the kin's voice and
// the walker's only instrument. Held up with the right mouse button (and in the way of the view while it is).
//
//   the trace      the shape and size of the space, as a slow sweep rebuilds it: where the fog ends, roughly.
//                  The walker is the mark in the middle, facing up.
//   the words      what the kin says as it plants (the server's sentences), typed out as they come.
//   the two waves  one is the dial, one is whatever the door gives off. Turn the dial until they lie on each
//                  other; then the row of marks under them shows how straight the walker is facing the door.
//                  It gives a direction, never a distance, and the door's note changes each time it jumps.
//
// Nothing here decides anything: it only shows what the server sends (space, door, plant, mind).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ForestTypes.h"
#include "ForestDevice.generated.h"

class AForestDoor;
class FJsonObject;
class UCanvas;
class UCanvasRenderTarget2D;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class PLANTER_API AForestDevice : public AActor
{
	GENERATED_BODY()

public:
	AForestDevice();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Called by the walker every frame, after its camera has moved: hold it up or not, and how far the dial was turned. */
	void Drive(bool bRaise, double Notches, float DeltaSeconds);

	/** Puts a sentence in the queue of what the kin says (the room beyond the door uses this for her last words). */
	void Say(const FString& Text, bool bUrgentLine = false);

	/**
	 * Something to be read, a page at a time. The device is brought up close and held there, whatever the hand
	 * wants, until the last page has been turned: what the walker is told before a walk, and Yasmine's words
	 * beyond the door. A line break in a page is kept; an empty line leaves a gap.
	 */
	void Read(const FString& Title, const TArray<FString>& InPages);

	bool IsReading() const { return Pages.Num() > 0; }

	/** The reader's click: finishes the page if it is still being typed, else turns to the next. After the last, the device is let go. */
	void TurnPage();

	void StopReading() { Pages.Reset(); PageIndex = 0; }

	/** Beyond the door there is no forest to trace and no door to hear. */
	void SetQuiet(bool bInQuiet) { bQuiet = bInQuiet; }

	/** Replaces the small line at the top of the tube until the kin's state next changes. */
	void SetMood(const FString& Words) { Mood = Words; }

	/** 0 down at the side .. 1 held up. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetRaise() const { return static_cast<float>(Raise); }

	/** Where the dial stands, 0..1. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetDial() const { return static_cast<float>(Dial); }

	/** How well the dial matches the door's note, 0..1. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetTuned() const { return static_cast<float>(Tuned); }

	/** What the row of marks shows, 0..1: tuned, facing the door, and the door there to be found. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetSignal() const { return static_cast<float>(Signal); }

	// ---------- how it is held (camera space: X ahead, Y right, Z up; cm) ----------

	/** Where the top of the case is when held up. Close: the lens is very wide, and the words must be readable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector RaisedLocation = FVector(17.5, -2.5, -5.6);

	/** Held up, the forearm lies this way (elbow to hand)... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector RaisedAlong = FVector(0.1, 1.0, 0.02);

	/** ...and the screen faces this way. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector RaisedFacing = FVector(-1.0, 0.0, 0.38);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector LoweredLocation = FVector(16.0, -24.0, -52.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector LoweredAlong = FVector(0.7, 0.45, -0.55);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector LoweredFacing = FVector(-0.5, -0.3, 0.8);

	/** Where it is held to be read: nearer than the hand would hold it, and square to the eye. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector ReadLocation = FVector(13.5, -0.5, -2.2);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector ReadAlong = FVector(0.04, 1.0, 0.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose")
	FVector ReadFacing = FVector(-1.0, 0.0, 0.1);

	/** How fast the arm comes up and goes down (higher = snappier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pose", meta = (ClampMin = 0.5))
	float RaiseSpeed = 7.f;

	// ---------- how it looks ----------

	/** Material slots CT_Case, CT_Trim, CT_Screen, CT_Sleeve, CT_Glove, CT_Lamp. Forearm along +X, screen facing +Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	TSoftObjectPtr<UStaticMesh> DeviceMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor CaseColor = FLinearColor(0.06f, 0.07f, 0.04f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor TrimColor = FLinearColor(0.012f, 0.012f, 0.012f);

	/** The walker wears a black suit. (Only the sleeve of it is ever seen.) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor SleeveColor = FLinearColor(0.006f, 0.006f, 0.007f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor GloveColor = FLinearColor(0.018f, 0.015f, 0.012f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look")
	FLinearColor LampColor = FLinearColor(0.4f, 0.17f, 0.02f);

	/** How bright the tube is. (Scalar parameter "Brightness" of the screen material; the picture is its texture parameter "Screen".) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float ScreenBrightness = 1.1f;

	/** The tube's light on the sleeve and whatever is near. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 0))
	float GlowIntensity = 0.5f;

	/** The picture is this many pixels square, redrawn this many times a second while the device is up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 128, ClampMax = 1024))
	int32 ScreenPixels = 512;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Look", meta = (ClampMin = 5, ClampMax = 60))
	float ScreenHz = 30.f;

	// ---------- the trace of the space ----------

	/** The edge of the tube's ring is this many cells from the walker. (The space starts 16 across the radius.) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Trace", meta = (ClampMin = 4))
	float RangeCells = 22.f;

	/** The sweep takes this long to go once round: the trace is always a little out of date, and it shows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Trace", meta = (ClampMin = 0.2))
	float SweepSeconds = 2.4f;

	/** How unsure each measured point is, in cells. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Trace", meta = (ClampMin = 0))
	float TraceNoiseCells = 0.5f;

	// ---------- the dial ----------

	/** One click of the wheel turns the dial this far (the whole dial is 0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Dial", meta = (ClampMin = 0.001))
	float NotchSize = 0.012f;

	/** How near the dial must be to the door's note to hear it at all. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Dial", meta = (ClampMin = 0.005))
	float Bandwidth = 0.045f;

	/** How narrow the aerial's beam is: 1 is broad (half strength 60 degrees off), 4 is narrow (33 degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Dial", meta = (ClampMin = 0.5))
	float Beam = 3.f;

	// ---------- the words ----------

	/** Letters a second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 1))
	float TypeSpeed = 26.f;

	/** A sentence stays bright this long; after that it stays, dimmer, until the next comes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 1))
	float FreshSeconds = 14.f;

	/** Letters to a line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 8))
	int32 LineLetters = 26;

	/** A page to be read is set larger than what the kin says in passing: so many times WordScale, and so many letters to a line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 0.5))
	float ReadScale = 1.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 8))
	int32 ReadLetters = 20;

	/** Letters a second when a page is being read (faster than speech: the reader is waiting). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 1))
	float ReadTypeSpeed = 42.f;

	/** Size of the words on the tube. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Words", meta = (ClampMin = 0.3))
	float WordScale = 1.25f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Forest")
	TObjectPtr<UPointLightComponent> Glow;

private:
	UFUNCTION()
	void Paint(UCanvas* Canvas, int32 Width, int32 Height);

	void HandleSnapshot(const FForestSnapshot& Snapshot);
	void HandleDoor(const FForestDoor& InDoor);
	void HandleMind(const FForestMind& Mind);
	void HandleEvent(const FString& Type, const TSharedRef<FJsonObject>& Msg);
	void Listen(float DeltaSeconds);
	void Sweep(double Now, float DeltaSeconds);
	void Retune();

	UPROPERTY(Transient)
	TObjectPtr<UCanvasRenderTarget2D> Screen;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LampMID;

	TWeakObjectPtr<AForestDoor> Door;

	double Raise = 0.0;
	double SinceDraw = 0.0;

	// the trace: the radii as last measured, and how far round the sweep is
	TArray<double> Traced;
	double SweepAt = 0.0;
	int32 SweepIndex = 0;

	// the dial (both can be read and set on the live device, for testing: put Dial on Note and it is tuned)
	UPROPERTY(EditAnywhere, Transient, Category = "Forest|Debug")
	double Dial = 0.5;

	/** The door's note. Changes whenever the door jumps or comes back from nothing. */
	UPROPERTY(EditAnywhere, Transient, Category = "Forest|Debug")
	double Note = 0.3;
	bool bDoorWasThere = false;
	double Pull = 0.0;
	double Gain = 0.0;
	double Tuned = 0.0;
	double Signal = 0.0;

	// the words
	TArray<FString> Waiting;
	FString Saying;
	bool bUrgent = false;
	double SaidAt = -1000.0;
	FString Mood;
	double Flash = 0.0;

	// what is being read
	TArray<FString> Pages;
	FString PageTitle;
	int32 PageIndex = 0;
	double PageAt = 0.0;
	/** 0 held as the hand holds it .. 1 held close to be read. */
	double Close = 0.0;
	bool bQuiet = false;
};
