#include "ForestWalker.h"

#include "Camera/CameraComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ForestDevice.h"
#include "ForestDoor.h"
#include "ForestGround.h"
#include "ForestLink.h"
#include "ForestOptions.h"
#include "ForestSound.h"
#include "ForestTrees.h"
#include "ForestWall.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	/** How far inside the wall the walker must stay, and where the wall puts them back (cells). */
	constexpr double WallMargin = 0.3;
	constexpr double WallPushBack = 0.4;

	UForestLink* GetLink(const AActor* Actor)
	{
		const UGameInstance* GameInstance = Actor ? Actor->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}
}

AForestWalker::AForestWalker()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// A camera worn on the chest. It does not follow the aim rigidly: UpdateCamera() places it every frame.
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetRelativeLocation(FVector(0.0, 0.0, CameraHeight));
	Camera->bUsePawnControlRotation = false;
	Camera->SetFieldOfView(118.f);

	// The lamp is part of the camera unit, just beside the lens, so it shakes with it.
	// No inverse-square falloff, and no physical units. Tried twice (2026-11-24): with a real falloff a trunk at
	// arm's length burns out to a white disc, and the auto exposure then crushes everything else to black.
	Torch = CreateDefaultSubobject<USpotLightComponent>(TEXT("Torch"));
	Torch->SetupAttachment(Camera);
	Torch->SetRelativeLocation(FVector(4.0, 9.0, -5.0));
	Torch->bUseInverseSquaredFalloff = false;
	Torch->SetLightFalloffExponent(2.5f);
	Torch->SetIntensity(2.5f);
	Torch->SetLightColor(FLinearColor(1.f, 0.95f, 0.86f));
	Torch->SetInnerConeAngle(14.f);
	Torch->SetOuterConeAngle(42.f);
	Torch->SetAttenuationRadius(1900.f);
	Torch->SetCastShadows(true);
	// Only matters when the edge runs volumetric fog (off by default); then UpdateCamera() sets it every frame.
	Torch->SetVolumetricScatteringIntensity(0.f);

	LensMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_BodycamLens.M_BodycamLens")));
	WarpMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_DoorWarp.M_DoorWarp")));

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	// Yasmine speaks first. She does not send the walker after anything: she is looking for them, and says so.
	// ({move}, {raise} and {tune} are where she names what to press: Told() puts in the keys or the pad's.)
	Briefing = {
		TEXT("It is Yasmine.\n\nYou made me. You may not remember."),
		TEXT("I cannot see you in this fog.\n\nI only feel where you step."),
		TEXT("I am looking for you.\n\nI think you are looking for me."),
		TEXT("When I plant, I wait.\n\nCome to where the young trees rise, and I will feel you there."),
		TEXT("{move}\n\nWhen you stand still the fog closes in, and I lose you."),
		TEXT("This set on your wrist is how I reach you.\n\n{raise} My words come up here."),
		TEXT("The bar shows how thick the fog is around you.\n\nWhere something is planted, it gives way a little."),
		TEXT("There is something else in this wood.\n\nIt is not me. I do not know what it wants with you."),
		TEXT("{tune}\n\nWhen the two waves meet, turn yourself. The marks fill toward it."),
		TEXT("I will be here.\n\nWalk."),
	};
	BriefingChinese = {
		TEXT("我是 Yasmine。\n\n是你造了我。你也许不记得了。"),
		TEXT("这片雾里我看不见你。\n\n我只感觉得到你落脚的地方。"),
		TEXT("我在找你。\n\n我想，你也在找我。"),
		TEXT("我种下什么，就在那里等。\n\n到幼树长起来的地方来，我会感觉到你。"),
		TEXT("{move}\n\n你一站住，雾就合拢，我就找不到你了。"),
		TEXT("你腕上这台机器，是我够到你的办法。\n\n{raise}我的话会出现在这里。"),
		TEXT("那条横格，是你身边的雾有多浓。\n\n哪里种下了东西，雾就让开一点。"),
		TEXT("这林子里还有别的东西。\n\n它不是我。我不知道它要你什么。"),
		TEXT("{tune}\n\n两条波叠在一起的时候，转身。刻度会朝它亮起来。"),
		TEXT("我会在这里。\n\n走吧。"),
	};
}

void AForestWalker::BeginPlay()
{
	Super::BeginPlay();

	Camera->SetRelativeLocation(FVector(0.0, 0.0, CameraHeight));

	// A small, cheap sensor behind a wide lens.
	FPostProcessSettings& Lens = Camera->PostProcessSettings;
	Lens.bOverride_VignetteIntensity = true;
	Lens.VignetteIntensity = 0.45f;
	Lens.bOverride_SceneFringeIntensity = true;
	Lens.SceneFringeIntensity = LensFringe;
	Lens.bOverride_FilmGrainIntensity = true;
	Lens.FilmGrainIntensity = LensGrain;
	Lens.bOverride_BloomIntensity = true;
	Lens.BloomIntensity = 1.1f;
	Lens.bOverride_MotionBlurAmount = true;
	Lens.MotionBlurAmount = 0.3f;
	Lens.bOverride_MotionBlurMax = true;
	Lens.MotionBlurMax = 3.f;
	// Exposure may breathe a little, slowly, but stays close to one level: a wide range let one bright patch
	// of lit bark black out the rest of the frame.
	Lens.bOverride_AutoExposureMethod = true;
	Lens.AutoExposureMethod = AEM_Histogram;
	Lens.bOverride_AutoExposureMinBrightness = true;
	Lens.AutoExposureMinBrightness = ExposureRange.X;
	Lens.bOverride_AutoExposureMaxBrightness = true;
	Lens.AutoExposureMaxBrightness = ExposureRange.Y;
	Lens.bOverride_AutoExposureSpeedUp = true;
	Lens.AutoExposureSpeedUp = 1.6f;
	Lens.bOverride_AutoExposureSpeedDown = true;
	Lens.AutoExposureSpeedDown = 0.6f;
	// Flat, slightly cold video colour.
	Lens.bOverride_ColorSaturation = true;
	Lens.ColorSaturation = FVector4(0.84, 0.87, 0.9, 1.0);
	Lens.bOverride_ColorContrast = true;
	Lens.ColorContrast = FVector4(1.06, 1.06, 1.06, 1.0);

	// The door's pull bends the picture before the lens does, so the lens bends the bending too.
	if (UMaterialInterface* Material = WarpMaterial.IsNull() ? nullptr : WarpMaterial.LoadSynchronous())
	{
		WarpMID = UMaterialInstanceDynamic::Create(Material, this);
		WarpMID->SetScalarParameterValue(TEXT("Strength"), 0.f);
		Lens.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, WarpMID));
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Warp material %s is missing: the door will not be felt"), *WarpMaterial.ToString());
	}

	if (UMaterialInterface* Material = LensMaterial.IsNull() ? nullptr : LensMaterial.LoadSynchronous())
	{
		LensMID = UMaterialInstanceDynamic::Create(Material, this);
		LensMID->SetScalarParameterValue(TEXT("Distortion"), LensDistortion);
		// Zoom in just enough that the bent corners never show past the edge of the frame.
		LensMID->SetScalarParameterValue(TEXT("Zoom"), 1.f / (1.f + LensDistortion * 0.5f));
		Lens.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, LensMID));
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Lens material %s is missing: no wide-angle distortion"), *LensMaterial.ToString());
	}

	if (APlayerController* Player = Cast<APlayerController>(GetController()))
	{
		Player->SetInputMode(FInputModeGameOnly());
		Player->SetShowMouseCursor(false);
	}

	BuildBody();

	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Device = GetWorld()->SpawnActor<AForestDevice>(DeviceClass ? *DeviceClass : AForestDevice::StaticClass(), FTransform::Identity, Params);
		if (Device)
		{
			Device->AttachToComponent(Camera, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		}
	}

	if (UForestLink* Link = GetLink(this))
	{
		Link->OnSnapshot.AddUObject(this, &AForestWalker::HandleSnapshot);
		Link->OnPlayer.AddUObject(this, &AForestWalker::HandlePlayer);
		// News of the language model redraws the page that shows it.
		ModelHandle = Link->OnModel.AddWeakLambda(this, [this]()
		{
			if (Menu == EForestMenu::Voice || Menu == EForestMenu::Services || Menu == EForestMenu::Models)
			{
				ShowMenu();
			}
		});
	}
	SyncActor();
}

