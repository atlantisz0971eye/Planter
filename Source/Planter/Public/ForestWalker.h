// The person walking. First-person camera, movement and collision ported line by line from the 2D client
// (forest/web/client.js: blocked() and move()), and the 15 Hz pose the server lives on.
// No physics: the position is corrected with the server's own rules, so both sides always agree.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "ForestTypes.h"
#include "ForestWalker.generated.h"

class AForestDevice;
class AForestDoor;
class AForestGround;
class AForestTrees;
class AForestWall;
class UCameraComponent;
class UForestLink;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;
class USpotLightComponent;

/** Which menu the device is showing. */
enum class EForestMenu : uint8
{
	None,
	/** Before the first walk. */
	Start,
	/** Called up during a walk (Tab, or Escape outside the editor). */
	Pause,
	/** Reached from either: the settings, and their pages. */
	Settings,
	Picture,
	Lens,
	Sound,
	/** The mouse and the game pad. */
	Controls,
	/** The language model Yasmine speaks through: the player's own service, model and key. */
	Voice,
	Services,
	Models,
};

/** One line of the menu: what it says, what a click on it does, and what left / right does to it (a value). */
struct FForestMenuLine
{
	FString Text;
	TFunction<void()> Choose;
	TFunction<void(int32)> Turn;
};

/**
 * What the hands are asking for this frame, whichever of the keys, the mouse and a game pad it came from. Read once a
 * frame (AForestWalker::ReadHands); everything else asks this, and nothing else asks the keys.
 */
struct FForestHands
{
	/** X ahead, Y to the right; at most 1 long. A stick pushed part of the way asks for part of the pace. */
	FVector2D Walk = FVector2D::ZeroVector;
	/** Degrees to turn this frame: X to the right, Y upward. */
	FVector2D Look = FVector2D::ZeroVector;
	/** The device held up; notches the dial is turned by. */
	bool bRaise = false;
	double Notches = 0.0;
	/** Pressed this frame: choose / turn the page; back one page; the menu; another forest. */
	bool bConfirm = false;
	bool bBack = false;
	bool bMenu = false;
	bool bAgain = false;
	/** In a menu: lines to move down by, and steps to turn the value on the line by. */
	int32 MenuStep = 0;
	int32 MenuTurn = 0;
};

UCLASS()
class PLANTER_API AForestWalker : public APawn
{
	GENERATED_BODY()

public:
	AForestWalker();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ---------- the body-worn camera ----------
	// The look is a wide-angle camera strapped to the chest (as in body-cam footage): low, wide, bent at the
	// edges, never rigidly locked to where you aim, and with a small sensor's slow exposure.