FString AForestWalker::Told(const FString& Page) const
{
	const bool bPad = Forest::UsingPad();
	FString Out = Page;
	Out.ReplaceInline(TEXT("{move}"), bPad
		? Forest::Say(TEXT("Walk: LEFT STICK.\nLook: RIGHT STICK."), TEXT("走：左摇杆。\n看：右摇杆。"))
		: Forest::Say(TEXT("Walk: W A S D.\nLook: the mouse."), TEXT("走：W A S D。\n看：鼠标。")));
	Out.ReplaceInline(TEXT("{raise}"), bPad
		? Forest::Say(TEXT("Hold LEFT TRIGGER to raise it."), TEXT("按住左扳机把它抬起来。"))
		: Forest::Say(TEXT("Hold RIGHT MOUSE to raise it."), TEXT("按住鼠标右键把它抬起来。")));
	Out.ReplaceInline(TEXT("{tune}"), bPad
		? Forest::Say(TEXT("LB and RB tune this set to it."), TEXT("LB 和 RB 把这台机器对准它。"))
		: Forest::Say(TEXT("The WHEEL (or Q and E) tunes this set to it."), TEXT("滚轮（或 Q、E）把这台机器对准它。")));
	return Out;
}

void AForestWalker::ReadHands(APlayerController* Player, float DeltaSeconds)
{
	Hands = FForestHands();
	const FForestOptions& Set = Forest::Options();
	const bool bInMenu = Menu != EForestMenu::None;

	FVector2D Left = AutoStick;
	FVector2D Right = AutoStickLook;
	bool bPadTouched = !Left.IsNearlyZero() || !Right.IsNearlyZero();
	bool bKeysTouched = false;
	FIntPoint Push = FIntPoint::ZeroValue;

	if (Player)
	{
		const auto Down = [Player](const FKey& Key) { return Player->IsInputKeyDown(Key); };
		const auto Hit = [Player](const FKey& Key) { return Player->WasInputKeyJustPressed(Key); };

		// ---- the keys and the mouse ----
		Hands.Walk.X += (Down(EKeys::W) || Down(EKeys::Up)) ? 1.0 : 0.0;
		Hands.Walk.X -= (Down(EKeys::S) || Down(EKeys::Down)) ? 1.0 : 0.0;
		Hands.Walk.Y += Down(EKeys::D) ? 1.0 : 0.0;
		Hands.Walk.Y -= Down(EKeys::A) ? 1.0 : 0.0;

		float MouseX = 0.f;
		float MouseY = 0.f;
		Player->GetInputMouseDelta(MouseX, MouseY);
		const float MouseSpeed = MouseSensitivity * Set.Mouse;
		Hands.Look.X += MouseX * MouseSpeed;
		Hands.Look.Y += MouseY * MouseSpeed;
		// (in a menu the arrows change the line's value, and leave the view alone)
		if (!bInMenu)
		{
			Hands.Look.X += Down(EKeys::Right) ? KeyTurnSpeed * DeltaSeconds : 0.0;
			Hands.Look.X -= Down(EKeys::Left) ? KeyTurnSpeed * DeltaSeconds : 0.0;
		}

		Hands.bRaise |= Down(EKeys::RightMouseButton);
		// The dial: one notch per click of the wheel; Q and E turn it steadily.
		Hands.Notches += Hit(EKeys::MouseScrollUp) ? 1.0 : 0.0;
		Hands.Notches -= Hit(EKeys::MouseScrollDown) ? 1.0 : 0.0;
		Hands.Notches += Down(EKeys::E) ? 8.0 * DeltaSeconds : 0.0;
		Hands.Notches -= Down(EKeys::Q) ? 8.0 * DeltaSeconds : 0.0;

		Hands.bConfirm |= Hit(EKeys::LeftMouseButton) || Hit(EKeys::SpaceBar) || Hit(EKeys::Enter);
		// (Escape leaves a play-in-editor session, so Tab does the same thing.)
		Hands.bMenu |= Hit(EKeys::Tab) || Hit(EKeys::Escape);
		Hands.bAgain |= Hit(EKeys::R);
		Hands.MenuStep -= (Hit(EKeys::W) || Hit(EKeys::Up) || Hit(EKeys::MouseScrollUp)) ? 1 : 0;
		Hands.MenuStep += (Hit(EKeys::S) || Hit(EKeys::Down) || Hit(EKeys::MouseScrollDown)) ? 1 : 0;
		Hands.MenuTurn -= (Hit(EKeys::A) || Hit(EKeys::Left)) ? 1 : 0;
		Hands.MenuTurn += (Hit(EKeys::D) || Hit(EKeys::Right)) ? 1 : 0;

		bKeysTouched = !Hands.Walk.IsNearlyZero() || FMath::Abs(MouseX) + FMath::Abs(MouseY) > 0.f || Hands.bRaise
			|| Hands.Notches != 0.0 || Hands.bConfirm || Hands.bMenu || Hands.bAgain || Hands.MenuStep != 0 || Hands.MenuTurn != 0
			|| Down(EKeys::Left) || Down(EKeys::Right);

		// ---- the pad ----
		// The sticks are read as they are and given a round dead zone here (the engine's is one axis at a time,
		// which pulls a stick held at an angle toward straight ahead).
		if (const UPlayerInput* Keys = Player->PlayerInput)
		{
			Left += FVector2D(Keys->GetRawKeyValue(EKeys::Gamepad_LeftX), Keys->GetRawKeyValue(EKeys::Gamepad_LeftY));
			// (the right stick's Y arrives the other way up from the left one's: pushed away from the player it is
			// negative. Found by the first person to hold the pad: up looked down.)
			Right += FVector2D(Keys->GetRawKeyValue(EKeys::Gamepad_RightX), -Keys->GetRawKeyValue(EKeys::Gamepad_RightY));
		}
		const bool bTrigger = Player->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis) > 0.3f;
		Hands.bRaise |= bTrigger;
		Hands.Notches += Down(EKeys::Gamepad_RightShoulder) ? 8.0 * DeltaSeconds : 0.0;
		Hands.Notches -= Down(EKeys::Gamepad_LeftShoulder) ? 8.0 * DeltaSeconds : 0.0;
		const bool bPadConfirm = Hit(EKeys::Gamepad_FaceButton_Bottom);
		const bool bPadBack = Hit(EKeys::Gamepad_FaceButton_Right);
		const bool bPadMenu = Hit(EKeys::Gamepad_Special_Right);
		const bool bPadAgain = Hit(EKeys::Gamepad_FaceButton_Top);
		Hands.bConfirm |= bPadConfirm;
		Hands.bBack |= bPadBack;
		Hands.bMenu |= bPadMenu;
		Hands.bAgain |= bPadAgain;

		const bool bCross = Down(EKeys::Gamepad_DPad_Up) || Down(EKeys::Gamepad_DPad_Down) || Down(EKeys::Gamepad_DPad_Left) || Down(EKeys::Gamepad_DPad_Right);
		if (bInMenu)
		{
			Push.Y = (Down(EKeys::Gamepad_DPad_Down) ? 1 : 0) - (Down(EKeys::Gamepad_DPad_Up) ? 1 : 0);
			Push.X = Push.Y != 0 ? 0 : (Down(EKeys::Gamepad_DPad_Right) ? 1 : 0) - (Down(EKeys::Gamepad_DPad_Left) ? 1 : 0);
		}
		else
		{
			// Out of a menu the D-pad turns the dial a notch at a time.
			Hands.Notches += Hit(EKeys::Gamepad_DPad_Right) ? 1.0 : 0.0;
			Hands.Notches -= Hit(EKeys::Gamepad_DPad_Left) ? 1.0 : 0.0;
		}
		bPadTouched |= bTrigger || bCross || bPadConfirm || bPadBack || bPadMenu || bPadAgain
			|| Down(EKeys::Gamepad_RightShoulder) || Down(EKeys::Gamepad_LeftShoulder);
	}

	// The left stick: which way, and how hard. Past the dead zone it starts at PadSlowest of the pace, not at nothing.
	const double LeftPush = Left.Size();
	if (LeftPush > PadDeadZone.X)
	{
		const double Share = FMath::Clamp((LeftPush - PadDeadZone.X) / FMath::Max(0.05, 0.95 - PadDeadZone.X), 0.0, 1.0);
		const FVector2D Way = Left / LeftPush;
		if (!bInMenu)
		{
			Hands.Walk += FVector2D(Way.Y, Way.X) * FMath::Lerp(static_cast<double>(PadSlowest), 1.0, Share);
		}
		// In a menu it moves the hand, as the D-pad does.
		else if (Push == FIntPoint::ZeroValue && LeftPush > 0.55)
		{
			if (FMath::Abs(Left.Y) >= FMath::Abs(Left.X))
			{
				Push.Y = Left.Y > 0.0 ? -1 : 1;
			}
			else
			{
				Push.X = Left.X > 0.0 ? 1 : -1;
			}
		}
		bPadTouched = true;
	}
	if (Hands.Walk.SizeSquared() > 1.0)
	{
		Hands.Walk.Normalize();
	}

	// The right stick: gentle near the middle, quick at the edge.
	const double RightPush = Right.Size();
	if (RightPush > PadDeadZone.Y)
	{
		const double Share = FMath::Clamp((RightPush - PadDeadZone.Y) / FMath::Max(0.05, 0.97 - PadDeadZone.Y), 0.0, 1.0);
		const FVector2D Way = Right / RightPush * FMath::Pow(Share, static_cast<double>(PadCurve)) * Set.Pad * DeltaSeconds;
		Hands.Look.X += Way.X * PadTurnSpeed.X;
		Hands.Look.Y += Way.Y * PadTurnSpeed.Y * (Set.bPadFlip ? -1.0 : 1.0);
		bPadTouched = true;
	}

	// A direction held in a menu counts once, then again and again after a moment.
	if (Push != MenuPush)
	{
		MenuPush = Push;
		MenuPushFor = 0.0;
		MenuPushNext = 0.4;
		Hands.MenuStep += Push.Y;
		Hands.MenuTurn += Push.X;
	}
	else if (Push != FIntPoint::ZeroValue)
	{
		MenuPushFor += DeltaSeconds;
		if (MenuPushFor >= MenuPushNext)
		{
			MenuPushNext += 0.13;
			Hands.MenuStep += Push.Y;
			Hands.MenuTurn += Push.X;
		}
	}

	// Whichever was touched last is what the words on the screen name.
	const bool bPad = bPadTouched ? true : (bKeysTouched ? false : Forest::UsingPad());
	if (bPad != Forest::UsingPad())
	{
		Forest::SetUsingPad(bPad);
		if (bInMenu)
		{
			ShowMenu();
		}
	}
}