	/** Height of the lens in centimetres: the chest, not the eyes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera")
	float CameraHeight = 135.f;

	/** The unit hangs tilted a little toward the ground (degrees, negative = down). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera")
	float MountPitch = -3.f;

	/** How hard the camera is pulled toward where the body faces. Lower = lazier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 1))
	float CameraStiffness = 130.f;

	/** How quickly the swing dies. Below about 2 * sqrt(stiffness) the camera overshoots and settles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0))
	float CameraDamping = 15.f;

	/** Strength of the bob and sway of walking (1 = as designed, 0 = none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0))
	float BobScale = 1.f;

	/** Cells covered by one full stride (two steps). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0.1))
	float StrideCells = 1.05f;

	/** Strength of breathing and hand-held drift while standing (1 = as designed, 0 = none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0))
	float Unsteadiness = 1.f;

	/** Barrel distortion of the lens (0 = none). Set at begin play. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0))
	float LensDistortion = 0.4f;

	/** Darkest and brightest exposure the sensor will settle on (EV100). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera")
	FVector2D ExposureRange = FVector2D(0.0, 0.4);

	/** How strongly the lamp's beam shows in thin mist. Only with volumetric fog (AForestWall::bVolumetricFog). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0))
	float BeamStrength = 0.12f;

	/** Fog density up to which the beam shows at full strength; above it the beam fades in proportion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera", meta = (ClampMin = 0.01))
	float BeamFullDensity = 2.f;

	/** Post-process material with scalar parameters "Distortion" and "Zoom". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera")
	TSoftObjectPtr<UMaterialInterface> LensMaterial;

	// ---------- the pull of the door ----------
	// The door is not found by seeing it from afar (it is in the fog like everything else). It is felt: the picture
	// bends toward where it stands, like light round a black hole, more the nearer it is. Far away there is nothing.
	// When it is out of view the bending comes in from that edge of the picture, so turning toward it finds it.

	/**
	 * Post-process material. Parameters: "Center" (vector; X, Y = where the door is in the picture, 0..1, may lie
	 * a little outside it), "Strength" (scalar 0..1), "Aspect" (scalar, width / height).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Door")
	TSoftObjectPtr<UMaterialInterface> WarpMaterial;

	/** Scales the whole effect (0 = off). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Door", meta = (ClampMin = 0, ClampMax = 2))
	float WarpStrength = 1.f;

	/** Further than this many cells, nothing is felt at all. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Door", meta = (ClampMin = 1))
	float WarpFarCells = 14.f;

	/** At this many cells and nearer, it is at its full strength. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Door", meta = (ClampMin = 0))
	float WarpNearCells = 1.2f;

	/** Above 1, it stays faint for most of the way in and climbs steeply over the last few cells. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Door", meta = (ClampMin = 0.2))
	float WarpCurve = 1.7f;

	/** How fast the strength follows (higher = snappier). The place it bends toward is never smoothed: a jump is a jump. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Door", meta = (ClampMin = 0.1))
	float WarpEaseSpeed = 3.f;

	/** The bending being applied right now, 0..1. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetWarp() const { return static_cast<float>(Warp); }

	// ---------- footing ----------
	// The ground is only drawn (the server's world is flat), but the body feels it: a large stone underfoot can
	// trip it, and standing water slows it. Neither ever brings the walker near a stop: the server reads anything
	// under 0.5 cells in a second as standing still, and stillness closes the space.

	/** Stones at least this many cm across can trip. Pebbles never do. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0))
	float TripMinCm = 20.f;

	/** The chance of a stumble each time such a stone comes underfoot. They can be seen: look down and walk round. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0, ClampMax = 1))
	float TripChance = 0.2f;

	/** How long a stumble lasts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0.1))
	float TripSeconds = 0.55f;

	/** Walking speed at the worst of a stumble, as a share of normal. Keep it well above 0.17 (see above). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0.2, ClampMax = 1))
	float TripSpeed = 0.3f;

	/** After a stumble, no other for this long. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0))
	float TripRestSeconds = 2.5f;

	/** Water shallower than this (cm) does not slow anyone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0))
	float WadeFromCm = 2.f;

	/**
	 * From this depth (cm) the slowing is at its full. The pools are shallow (most are under 10 cm; the deepest
	 * about 22): at 20 here, crossing an ordinary pool slowed nobody by more than a few percent.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 1))
	float WadeFullCm = 12.f;

	/** Walking speed in the deepest water, as a share of normal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Footing", meta = (ClampMin = 0.2, ClampMax = 1))
	float WadeSpeed = 0.75f;

	/** 0 on dry ground .. 1 in water at least WadeFullCm deep. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetWade() const { return static_cast<float>(Wade); }

	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsTripping() const { return Trip > 0.0; }

	// ---------- the device on the wrist ----------

	/** Spawned at begin play and strapped to the camera. Held up with the right mouse button; the wheel (or Q / E) turns its dial. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Device")
	TSubclassOf<AForestDevice> DeviceClass;

	/** Testing aid: holds the device up as if the right mouse button were down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	bool bAutoRaise = false;

	/** Testing aid: turns the dial at this many notches a second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	float AutoTune = 0.f;

	// ---------- the body ----------
	// The walker has a body: a man in a black suit, white shirt, dark tie, bare hands. The camera is strapped to
	// his chest, so what is seen of him is what a chest camera sees: his front and his legs when it tips down, an
	// arm at the edge of the picture, and his shadow. His head is never seen by him (it would fill the picture
	// when he looks up) but it is in the shadow. The parts are separate meshes (/Game/Forest/Body), stiff, moved
	// here: the legs swing and bend with the same step that bobs the camera, and at the forest's pace (which is a
	// run) the elbows come up, so that the gloves just reach the bottom of the picture at the top of each swing.
	// The arms are not set, they are led: each follows what it should be doing on a spring, so it lags, overshoots
	// and settles. A stumble throws them out. A tree that stops the walker may get a hand put against it.

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	bool bShowBody = true;

	/** Where the body stands against the camera's post (cm; X ahead): back, so the chest is just behind the lens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FVector BodyOffset = FVector(-25.0, 0.0, 0.0);

	/** Degrees: how far a thigh swings each way, how far a knee bends as the leg comes through, how far an arm swings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FVector Gait = FVector(24.0, 36.0, 20.0);

	/**
	 * Degrees the elbows are bent at the forest's pace (they hang nearly straight at a slow walk). This is what
	 * decides how much of the arms the camera sees: at 40 the gloves touch the bottom edge; at 60 the fists pump
	 * well into the picture.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 0, ClampMax = 110))
	float ArmBend = 40.f;

	/** Degrees the shoulders turn against the hips with each step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	float TorsoTwist = 6.f;

	/** The spring the arms hang on: how hard it pulls, and how quickly the swing dies (lower = looser, longer). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FVector2D ArmSpring = FVector2D(110.0, 13.0);

	/** Each time a tree stops the walker, the chance that the right hand goes out and rests on its trunk. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 0, ClampMax = 1))
	float BraceChance = 0.6f;

	/** The hand stays at least X seconds, and at most Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FVector2D BraceSeconds = FVector2D(0.7, 4.0);

	/** A trunk further than this from the shoulder (cm) is out of reach, and is left alone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body", meta = (ClampMin = 20))
	float BraceReach = 76.f;

	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsBracing() const { return bBracing; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FLinearColor SuitColor = FLinearColor(0.006f, 0.006f, 0.007f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FLinearColor ShirtColor = FLinearColor(0.55f, 0.55f, 0.52f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Body")
	FLinearColor SkinColor = FLinearColor(0.42f, 0.28f, 0.22f);

	// ---------- being told ----------
	// Before the first walk the device is lifted for the walker and held close, and Yasmine says what there is to
	// know, a page at a time (left mouse button, Space or Enter turns the page). Nothing moves until it has been
	// read: the server is asked to wait, and starts the walk when the last page is turned.
	// She gives no errand. The walk is not about reaching the door: she is looking for the walker, and the walker
	// for her. The door is only "something else in this wood".

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Briefing")
	bool bBrief = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Briefing")
	FString BriefingTitle = TEXT("YASMINE");

	/** One entry is one page: at most nine lines of twenty letters (AForestDevice::ReadLetters). A line break is kept. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Briefing")
	TArray<FString> Briefing;

	/** The same pages in Chinese, shown when that is the language chosen in the menu. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Briefing")
	TArray<FString> BriefingChinese;

	// ---------- the menu ----------
	// The game has no screen of its own for a menu: it is on the device. Before the first walk the device is lifted
	// and shows it (begin, language, leave); "begin" goes straight on to what Yasmine says, with the device never
	// lowered, and when her last page is turned the arm comes down and the walk has begun. During a walk Tab brings
	// the menu back (go on, another forest, language, leave), and the forest waits while it is up.

	/** The name at the top of the menu. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Menu")
	FString MenuTitle = TEXT("PLANTER");

	/** Testing aid: brings the menu up as if Tab had been pressed (once; it clears itself). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	bool bAutoMenu = false;

	/** Testing aid: chooses this line of the menu as soon as one is up (-1 = leave it to the player). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	int32 AutoChoose = -1;

	/** Testing aid: turns the value on the line the hand is on, this many steps (once; it clears itself). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	int32 AutoNudge = 0;

	/** Testing aid: moves the hand to this line without choosing it (-1 = leave it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	int32 AutoPoint = -1;

	/** Testing aid: what "paste" takes instead of the clipboard, when this is not empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	FString PasteInstead;

	/** The lens's colour fringing and grain, when the player has not turned them off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera")
	float LensFringe = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Camera")
	float LensGrain = 0.5f;

	/** Testing aid: turns a page by itself every so many seconds (0 = never). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	float AutoRead = 0.f;

	/** Stand where you are (the room beyond the door holds the walker until Yasmine has been read). Looking is free. */
	void SetHeld(bool bInHeld) { bHeld = bInHeld; }