void AForestWalker::Shudder(double Low, double High)
{
	ShudderLow = FMath::Max(ShudderLow, Low);
	ShudderHigh = FMath::Max(ShudderHigh, High);
}

void AForestWalker::UpdateShudder(APlayerController* Player, float DeltaSeconds)
{
	// Jolts die away quickly: the heavy motors a little slower than the light ones.
	ShudderLow *= FMath::Exp(-DeltaSeconds / 0.22);
	ShudderHigh *= FMath::Exp(-DeltaSeconds / 0.14);

	double Low = ShudderLow;
	double High = ShudderHigh;
	if (!bInRoom)
	{
		// The door is felt before it is seen: the same pull that bends the picture hums in the hands.
		High += Warp * 0.22;
		// Something is in the way and will not give.
		Low += bHindered ? 0.1 : 0.0;
		// The law has just changed itself: the door has begun to come.
		const double Pull = Door.IsValid() ? static_cast<double>(Door->GetPull()) : 0.0;
		if (Pull > 0.02 && LastPull <= 0.02)
		{
			Shudder(0.5, 0.2);
		}
		LastPull = Pull;
		if (bBumped && !bShookAtBump)
		{
			Shudder(0.3, 0.08);
		}
		bShookAtBump = bBumped;
	}
	// Nothing while the device is being read or the menu is up, with the keys and mouse in the hands, or switched off.
	const bool bQuiet = !Forest::UsingPad() || !Forest::Options().bShudder || Menu != EForestMenu::None || (Device && Device->IsReading());
	ShudderLowNow = bQuiet ? 0.0 : FMath::Clamp(Low, 0.0, 1.0);
	ShudderHighNow = bQuiet ? 0.0 : FMath::Clamp(High, 0.0, 1.0);

	if (!Player)
	{
		return;
	}
	const auto Drive = [Player](uint64& Handle, double Value, bool bHeavy)
	{
		if (Value > 0.004)
		{
			Handle = Player->PlayDynamicForceFeedback(static_cast<float>(Value), -1.f, bHeavy, !bHeavy, bHeavy, !bHeavy,
				Handle ? EDynamicForceFeedbackAction::Update : EDynamicForceFeedbackAction::Start, Handle);
		}
		else if (Handle)
		{
			Player->PlayDynamicForceFeedback(0.f, 0.f, bHeavy, !bHeavy, bHeavy, !bHeavy, EDynamicForceFeedbackAction::Stop, Handle);
			Handle = 0;
		}
	};
	Drive(ShudderLowHandle, ShudderLowNow, true);
	Drive(ShudderHighHandle, ShudderHighNow, false);
}

void AForestWalker::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APlayerController* Player = Cast<APlayerController>(GetController()))
	{
		ShudderLowNow = 0.0;
		ShudderHighNow = 0.0;
		for (uint64* Handle : { &ShudderLowHandle, &ShudderHighHandle })
		{
			if (*Handle)
			{
				Player->PlayDynamicForceFeedback(0.f, 0.f, true, true, true, true, EDynamicForceFeedbackAction::Stop, *Handle);
				*Handle = 0;
			}
		}
	}
	if (UForestLink* Link = GetLink(this))
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnPlayer.RemoveAll(this);
		Link->OnModel.Remove(ModelHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AForestWalker::EnterRoom(const FVector& Origin, const FVector2D& Start, double YawDegrees, const FVector2D& HalfSize)
{
	bInRoom = true;
	RoomOrigin = Origin;
	RoomHalf = HalfSize / Forest::CellSize;
	X = Start.X / Forest::CellSize;
	Y = Start.Y / Forest::CellSize;
	Heading = FMath::DegreesToRadians(YawDegrees);
	bStuck = false;
	bAtWall = false;
	bHindered = false;
	bBumped = false;
	Trip = 0.0;
	Wade = 0.0;
	// Through the door.
	Shudder(1.0, 0.6);
	if (AController* MyController = GetController())
	{
		MyController->SetControlRotation(FRotator(0.0, YawDegrees, 0.0));
	}
	// The camera arrives settled, as at the start of a forest.
	CameraYaw = YawDegrees;
	CameraPitch = 0.0;
	CameraYawSpeed = 0.0;
	CameraPitchSpeed = 0.0;
	LastCameraX = X;
	LastCameraY = Y;
	SyncActor();
}

void AForestWalker::WalkRoom(APlayerController* Player, double DeltaSeconds)
{
	const double Yaw = Player ? FMath::DegreesToRadians(Player->GetControlRotation().Yaw) : Heading;
	Heading = Yaw;
	const double Forward = FMath::Clamp(AutoWalk.X, -1.0, 1.0) + Hands.Walk.X;
	const double Right = FMath::Clamp(AutoWalk.Y, -1.0, 1.0) + Hands.Walk.Y;
	double Dx = FMath::Cos(Yaw) * Forward - FMath::Sin(Yaw) * Right;
	double Dy = FMath::Sin(Yaw) * Forward + FMath::Cos(Yaw) * Right;
	const double Length = FMath::Sqrt(Dx * Dx + Dy * Dy);
	if (Length > UE_DOUBLE_SMALL_NUMBER)
	{
		// (a stick pushed part of the way walks slower; the keys always ask for all of it)
		const double Pace = RoomWalkSpeed / Forest::CellSize * DeltaSeconds / Length * FMath::Min(1.0, Length);
		// Four walls, and nothing else in the way.
		X = FMath::Clamp(X + Dx * Pace, -RoomHalf.X, RoomHalf.X);
		Y = FMath::Clamp(Y + Dy * Pace, -RoomHalf.Y, RoomHalf.Y);
	}
}

void AForestWalker::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	bInRoom = false;
	Trail.Reset();
	X = Snapshot.Player.X;
	Y = Snapshot.Player.Y;
	Heading = Snapshot.Player.H;
	bStuck = false;
	bAtWall = false;
	bHasTarget = false;
	bHasWorld = true;
	SincePose = 0.0;

	if (AController* MyController = GetController())
	{
		MyController->SetControlRotation(FRotator(0.0, FMath::RadiansToDegrees(Heading), 0.0));
	}
	SyncActor();

	// A new forest: the camera starts settled, facing where the body faces.
	CameraYaw = FMath::RadiansToDegrees(Heading);
	CameraPitch = 0.0;
	CameraYawSpeed = 0.0;
	CameraPitchSpeed = 0.0;
	StepPhase = 0.0;
	StepAmount = 0.0;
	LastCameraX = X;
	LastCameraY = Y;
	bHeld = false;
	bBracing = false;

	// Before the first walk: the menu, on the device, and then what Yasmine has to say. The forest waits meanwhile.
	UForestLink* Link = GetLink(this);
	const bool bMine = Link && Link->IsPlayer() && Link->IsLive();
	if (bHoldingServer)
	{
		// The connection came back while the device was still being read.
		if (bMine)
		{
			Link->SendHold(true);
		}
	}
	else if (bMine && !Link->IsBriefed() && !Snapshot.Over.bValid && Device)
	{
		Link->SetBriefed();
		OpenMenu(EForestMenu::Start);
	}
}

bool AForestWalker::Reading(APlayerController* Player, UForestLink* Link, float DeltaSeconds)
{
	const bool bConfirm = Hands.bConfirm;
	const bool bMenuKey = Hands.bMenu || bAutoMenu;
	bAutoMenu = false;

	if (Menu != EForestMenu::None)
	{
		const int32 Count = FMath::Max(1, MenuNow.Num());
		int32 Step = Hands.MenuStep;
		if (AutoPoint >= 0)
		{
			Step = FMath::Clamp(AutoPoint, 0, Count - 1) - MenuIndex;
			AutoPoint = -1;
		}
		if (Step != 0)
		{
			MenuIndex = (MenuIndex + Step + Count) % Count;
			MenuSaid.Reset();
			ShowMenu();
			AForestSound::Cue(this, EForestCue::MenuMove);
		}
		// Left and right change the value on the line the hand is on.
		const int32 Way = AutoNudge + Hands.MenuTurn;
		AutoNudge = 0;
		if (Way != 0)
		{
			TurnMenu(Way);
		}
		if (AutoChoose >= 0)
		{
			MenuIndex = FMath::Clamp(AutoChoose, 0, Count - 1);
			AutoChoose = -1;
			ChooseMenu();
		}
		else if (bConfirm)
		{
			ChooseMenu();
		}
		else if (bMenuKey || Hands.bBack)
		{
			BackMenu();
		}
	}
	else if (Device && Device->IsReading())
	{
		bool bTurn = bConfirm;
		SinceTurn += DeltaSeconds;
		if (AutoRead > 0.f && SinceTurn >= AutoRead)
		{
			bTurn = true;
		}
		if (bTurn)
		{
			SinceTurn = 0.0;
			Device->TurnPage();
			AForestSound::Cue(this, EForestCue::PageTurn);
		}
	}
	else if (bMenuKey && bHasWorld && Link && Link->IsPlayer() && Link->IsLive())
	{
		OpenMenu(EForestMenu::Pause);
	}

	const bool bBusy = Menu != EForestMenu::None || (Device && Device->IsReading());
	if (bHoldingServer && !bBusy)
	{
		bHoldingServer = false;
		if (Link && Link->IsPlayer() && Link->IsLive())
		{
			Link->SendHold(false);
		}
	}
	return bBusy;
}
void AForestWalker::FeelTrees(double DeltaSeconds)
{
	BraceRest = FMath::Max(0.0, BraceRest - DeltaSeconds);
	AForestTrees* Wood = FindTrees();
	// The tree right in front of the chest, if there is one.
	const FIntPoint Here(FMath::FloorToInt32(X), FMath::FloorToInt32(Y));
	FIntPoint Front = Here;
	bool bTree = false;
	for (const double Ahead : { 0.35, 0.6, 0.85 })
	{
		const FIntPoint Cell(FMath::FloorToInt32(X + FMath::Cos(Heading) * Ahead), FMath::FloorToInt32(Y + FMath::Sin(Heading) * Ahead));
		if (Cell != Here && Wood && Wood->IsTree(Cell))
		{
			Front = Cell;
			bTree = true;
			break;
		}
	}
	const bool bAgainst = bBumped && bTree;
	if (bBracing)
	{
		BraceFor += DeltaSeconds;
		// The hand comes away when the tree is no longer in front, a while after the walker stops leaning on it,
		// or when the body has something more urgent to do.
		if (!bTree || Front != BraceCell || (BraceFor > BraceSeconds.X && !bAgainst) || BraceFor > BraceSeconds.Y || Trip > 0.0)
		{
			bBracing = false;
			BraceRest = 1.2;
		}
	}
	else if (bAgainst && !bWasBumped && BraceRest <= 0.0 && Trip <= 0.0 && FMath::FRand() < BraceChance)
	{
		bBracing = true;
		BraceCell = Front;
		BraceFor = 0.0;
	}
	bWasBumped = bAgainst;
}