	// ---------- the room beyond the door ----------

	/**
	 * Takes the walker out of the forest and into a room: Origin is the middle of its floor (world, cm), Start
	 * where they stand (cm from that middle), HalfSize how far from the middle they may go each way. From then
	 * on they walk the room, slowly, and nothing is sent to the server. A new forest takes them back.
	 */
	void EnterRoom(const FVector& Origin, const FVector2D& Start, double YawDegrees, const FVector2D& HalfSize);

	UFUNCTION(BlueprintPure, Category = "Forest")
	bool IsInRoom() const { return bInRoom; }

	/** Walking pace in the room, cm a second: there is nowhere to hurry to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float RoomWalkSpeed = 130.f;

	/** Every place the walker has been in this forest, in cells, half a cell apart: the yarn on the ceiling is laid along it. */
	const TArray<FVector2D>& GetTrail() const { return Trail; }

	AForestDevice* GetDevice() const { return Device; }

	/** Which way the body faces, in radians: the server's atan2(dy, dx). */
	UFUNCTION(BlueprintPure, Category = "Forest")
	float GetHeading() const { return static_cast<float>(Heading); }

	/**
	 * Turn speed for the mouse. The engine already scales raw mouse counts by 0.07 (AxisConfig in DefaultInput.ini),
	 * so 0.7 here is about 0.05 degrees per count: a full turn in ~11 cm at 1600 DPI.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float MouseSensitivity = 0.7f;

	/** Degrees per second when turning with the arrow keys. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest")
	float KeyTurnSpeed = 110.f;

	// ---------- a game pad ----------
	// Left stick walks, right stick looks, the left trigger raises the device (it is on the left wrist), the bumpers
	// turn its dial (the D-pad one notch at a time). A chooses and turns the page, B goes back, the menu button is
	// the menu, Y asks for another forest when a walk is over. In a menu the D-pad or the left stick moves.

	/** Degrees a second at the right stick's full push: X turning, Y looking up and down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pad")
	FVector2D PadTurnSpeed = FVector2D(190.0, 110.0);

	/** Above 1, the stick is gentle near the middle and quick only near its edge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pad", meta = (ClampMin = 1, ClampMax = 4))
	float PadCurve = 1.8f;

	/** How far a stick must be pushed before it counts: X the left one, Y the right one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pad")
	FVector2D PadDeadZone = FVector2D(0.22, 0.18);

	/**
	 * The share of the full pace a barely pushed left stick gives. Never a crawl: the server reads less than half a
	 * cell in a second as standing still, and stillness closes the fog (3 cells a second x 0.45 is well clear of it,
	 * also through a stumble and through water).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Pad", meta = (ClampMin = 0.3, ClampMax = 1))
	float PadSlowest = 0.45f;

	/** Testing aid: the two sticks as if pushed (each -1..1; X right, Y up). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	FVector2D AutoStick = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Debug")
	FVector2D AutoStickLook = FVector2D::ZeroVector;

	/** What the pad's motors are being asked for right now: X the heavy pair, Y the light pair, each 0..1. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	FVector2D GetShudder() const { return FVector2D(ShudderLowNow, ShudderHighNow); }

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

	/** Where the step is: one stride is a full turn (two footfalls), and how strongly the walker is stepping, 0..1. */
	double GetStepPhase() const { return StepPhase; }
	double GetStepAmount() const { return StepAmount; }