void AForestWalker::UpdateCamera(float DeltaSeconds)
{
	const AController* MyController = GetController();
	const FRotator Aim = MyController ? MyController->GetControlRotation() : FRotator::ZeroRotator;
	const double AimPitch = FRotator::NormalizeAxis(Aim.Pitch);

	// The body turns; the camera strapped to it follows on a spring, a little late, and overshoots a little.
	double Remaining = FMath::Min(static_cast<double>(DeltaSeconds), 0.1);
	while (Remaining > 1e-5)
	{
		const double Step = FMath::Min(Remaining, 1.0 / 120.0);
		Remaining -= Step;
		CameraYawSpeed += (FMath::FindDeltaAngleDegrees(CameraYaw, Aim.Yaw) * CameraStiffness - CameraYawSpeed * CameraDamping) * Step;
		CameraPitchSpeed += ((AimPitch - CameraPitch) * CameraStiffness - CameraPitchSpeed * CameraDamping) * Step;
		CameraYaw = FRotator::NormalizeAxis(CameraYaw + CameraYawSpeed * Step);
		CameraPitch += CameraPitchSpeed * Step;
	}

	// Steps: the phase advances with ground covered, so the bob always matches the pace.
	const double Walked = FMath::Sqrt(FMath::Square(X - LastCameraX) + FMath::Square(Y - LastCameraY));
	LastCameraX = X;
	LastCameraY = Y;
	const double Pace = DeltaSeconds > 1e-5 ? FMath::Clamp(Walked / DeltaSeconds / Forest::WalkSpeed, 0.0, 1.0) : 0.0;
	StepAmount += (Pace - StepAmount) * FMath::Clamp(static_cast<double>(DeltaSeconds) * 7.0, 0.0, 1.0);
	// One step is half a turn of the phase; a stride (two steps) is StrideCells long.
	StepPhase = FMath::Fmod(StepPhase + Walked / FMath::Max(0.1f, StrideCells) * UE_DOUBLE_TWO_PI, UE_DOUBLE_TWO_PI * 64.0);

	// What the player has set for themselves (the device's settings pages): how much the camera moves about, how
	// wide the lens is, and whether it has its grain and fringing.
	const FForestOptions& Set = Forest::Options();
	const double Unsteady = Unsteadiness * Set.Shake;
	const double Bob = BobScale * Set.Shake;
	if (!FMath::IsNearlyEqual(Camera->FieldOfView, Set.View, 0.01f))
	{
		Camera->SetFieldOfView(Set.View);
	}
	Camera->PostProcessSettings.SceneFringeIntensity = Set.bLens ? LensFringe : 0.f;
	Camera->PostProcessSettings.FilmGrainIntensity = Set.bLens ? LensGrain : 0.f;

	const double Time = GetWorld()->GetTimeSeconds();
	const double Swing = FMath::Sin(StepPhase) * StepAmount;              // left, right
	const double Thump = -FMath::Abs(FMath::Sin(StepPhase)) * StepAmount; // down on every footfall
	const double Breath = FMath::Sin(Time * 1.5);

	// Never quite still: breathing, a hand-held drift, and a tremor while held fast.
	double Yaw = CameraYaw + FMath::PerlinNoise1D(static_cast<float>(Time * 0.55)) * 0.7 * Unsteady;
	double Pitch = CameraPitch + MountPitch
		+ FMath::PerlinNoise1D(static_cast<float>(Time * 0.47 + 31.0)) * 0.6 * Unsteady
		+ Breath * 0.22 * Unsteady
		+ FMath::Cos(StepPhase * 2.0) * 0.55 * StepAmount * Bob;
	double Roll = Swing * 1.4 * Bob
		+ FMath::Clamp(-CameraYawSpeed * 0.012, -3.0, 3.0)
		+ FMath::PerlinNoise1D(static_cast<float>(Time * 0.4 + 77.0)) * 0.5 * Unsteady;
	if (bStuck)
	{
		Yaw += FMath::PerlinNoise1D(static_cast<float>(Time * 11.0)) * 0.5;
		Pitch += FMath::PerlinNoise1D(static_cast<float>(Time * 9.0 + 5.0)) * 0.4;
	}

	// A stumble: the body pitches forward and to one side, drops, and catches itself.
	const double Along = 1.0 - Trip;
	const double Lurch = Trip > 0.0 ? FMath::Sin(Along * UE_DOUBLE_PI) * FMath::Sqrt(FMath::Max(0.0, 1.0 - Along)) * 1.3 : 0.0;
	LurchNow = Lurch;
	// (a stumble still shows with the shake turned right down, only less)
	const double Thrown = FMath::Lerp(0.35, 1.0, static_cast<double>(Set.Shake));
	Pitch -= 11.0 * Lurch * Thrown;
	Roll += TripSide * 6.0 * Lurch * Thrown;

	const FRotator CameraRotation(FMath::Clamp(Pitch, -85.0, 85.0), Yaw, Roll);
	const FVector Sideways = FRotationMatrix(FRotator(0.0, CameraYaw, 0.0)).GetUnitAxis(EAxis::Y);
	// Wading, every step is heavier.
	const FVector Location = GetActorLocation()
		+ FVector(0.0, 0.0, CameraHeight + Thump * 4.5 * Bob * (1.0 + 0.7 * Wade) + Breath * 0.5 * Unsteady - 10.0 * Lurch)
		+ Sideways * (Swing * 2.4 * Bob * (1.0 + 0.4 * Wade));
	Camera->SetWorldLocationAndRotation(Location, CameraRotation);

	// In thin mist the beam shows as a shaft. In thick mist the same lamp would throw back a solid white ball
	// (it did), so the beam fades as the fog thickens and the lamp is left lighting only what it touches.
	if (!Edge.IsValid())
	{
		for (TActorIterator<AForestWall> It(GetWorld()); It; ++It)
		{
			Edge = *It;
			break;
		}
	}
	const bool bBeam = Edge.IsValid() && Edge->bVolumetricFog;
	const float Density = Edge.IsValid() ? Edge->GetFogDensity() : BeamFullDensity;
	Torch->SetVolumetricScatteringIntensity(bBeam ? BeamStrength * FMath::Min(1.f, BeamFullDensity / FMath::Max(Density, 0.01f)) : 0.f);

	UpdateWarp(DeltaSeconds);
	// The body faces where the walker means to go; the camera on it lags and overshoots.
	UpdateBody(Aim.Yaw, DeltaSeconds);
}

void AForestWalker::BuildBody()
{
	if (!bShowBody)
	{
		return;
	}
	BodyRoot = NewObject<USceneComponent>(this);
	BodyRoot->SetupAttachment(Root);
	BodyRoot->SetUsingAbsoluteLocation(true);
	BodyRoot->SetUsingAbsoluteRotation(true);
	BodyRoot->RegisterComponent();

	const auto Tint = [this](UMaterialInstanceDynamic* MID, const FName& Slot)
	{
		// One plain material for every slot; the slot's name says which cloth it is.
		FLinearColor Color = SuitColor;
		if (Slot == TEXT("CT_Shirt")) Color = ShirtColor;
		else if (Slot == TEXT("CT_Skin")) Color = SkinColor;
		else if (Slot == TEXT("CT_Tie")) Color = FLinearColor(0.012f, 0.012f, 0.014f);
		else if (Slot == TEXT("CT_Glove")) Color = SkinColor; // the hands are bare now; what is left of this slot is wrist
		else if (Slot == TEXT("CT_Shoe")) Color = FLinearColor(0.008f, 0.008f, 0.008f);
		else if (Slot == TEXT("CT_Hair")) Color = FLinearColor(0.012f, 0.01f, 0.008f);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetScalarParameterValue(TEXT("Glow"), 0.f);
	};
	const auto Make = [&](const TCHAR* Part, USceneComponent* Parent, const FVector& Place, bool bMirror) -> UStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Forest/Body/SM_Body_%s.SM_Body_%s"), Part, Part));
		if (!Mesh)
		{
			UE_LOG(LogForest, Warning, TEXT("Body part %s is missing"), Part);
		}
		UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetCanEverAffectNavigation(false);
		Piece->SetStaticMesh(Mesh);
		Piece->SetupAttachment(Parent);
		Piece->SetRelativeLocation(Place);
		// One arm, one thigh and one shin were modelled; the other side is their mirror.
		Piece->SetRelativeScale3D(FVector(1.0, bMirror ? -1.0 : 1.0, 1.0));
		Piece->RegisterComponent();
		const TArray<FName> Slots = Piece->GetMaterialSlotNames();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			if (UMaterialInstanceDynamic* MID = Piece->CreateDynamicMaterialInstance(Index))
			{
				Tint(MID, Slots[Index]);
			}
		}
		BodyParts.Add(Piece);
		return Piece;
	};
	// Measures of the model, cm: neck 153 up, shoulders 21.5 out and 145.5 up, elbow 30 below the shoulder,
	// hips 9.5 out and 93 up, knee 44 below the hip.
	// The head and the arms ride on the trunk, so they go with it when it turns and leans.
	UStaticMeshComponent* Chest = Make(TEXT("Torso"), BodyRoot, FVector::ZeroVector, false);
	UStaticMeshComponent* Head = Make(TEXT("Head"), Chest, FVector(0.0, 0.0, 153.0), false);
	UStaticMeshComponent* ArmRight = Make(TEXT("UpperArm"), Chest, FVector(0.0, 21.5, 145.5), false);
	UStaticMeshComponent* ArmLeft = Make(TEXT("UpperArm"), Chest, FVector(0.0, -21.5, 145.5), true);
	UStaticMeshComponent* ThighRight = Make(TEXT("Thigh"), BodyRoot, FVector(0.0, 9.5, 93.0), false);
	UStaticMeshComponent* ThighLeft = Make(TEXT("Thigh"), BodyRoot, FVector(0.0, -9.5, 93.0), true);
	Make(TEXT("Shin"), ThighRight, FVector(0.0, 0.0, -44.0), false);
	Make(TEXT("Shin"), ThighLeft, FVector(0.0, 0.0, -44.0), false);
	UStaticMeshComponent* ForeRight = Make(TEXT("Forearm"), ArmRight, FVector(0.8, 0.0, -30.0), false);
	UStaticMeshComponent* ForeLeft = Make(TEXT("Forearm"), ArmLeft, FVector(0.8, 0.0, -30.0), false);
	// The wrist is 31 below the elbow.
	Make(TEXT("Hand"), ForeRight, FVector(3.3, 0.0, -31.0), false);
	Make(TEXT("Hand"), ForeLeft, FVector(3.3, 0.0, -31.0), false);
	// His own head would fill the picture whenever he looked up. He does not see it; the light still does.
	Head->SetOwnerNoSee(true);
	Head->bCastHiddenShadow = true;
}

void AForestWalker::UpdateBody(double BodyYaw, float DeltaSeconds)
{
	if (!BodyRoot || BodyParts.Num() < 12)
	{
		return;
	}
	const FRotator Facing(0.0, BodyYaw, 0.0);
	BodyRoot->SetWorldLocationAndRotation(GetActorLocation() + Facing.RotateVector(BodyOffset), Facing);
	const double Time = GetWorld()->GetTimeSeconds();
	const double Delta = FMath::Min(static_cast<double>(DeltaSeconds), 0.1);

	// The same step that bobs the camera: one stride is a full turn of the phase, right leg first.
	const double Swing = FMath::Sin(StepPhase) * StepAmount;
	const double Through = FMath::Cos(StepPhase) * StepAmount;
	BodyParts[4]->SetRelativeRotation(FRotator(Gait.X * Swing, 0.0, 0.0));
	BodyParts[5]->SetRelativeRotation(FRotator(-Gait.X * Swing, 0.0, 0.0));
	// A knee bends while its leg is coming forward, and is straight when it lands.
	BodyParts[6]->SetRelativeRotation(FRotator(-Gait.Y * FMath::Max(0.0, Through), 0.0, 0.0));
	BodyParts[7]->SetRelativeRotation(FRotator(-Gait.Y * FMath::Max(0.0, -Through), 0.0, 0.0));

	const double Run = FMath::SmoothStep(0.35, 0.9, StepAmount);
	const double Flail = FMath::Clamp(LurchNow, 0.0, 1.0);

	// The trunk: the shoulders turn against the hips, it leans into a run, pitches with a stumble, and turns
	// its right shoulder toward a tree the hand is on. It turns about the hips, not about the ground.
	const FRotator Lean(-(1.0 + 2.0 * Run) - 4.0 * Flail - 4.0 * BraceWeight, TorsoTwist * Swing - 10.0 * BraceWeight, TripSide * 3.0 * Flail);
	const FVector Hips(0.0, 0.0, 93.0);
	BodyParts[0]->SetRelativeLocationAndRotation(Hips - Lean.RotateVector(Hips), Lean);

	// A hand on the tree: where the arm would have to be for the heel of the hand to lie on the bark.
	bool bSolved = false;
	if (bBracing && Trees.IsValid())
	{
		const double Radius = Trees->GetTrunkRadius(BraceCell);
		const FTransform Chest = BodyParts[0]->GetComponentTransform();
		const FVector Socket(0.0, 21.5, 145.5);
		const FVector Shoulder = Chest.TransformPosition(Socket);
		const FVector Foot = Forest::OnGround(BraceCell.X + 0.5, BraceCell.Y + 0.5);
		FVector Out = Shoulder - Foot;
		Out.Z = 0.0;
		const double Away = Out.Size();
		if (Radius > 4.0 && Away > Radius + 8.0 && Away - Radius <= BraceReach)
		{
			const FVector Normal = Out / Away; // out of the bark, toward the walker
			const FVector Wrist = FVector(Foot.X, Foot.Y, Shoulder.Z - 14.0) + Normal * (Radius + 3.0);
			const FVector Reach = Chest.InverseTransformPosition(Wrist) - Socket;
			const double Upper = 30.0;
			const double Fore = 31.2;
			const double Far = FMath::Clamp(Reach.Size(), 14.0, Upper + Fore - 0.4);
			const FVector Dir = Reach.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			const double CosAt = FMath::Clamp((Upper * Upper + Far * Far - Fore * Fore) / (2.0 * Upper * Far), -1.0, 1.0);
			// The elbow hangs down and out.
			FVector Pole(-0.25, 0.55, -1.0);
			Pole = (Pole - Dir * FVector::DotProduct(Pole, Dir)).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
			const FVector Humerus = Dir * CosAt + Pole * FMath::Sqrt(FMath::Max(0.0, 1.0 - CosAt * CosAt));
			const FVector Radial = (Dir * Far - Humerus * Upper).GetSafeNormal(UE_SMALL_NUMBER, Dir);
			const FVector Bend = (Radial - Humerus * FVector::DotProduct(Radial, Humerus)).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			// The arm's mesh hangs along -Z and bends toward +X.
			BraceUpper = FRotationMatrix::MakeFromZX(-Humerus, Bend).ToQuat();
			// (The two pieces already meet at a slight angle when the elbow reads zero.)
			BraceElbow = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Humerus, Radial), -1.0, 1.0))) - 4.0;
			// The hand: fingers up the trunk, flat to the bark.
			const FVector Fingers = (FVector::UpVector - Normal * 0.12).GetSafeNormal();
			BraceHand = FRotationMatrix::MakeFromZY(-Fingers, Normal).ToQuat();
			bSolved = true;
		}
		else if (BraceFor > 0.3)
		{
			// Out of reach: the thought is dropped.
			bBracing = false;
			BraceRest = 0.6;
		}
	}
	BraceWeight = FMath::FInterpTo(BraceWeight, bSolved ? 1.0 : 0.0, Delta, bSolved ? 9.0 : 6.0);

	// The arms. What each should be doing is worked out, and the arm is led to it on a spring.
	const double ArmSwing = FMath::Sin(StepPhase - 0.45) * StepAmount; // they trail the legs a little
	const double Hang = 8.0 + (ArmBend - 8.0) * Run;
	const double Breath = FMath::Sin(Time * 1.5);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const double Sign = Side == 0 ? 1.0 : -1.0; // right, left
		const double Forward = -Sign * ArmSwing;      // the right arm is back while the right leg is forward
		double Want[4] = {
			Gait.Z * Forward - 3.0 * Run + Breath * 0.8,
			4.0 + 3.0 * Run,
			6.0 + 14.0 * Run + 8.0 * Run * FMath::Max(0.0, Forward),
			Hang + 10.0 * Run * FMath::Max(0.0, Forward),
		};
		if (Flail > 0.0)
		{
			// Thrown forward and wide to catch the fall; wider on the side the body is going over to.
			const bool bFalling = TripSide * Sign > 0.0;
			const double Shake = FMath::Sin(Time * 23.0 + Side * 2.1) * 6.0;
			Want[0] += Flail * ((bFalling ? 62.0 : 38.0) + Shake);
			Want[1] += Flail * (bFalling ? 46.0 : 24.0);
			Want[2] *= 1.0 - Flail;
			Want[3] = FMath::Lerp(Want[3], 24.0, Flail);
		}
		double Left = Delta;
		while (Left > 1e-5)
		{
			const double Step = FMath::Min(Left, 1.0 / 120.0);
			Left -= Step;
			for (int32 K = 0; K < 4; ++K)
			{
				ArmSpeed[Side][K] += ((Want[K] - ArmPose[Side][K]) * ArmSpring.X - ArmSpeed[Side][K] * ArmSpring.Y) * Step;
				ArmPose[Side][K] += ArmSpeed[Side][K] * Step;
			}
		}
		// Turned in about its own length first, then swung forward, then lifted away from the body.
		FQuat Shoulder = FQuat(FRotator(0.0, 0.0, -Sign * ArmPose[Side][1])) * FQuat(FRotator(ArmPose[Side][0], 0.0, 0.0)) * FQuat(FRotator(0.0, -Sign * ArmPose[Side][2], 0.0));
		double Elbow = FMath::Clamp(ArmPose[Side][3], 0.0, 140.0);
		const FQuat Loose(FRotator(5.0 - 14.0 * Flail, 0.0, 0.0));
		const bool bHandOut = Side == 0 && BraceWeight > 0.001;
		if (bHandOut)
		{
			Shoulder = FQuat::Slerp(Shoulder, BraceUpper, BraceWeight);
			Elbow = FMath::Lerp(Elbow, BraceElbow, BraceWeight);
		}
		BodyParts[2 + Side]->SetRelativeRotation(Shoulder);
		BodyParts[8 + Side]->SetRelativeRotation(FRotator(Elbow, 0.0, 0.0));
		if (bHandOut)
		{
			const FQuat OnBark = BodyParts[8 + Side]->GetComponentQuat().Inverse() * BraceHand;
			BodyParts[10 + Side]->SetRelativeRotation(FQuat::Slerp(Loose, OnBark, BraceWeight));
		}
		else
		{
			BodyParts[10 + Side]->SetRelativeRotation(Loose);
		}
	}

	// The left arm is the one that carries the device: while it is held up, the arm on the screen is the device's own.
	const bool bLifted = Device && Device->GetRaise() > 0.02f;
	if (BodyParts[3]->IsVisible() == bLifted)
	{
		BodyParts[3]->SetVisibility(!bLifted);
		BodyParts[9]->SetVisibility(!bLifted);
		BodyParts[11]->SetVisibility(!bLifted);
	}
}
void AForestWalker::UpdateWarp(float DeltaSeconds)
{
	if (!WarpMID)
	{
		return;
	}
	if (!Door.IsValid())
	{
		for (TActorIterator<AForestDoor> It(GetWorld()); It; ++It)
		{
			if (!It->IsGhost())
			{
				Door = *It;
				break;
			}
		}
	}

	double Wanted = 0.0;
	// Beyond the door there is no door: the forest it stood in is over.
	const double Pull = Door.IsValid() && !bInRoom ? Door->GetPull() : 0.0;
	if (Pull > 0.0)
	{
		const FVector Heart = Door->GetHeart();
		const FVector Eye = Camera->GetComponentLocation();
		// The way to it, as the camera sees it: X ahead, Y to the right, Z up.
		const FVector Local = Camera->GetComponentRotation().UnrotateVector(Heart - Eye);

		const double Cells = FVector::Dist2D(Heart, Eye) / Forest::CellSize;
		const double Near = 1.0 - FMath::Clamp((Cells - WarpNearCells) / FMath::Max(0.1f, WarpFarCells - WarpNearCells), 0.0, 1.0);
		Wanted = FMath::Pow(Near, static_cast<double>(WarpCurve)) * Pull * WarpStrength * Forest::Options().Bend;

		double Aspect = 16.0 / 9.0;
		if (const APlayerController* Player = Cast<APlayerController>(GetController()))
		{
			int32 Width = 0;
			int32 Height = 0;
			Player->GetViewportSize(Width, Height);
			if (Width > 0 && Height > 0)
			{
				Aspect = static_cast<double>(Width) / Height;
			}
		}

		// Where it stands in the picture. Out of view, it sits just past the edge on its side, so half of the
		// bending shows there and turning that way brings it in.
		const double HalfWidth = FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * 0.5));
		const double Outside = 0.06;
		FVector2D Spot(Local.Y >= 0.0 ? 2.0 : -1.0, 0.5);
		if (Local.X > 1.0)
		{
			Spot.X = 0.5 + (Local.Y / Local.X) / (2.0 * HalfWidth);
			Spot.Y = 0.5 - (Local.Z / Local.X) / (2.0 * HalfWidth) * Aspect;
		}
		Spot.X = FMath::Clamp(Spot.X, -Outside, 1.0 + Outside);
		Spot.Y = FMath::Clamp(Spot.Y, 0.12, 0.88);
		WarpMID->SetVectorParameterValue(TEXT("Center"), FLinearColor(static_cast<float>(Spot.X), static_cast<float>(Spot.Y), 0.f, 0.f));
		WarpMID->SetScalarParameterValue(TEXT("Aspect"), static_cast<float>(Aspect));
	}

	Warp = FMath::FInterpTo(Warp, Wanted, static_cast<double>(DeltaSeconds), static_cast<double>(WarpEaseSpeed));
	WarpMID->SetScalarParameterValue(TEXT("Strength"), static_cast<float>(Warp));
}
double AForestWalker::PaceNow()
{
	// Water: how deep it stands where the body is.
	const double Depth = Forest::WaterLevel - Forest::GroundHeight(X, Y);
	Wade = FMath::Clamp((Depth - WadeFromCm) / FMath::Max(1.0, static_cast<double>(WadeFullCm - WadeFromCm)), 0.0, 1.0);
	double Share = FMath::Lerp(1.0, static_cast<double>(WadeSpeed), Wade);
	// A stumble: slowest at its start, back to full as it is recovered.
	if (Trip > 0.0)
	{
		Share *= FMath::Lerp(1.0, static_cast<double>(TripSpeed), Trip * Trip * (3.0 - 2.0 * Trip));
	}
	return Share;
}