	/** Position in server cells. */
	UFUNCTION(BlueprintPure, Category = "Forest")
	FVector2D GetCellPosition() const { return FVector2D(X, Y); }

	/**
	 * Trying to walk into something and making less than this share of the ground meant counts as being held by it
	 * (what the pose reports as blocked, or as pushing the wall). Sliding along a trunk at an angle makes more.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (ClampMin = 0.05, ClampMax = 0.9))
	float HinderedShare = 0.3f;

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
	void UpdateCamera(float DeltaSeconds);
	void UpdateWarp(float DeltaSeconds);
	void WalkRoom(APlayerController* Player, double DeltaSeconds);
	void BuildBody();
	void UpdateBody(double BodyYaw, float DeltaSeconds);
	void FeelTrees(double DeltaSeconds);
	bool Reading(APlayerController* Player, UForestLink* Link, float DeltaSeconds);
	/** Fills Hands from the keys, the mouse and the pad, and notes which of them was touched last. */
	void ReadHands(APlayerController* Player, float DeltaSeconds);
	/** A jolt in the pad: the heavy motors and the light ones, 0..1. It dies away by itself. */
	void Shudder(double Low, double High);
	void UpdateShudder(APlayerController* Player, float DeltaSeconds);
	/** A page of Yasmine's with the keys it names put in: the pad's, when that is what is in the hands. */
	FString Told(const FString& Page) const;