void AForestWalker::FeelStones()
{
	if (!Ground.IsValid())
	{
		for (TActorIterator<AForestGround> It(GetWorld()); It; ++It)
		{
			Ground = *It;
			break;
		}
		if (!Ground.IsValid())
		{
			return;
		}
	}

	TSet<int64> Now;
	AForestGround::FStones Stones;
	const FIntPoint Here(FMath::FloorToInt32(X), FMath::FloorToInt32(Y));
	for (int32 OffY = -1; OffY <= 1; ++OffY)
	{
		for (int32 OffX = -1; OffX <= 1; ++OffX)
		{
			Stones.Reset();
			Ground->StonesIn(Here + FIntPoint(OffX, OffY), Stones);
			for (const FForestStone& Stone : Stones)
			{
				if (Stone.AcrossCm < TripMinCm)
				{
					continue;
				}
				const double Away = FMath::Sqrt(FMath::Square(X - Stone.X) + FMath::Square(Y - Stone.Y)) * Forest::CellSize;
				if (Away > Stone.AcrossCm * 0.5 + 12.0)
				{
					continue;
				}
				const int64 Key = (static_cast<int64>(FMath::RoundToInt32(Stone.X * 100.0)) << 32) ^ static_cast<uint32>(FMath::RoundToInt32(Stone.Y * 100.0));
				Now.Add(Key);
				// Only as it comes underfoot, not for as long as one stands on it.
				if (!Underfoot.Contains(Key) && TripRest <= 0.0 && FMath::FRand() < TripChance)
				{
					Trip = 1.0;
					TripSide = FMath::RandBool() ? 1.0 : -1.0;
					TripRest = TripRestSeconds;
					Shudder(0.9, 0.55);
					UE_LOG(LogForest, Log, TEXT("Tripped on a %.0f cm stone at (%.2f, %.2f)"), Stone.AcrossCm, Stone.X, Stone.Y);
				}
			}
		}
	}
	Underfoot = MoveTemp(Now);
}

void AForestWalker::DriveDevice(float DeltaSeconds)
{
	if (!Device)
	{
		return;
	}
	bool bRaise = bAutoRaise;
	double Notches = AutoTune * DeltaSeconds;
	// (While the menu is up, the wheel moves through it and the dial is left alone.)
	if (Menu == EForestMenu::None)
	{
		bRaise |= Hands.bRaise;
		Notches += Hands.Notches;
	}
	Device->Drive(bRaise, Notches, DeltaSeconds);
}

void AForestWalker::HandlePlayer(const FForestPlayerPose& Pose)
{
	FollowTarget = Pose;
	bHasTarget = true;
}

AForestTrees* AForestWalker::FindTrees()
{
	if (!Trees.IsValid())
	{
		for (TActorIterator<AForestTrees> It(GetWorld()); It; ++It)
		{
			Trees = *It;
			break;
		}
	}
	return Trees.Get();
}

void AForestWalker::SyncActor()
{
	// The server's world is flat; the ground it is drawn on is not. The body rides the ground.
	// (In the room beyond the door, X and Y are cells from the middle of its floor, and the floor is level.)
	SetActorLocation(bInRoom ? RoomOrigin + Forest::ToWorld(X, Y) : Forest::OnGround(X, Y));
}

bool AForestWalker::IsBlocked(const UForestLink& Link, double AtX, double AtY) const
{
	// The wall: you cannot step out of the space.
	if (!Link.GetSpace().Contains(AtX, AtY, WallMargin))
	{
		return true;
	}
	if (!Link.TreesBlock())
	{
		return false;
	}
	const FIntPoint Cell(FMath::FloorToInt32(AtX), FMath::FloorToInt32(AtY));
	// You can always leave the cell you are in, even if a tree has grown under your feet.
	if (Cell == FIntPoint(FMath::FloorToInt32(X), FMath::FloorToInt32(Y)))
	{
		return false;
	}
	return Trees.IsValid() && Trees->IsTree(Cell);
}

void AForestWalker::Look(APlayerController* Player, float DeltaSeconds)
{
	if (!Player)
	{
		return;
	}
	// (the mouse, the arrow keys and the pad's right stick, already in degrees: ReadHands)
	const double Turn = Hands.Look.X + AutoTurn * DeltaSeconds;

	FRotator View = Player->GetControlRotation();
	View.Yaw = FRotator::NormalizeAxis(View.Yaw + Turn);
	View.Pitch = FMath::Clamp(FRotator::NormalizeAxis(View.Pitch) + Hands.Look.Y, -80.0, 80.0);
	View.Roll = 0.0;
	Player->SetControlRotation(View);
}

void AForestWalker::Follow(double DeltaSeconds)
{
	if (!bHasTarget)
	{
		return;
	}
	const double Blend = FMath::Min(1.0, DeltaSeconds * 10.0);
	X += (FollowTarget.X - X) * Blend;
	Y += (FollowTarget.Y - Y) * Blend;
	Heading = FollowTarget.H;
	bStuck = FollowTarget.bBlocked || FollowTarget.bWall;
	bAtWall = FollowTarget.bWall;
	bBumped = FollowTarget.bBlocked;

	// A recorded heading snaps in steps of 45 degrees (it came from arrow keys): ease the camera after it.
	if (AController* MyController = GetController())
	{
		FRotator View = MyController->GetControlRotation();
		const double Wanted = FMath::RadiansToDegrees(Heading);
		View.Yaw = FRotator::NormalizeAxis(View.Yaw + FMath::FindDeltaAngleDegrees(View.Yaw, Wanted) * FMath::Min(1.0, DeltaSeconds * 4.0));
		View.Roll = 0.0;
		MyController->SetControlRotation(View);
	}
}

void AForestWalker::Walk(APlayerController* Player, UForestLink& Link, double DeltaSeconds)
{
	const FForestSpace& Space = Link.GetSpace();

	// The space does not move with you: when its wall closes past you, it pushes you back inside.
	if (Space.bValid && !Space.Contains(X, Y, WallMargin))
	{
		const double Theta = FMath::Atan2(Y - Space.Cy, X - Space.Cx);
		const double Radius = FMath::Max(0.0, Space.WallAt(Theta) - WallPushBack);
		X = Space.Cx + FMath::Cos(Theta) * Radius;
		Y = Space.Cy + FMath::Sin(Theta) * Radius;
	}

	// In first person the heading is where you look; it is the server's atan2(dy, dx) and UE's yaw at once.
	const double Yaw = Player ? FMath::DegreesToRadians(Player->GetControlRotation().Yaw) : Heading;
	Heading = Yaw;

	const double Forward = FMath::Clamp(AutoWalk.X, -1.0, 1.0) + Hands.Walk.X;
	const double Right = FMath::Clamp(AutoWalk.Y, -1.0, 1.0) + Hands.Walk.Y;

	double Dx = FMath::Cos(Yaw) * Forward - FMath::Sin(Yaw) * Right;
	double Dy = FMath::Sin(Yaw) * Forward + FMath::Cos(Yaw) * Right;
	const double Length = FMath::Sqrt(Dx * Dx + Dy * Dy);

	bStuck = false;
	bAtWall = false;
	bBumped = false;
	if (Length > UE_DOUBLE_SMALL_NUMBER)
	{
		FindTrees();
		Dx /= Length;
		Dy /= Length;
		// The keys ask for the whole pace; a stick pushed part of the way asks for part of it (never less than
		// PadSlowest: see there).
		const double Pace = Forest::WalkSpeed * PaceNow() * FMath::Min(1.0, Length);
		const double NextX = X + Dx * Pace * DeltaSeconds;
		const double NextY = Y + Dy * Pace * DeltaSeconds;
		bool bMoved = false;
		bool bMet = false;
		const double FromX = X;
		const double FromY = Y;
		// Each axis is tried on its own, so you slide along whatever is in the way.
		if (!FMath::IsNearlyZero(Dx, 1e-6))
		{
			if (!IsBlocked(Link, NextX, Y))
			{
				X = NextX;
				bMoved = true;
			}
			else
			{
				bMet = true;
				bBumped = bBumped || FMath::Abs(Dx) > 0.3;
			}
		}
		if (!FMath::IsNearlyZero(Dy, 1e-6))
		{
			if (!IsBlocked(Link, X, NextY))
			{
				Y = NextY;
				bMoved = true;
			}
			else
			{
				bMet = true;
				bBumped = bBumped || FMath::Abs(Dy) > 0.3;
			}
		}
		if (bMoved)
		{
			FeelStones();
		}
		// Trying to walk and getting nowhere. In first person nobody is ever stopped dead: there is always a little
		// slip sideways along the trunk, so "nothing moved" almost never happens (in thirteen recorded walks the
		// longest was 0.8 s, and the server's pushing and rescuing, which need a second or more, never happened).
		// So it is judged by ground made against ground meant over the last third of a second: with something in
		// the way and less than HinderedShare of it made, the walker is being held.
		const double Keep = FMath::Exp(-DeltaSeconds / 0.35);
		WantWalk = WantWalk * Keep + Pace * DeltaSeconds;
		GotWalk = GotWalk * Keep + FMath::Sqrt(FMath::Square(X - FromX) + FMath::Square(Y - FromY));
		// (Once held, a little more ground is needed to count as free again: no flicker at the threshold.)
		bHindered = bMet && WantWalk > 0.3 && GotWalk < WantWalk * (bHindered ? HinderedShare + 0.2 : HinderedShare);
		bStuck = !bMoved || bHindered;
		// It is the wall, not trees.
		bAtWall = bStuck && Space.bValid && !Space.Contains(NextX, NextY, WallMargin);
	}
	else
	{
		WantWalk = 0.0;
		GotWalk = 0.0;
		bHindered = false;
	}
	Trip = FMath::Max(0.0, Trip - DeltaSeconds / FMath::Max(0.1f, TripSeconds));
	TripRest = FMath::Max(0.0, TripRest - DeltaSeconds);

	SincePose += DeltaSeconds;
	if (SincePose >= PoseInterval)
	{
		SincePose = 0.0;
		Link.SendPose(X, Y, Heading, bStuck && !bAtWall, bAtWall);
	}
}

void AForestWalker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UForestLink* Link = GetLink(this);
	// What the hands ask for, from the keys, the mouse or a pad; and what the pad says back to them.
	ReadHands(Cast<APlayerController>(GetController()), DeltaSeconds);
	UpdateShudder(Cast<APlayerController>(GetController()), DeltaSeconds);
	// Something on the device is to be read first: the feet wait for it.
	const bool bReading = Reading(Cast<APlayerController>(GetController()), Link, DeltaSeconds);
	if (bInRoom)
	{
		APlayerController* RoomPlayer = Cast<APlayerController>(GetController());
		Look(RoomPlayer, DeltaSeconds);
		bBracing = false;
		if (!bHeld && !bReading)
		{
			WalkRoom(RoomPlayer, FMath::Min(0.1, static_cast<double>(DeltaSeconds)));
		}
		// The walk is over and the server ignores poses. R (Y on a pad) still asks for a new forest.
		if (Link && Link->IsPlayer() && Link->IsLive() && Hands.bAgain)
		{
			Link->SendReset();
		}
		SyncActor();
		UpdateCamera(DeltaSeconds);
		DriveDevice(DeltaSeconds);
		return;
	}
	if (!Link || !bHasWorld)
	{
		UpdateCamera(DeltaSeconds);
		DriveDevice(DeltaSeconds);
		return;
	}

	APlayerController* Player = Cast<APlayerController>(GetController());
	const double Step = FMath::Min(0.1, static_cast<double>(DeltaSeconds));
	const bool bWalking = Link->IsPlayer() && Link->IsLive();

	if (Link->IsOver())
	{
		// The walk has ended: the server ignores poses now. R asks for a new forest.
		bStuck = false;
		bAtWall = false;
		Look(Player, DeltaSeconds);
		if (bWalking && Hands.bAgain)
		{
			Link->SendReset();
		}
	}
	else if (bWalking)
	{
		Look(Player, DeltaSeconds);
		bBumped = false;
		if (Link->IsConnected() && !bReading)
		{
			Walk(Player, *Link, Step);
		}
	}
	else
	{
		Follow(Step);
	}
	FeelTrees(Step);

	// Where they have been: half a cell at a time.
	if (Trail.Num() == 0 || FVector2D::DistSquared(Trail.Last(), FVector2D(X, Y)) > 0.25)
	{
		if (Trail.Num() < 12000)
		{
			Trail.Add(FVector2D(X, Y));
		}
	}

	SyncActor();
	UpdateCamera(DeltaSeconds);
	DriveDevice(DeltaSeconds);
}