	FForestHands Hands;
	/** Which way the D-pad or the left stick is held in a menu, for how long, and when it next counts again. */
	FIntPoint MenuPush = FIntPoint::ZeroValue;
	double MenuPushFor = 0.0;
	double MenuPushNext = 0.0;
	double ShudderLow = 0.0;
	double ShudderHigh = 0.0;
	double ShudderLowNow = 0.0;
	double ShudderHighNow = 0.0;
	uint64 ShudderLowHandle = 0;
	uint64 ShudderHighHandle = 0;
	double LastPull = 0.0;
	bool bShookAtBump = false;
	// The menu (ForestWalkerMenu.cpp).
	void OpenMenu(EForestMenu Which);
	void ShowMenu();
	void CloseMenu();
	void ChooseMenu();
	/** Go to another page, to come back from. */
	void GoMenu(EForestMenu Which);
	/** Back to the page this one was reached from; out of the menu if it is where a walk was paused. */
	void BackMenu();
	void TurnMenu(int32 Way);
	/** The lines of the page that is up, its title and the note under them. */
	void BuildMenu(FString& Title, FString& Note);
	void BuildPicture();
	void BuildVoice(FString& Note);
	void LeavePage(EForestMenu Page);
	FString Pasted() const;

	EForestMenu Menu = EForestMenu::None;
	int32 MenuIndex = 0;
	TArray<FForestMenuLine> MenuNow;
	/** The pages gone through to get here, and which line the hand was on in each. */
	TArray<TPair<EForestMenu, int32>> MenuTrail;
	/** Something to say under the lines for a moment (what a paste did), until the hand moves. */
	FString MenuSaid;
	/** The window or the resolution was changed on the picture page and has not been put into effect yet. */
	bool bPictureChanged = false;
	FDelegateHandle ModelHandle;
	/** The server has been asked to wait (a menu or a page is up) and has not yet been let go. */
	bool bHoldingServer = false;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> BodyRoot;

	/** Torso, head, right upper arm, left upper arm, right thigh, left thigh, right shin, left shin, right forearm, left forearm, right hand, left hand. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BodyParts;

	/** Each arm (right, left): degrees forward, out from the body, turned in, and bent at the elbow; and how fast each is changing. */
	double ArmPose[2][4] = { { 0.0, 4.0, 6.0, 8.0 }, { 0.0, 4.0, 6.0, 8.0 } };
	double ArmSpeed[2][4] = { { 0.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0, 0.0 } };
	/** How far through a stumble's lurch the body is, 0..1 (set by the camera, which lurches with it). */
	double LurchNow = 0.0;

	// a hand on a tree
	bool bBracing = false;
	bool bBumped = false;
	bool bWasBumped = false;
	FIntPoint BraceCell = FIntPoint::ZeroValue;
	double BraceFor = 0.0;
	double BraceRest = 0.0;
	double BraceWeight = 0.0;
	FQuat BraceUpper = FQuat::Identity;
	FQuat BraceHand = FQuat::Identity;
	double BraceElbow = 0.0;

	bool bHeld = false;
	double SinceTurn = 0.0;
	double PaceNow();
	void FeelStones();
	void DriveDevice(float DeltaSeconds);

	UPROPERTY(Transient)
	TObjectPtr<AForestDevice> Device;

	bool bInRoom = false;
	FVector RoomOrigin = FVector::ZeroVector;
	FVector2D RoomHalf = FVector2D::ZeroVector;
	TArray<FVector2D> Trail;

	TWeakObjectPtr<AForestGround> Ground;
	/** The large stones the body is over right now, so each trips at most once per crossing. */
	TSet<int64> Underfoot;
	/** 1 at the moment of a stumble, running down to 0 as it is recovered. */
	double Trip = 0.0;
	double TripSide = 1.0;
	double TripRest = 0.0;
	double Wade = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LensMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WarpMID;

	TWeakObjectPtr<AForestDoor> Door;
	double Warp = 0.0;

	/** Where the camera actually points (degrees), chasing the aim on a spring. */
	double CameraYaw = 0.0;
	double CameraPitch = 0.0;
	double CameraYawSpeed = 0.0;
	double CameraPitchSpeed = 0.0;
	double StepPhase = 0.0;
	double StepAmount = 0.0;
	double LastCameraX = 0.5;
	double LastCameraY = 0.5;

	TWeakObjectPtr<AForestTrees> Trees;
	TWeakObjectPtr<AForestWall> Edge;

	/** Position in cells, heading in radians: exactly what goes into the pose. */
	double X = 0.5;
	double Y = 0.5;
	double Heading = 0.0;
	bool bStuck = false;
	bool bAtWall = false;
	/** Ground meant and ground made lately (cells, fading over a third of a second), and what they say. */
	double WantWalk = 0.0;
	double GotWalk = 0.0;
	bool bHindered = false;
	bool bHasWorld = false;
	double SincePose = 0.0;

	/** As a viewer (or in a replay) we follow the walker the server reports. */
	bool bHasTarget = false;
	FForestPlayerPose FollowTarget;
};
