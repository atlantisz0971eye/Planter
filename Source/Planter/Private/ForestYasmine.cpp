#include "ForestYasmine.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "ForestTypes.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

// Everything in this unnamed namespace is the figure of web/human.js, in its own units (the figure is 15 high,
// x to her left and right, y up, z the way she faces) and with its own numbers.
namespace
{
	constexpr double FigureHeight = 15.0;

	enum EJoint
	{
		Pelvis, Chest, Neck, Head,
		HipL, KneeL, AnkleL, FootL, ShoulderL, ElbowL, WristL, HandL,
		HipR, KneeR, AnkleR, FootR, ShoulderR, ElbowR, WristR, HandR,
		NumJoints
	};

	struct FBoneDef
	{
		int32 From;
		int32 To;
		float RadiusFrom;
		float RadiusTo;
	};

	struct FZoneDef
	{
		float Share;
		TArray<FBoneDef> Bones;
	};

	/** The zones of the body, core first: the share of the rooms each takes, and its bones. (The original has three
	 *  pairs of arms, the second and third budding only when more people stand before her; at rest they lie on the first.) */
	const TArray<FZoneDef>& Zones()
	{
		static const TArray<FZoneDef> All = {
			{ 0.24f, { { Pelvis, Chest, 0.08f, 0.085f } } },
			{ 0.07f, { { Neck, Head, 0.055f, 0.065f } } },
			{ 0.02f, { { Chest, Neck, 0.03f, 0.028f } } },
			{ 0.03f, { { ShoulderL, ShoulderR, 0.03f, 0.03f } } },
			{ 0.03f, { { HipL, HipR, 0.035f, 0.035f } } },
			{ 0.13f, { { HipL, KneeL, 0.045f, 0.035f }, { HipR, KneeR, 0.045f, 0.035f } } },
			{ 0.14f, { { ShoulderL, ElbowL, 0.03f, 0.025f }, { ShoulderR, ElbowR, 0.03f, 0.025f }, { ShoulderL, ElbowL, 0.03f, 0.025f }, { ShoulderR, ElbowR, 0.03f, 0.025f }, { ShoulderL, ElbowL, 0.03f, 0.025f }, { ShoulderR, ElbowR, 0.03f, 0.025f } } },
			{ 0.10f, { { KneeL, AnkleL, 0.035f, 0.025f }, { KneeR, AnkleR, 0.035f, 0.025f } } },
			{ 0.12f, { { ElbowL, WristL, 0.025f, 0.018f }, { ElbowR, WristR, 0.025f, 0.018f }, { ElbowL, WristL, 0.025f, 0.018f }, { ElbowR, WristR, 0.025f, 0.018f }, { ElbowL, WristL, 0.025f, 0.018f }, { ElbowR, WristR, 0.025f, 0.018f } } },
			{ 0.05f, { { AnkleL, FootL, 0.025f, 0.02f }, { AnkleR, FootR, 0.025f, 0.02f } } },
			{ 0.07f, { { WristL, HandL, 0.02f, 0.018f }, { WristR, HandR, 0.02f, 0.018f }, { WristL, HandL, 0.02f, 0.018f }, { WristR, HandR, 0.02f, 0.018f }, { WristL, HandL, 0.02f, 0.018f }, { WristR, HandR, 0.02f, 0.018f } } },
		};
		return All;
	}

	double FigureHash(int32 I)
	{
		uint32 X = static_cast<uint32>(I + 1) * 2654435761u;
		X ^= X >> 15;
		X *= 2246822519u;
		X ^= X >> 13;
		return X / 4294967296.0;
	}

	/** The joints of the standing figure: the legs still, the arms swaying slowly at rest (Phase in radians). */
	void Skeleton(double Phase, double Vigor, FVector Joints[NumJoints])
	{
		const double S = FigureHeight;
		const double Lean = 0.04;
		Joints[Pelvis] = FVector(0.0, 0.52 * S, 0.0);
		Joints[Chest] = FVector(0.0, Joints[Pelvis].Y + 0.2 * S * FMath::Cos(Lean), 0.2 * S * FMath::Sin(Lean));
		Joints[Neck] = FVector(0.0, Joints[Chest].Y + 0.09 * S * FMath::Cos(Lean), Joints[Chest].Z + 0.09 * S * FMath::Sin(Lean));
		Joints[Head] = FVector(0.0, Joints[Neck].Y + 0.085 * S, Joints[Neck].Z + 0.02 * S);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const double X = Side == 0 ? -1.0 : 1.0;
			const int32 Leg = Side == 0 ? HipL : HipR;
			const double Bend = 0.05;
			const FVector Hip(X * 0.055 * S, Joints[Pelvis].Y - 0.01 * S, 0.0);
			const FVector Knee(X * 0.062 * S, Hip.Y - 0.24 * S * FMath::Cos(Bend), 0.24 * S * FMath::Sin(Bend));
			const FVector Ankle(X * 0.07 * S, Knee.Y - 0.24 * S * FMath::Cos(Bend * 0.5), Knee.Z - 0.24 * S * FMath::Sin(Bend * 0.5) * 0.5);
			Joints[Leg] = Hip;
			Joints[Leg + 1] = Knee;
			Joints[Leg + 2] = Ankle;
			Joints[Leg + 3] = FVector(X * 0.075 * S, Ankle.Y - 0.02 * S, Ankle.Z + 0.06 * S);

			const FVector Upper = FVector(X * 0.22, -1.0, 0.05 + 0.05 * Vigor * FMath::Sin(Phase + X)).GetSafeNormal();
			const FVector Fore = FVector(X * 0.12, -1.0, 0.35 + 0.18 * Vigor * FMath::Sin(Phase * 1.3 + X)).GetSafeNormal();
			const FVector Shoulder(X * 0.115 * S, Joints[Chest].Y - 0.02 * S, Joints[Chest].Z);
			const FVector Elbow = Shoulder + Upper * (0.17 * S);
			const FVector Wrist = Elbow + Fore * (0.15 * S);
			Joints[Leg + 4] = Shoulder;
			Joints[Leg + 5] = Elbow;
			Joints[Leg + 6] = Wrist;
			Joints[Leg + 7] = Wrist + Fore * (0.05 * S);
		}
		// the feet are on the ground
		const double Lift = -FMath::Min(Joints[FootL].Y, Joints[FootR].Y);
		for (int32 J = 0; J < NumJoints; ++J)
		{
			Joints[J].Y += Lift;
		}
	}

	/** A smooth wander for one room: each coordinate a sum of two slow sines (periods of 8 to 40 seconds). */
	FVector Wander(int32 Seed, double T)
	{
		FVector Offset;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double W1 = 0.16 + 0.55 * FigureHash(Seed * 3 + Axis);
			const double W2 = 0.2 + 0.7 * FigureHash(Seed * 5 + Axis + 11);
			const double P1 = 6.283 * FigureHash(Seed * 7 + Axis);
			const double P2 = 6.283 * FigureHash(Seed * 11 + Axis + 3);
			Offset[Axis] = 0.6 * FMath::Sin(W1 * T + P1) + 0.4 * FMath::Sin(W2 * T + P2);
		}
		return Offset;
	}

	/** From the figure's own axes (x side, y up, z ahead) to Unreal's (X ahead, Y side, Z up). */
	FVector ToUnreal(const FVector& P)
	{
		return FVector(P.Z, P.X, P.Y);
	}
}

AForestYasmine::AForestYasmine()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	Rooms = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rooms"));
	Rooms->SetupAttachment(Root);
	Rooms->SetStaticMesh(Sphere.Object);
	Rooms->SetNumCustomDataFloats(2);
	Rooms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Rooms->SetCanEverAffectNavigation(false);

	Eye = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Eye"));
	Eye->SetupAttachment(Root);
	Eye->SetStaticMesh(Sphere.Object);
	Eye->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Eye->SetCanEverAffectNavigation(false);

	FleshMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_YasmineFlesh.M_YasmineFlesh")));
	EyeMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_YasmineEye.M_YasmineEye")));
}

void AForestYasmine::Lay(int32 Count)
{
	// The places, in the order a body fills out: any first few are spread over all of it, the rest thicken it.
	Spots.Reset();
	const TArray<FZoneDef>& All = Zones();
	for (int32 Z = 0; Z < All.Num(); ++Z)
	{
		const TArray<FBoneDef>& Bones = All[Z].Bones;
		const int32 Here = FMath::Max(Bones.Num(), FMath::RoundToInt32(All[Z].Share * Count));
		const int32 PerBone = FMath::CeilToInt32(static_cast<double>(Here) / Bones.Num());
		for (int32 I = 0; I < Here; ++I)
		{
			const int32 B = I % Bones.Num();
			const int32 J = I / Bones.Num();
			FSpot Spot;
			Spot.From = Bones[B].From;
			Spot.To = Bones[B].To;
			Spot.RadiusFrom = Bones[B].RadiusFrom;
			Spot.RadiusTo = Bones[B].RadiusTo;
			Spot.Along = static_cast<float>(FMath::Frac(J * 0.6180339887 + 0.5 + 0.17 * B));
			Spot.Around = static_cast<float>(J * 2.399963 + B * 1.7);
			Spot.Out = static_cast<float>(0.35 + 0.65 * FMath::Sqrt(FigureHash(Z * 1000 + I)));
			Spot.Order = (J + 0.5) / PerBone + Z * 1e-3;
			Spots.Add(Spot);
		}
	}
	Spots.StableSort([](const FSpot& A, const FSpot& B) { return A.Order < B.Order; });
	Spots.SetNum(FMath::Min(Spots.Num(), Count));

	// A room is bigger the stronger its concept; here nothing says which is which, so each has its own, fixed.
	Sizes.SetNum(Spots.Num());
	Rooms->ClearInstances();
	TArray<FTransform> Hidden;
	Hidden.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Spots.Num());
	Rooms->AddInstances(Hidden, false, false);
	for (int32 I = 0; I < Spots.Num(); ++I)
	{
		const float Strength = static_cast<float>(0.25 + 0.6 * FigureHash(I * 17 + 5));
		Sizes[I] = (0.55f + Strength) * RoomScale;
		Rooms->SetCustomDataValue(I, 0, static_cast<float>(FigureHash(I * 29 + 3)), false);
		Rooms->SetCustomDataValue(I, 1, Strength, false);
	}
	Rooms->MarkRenderStateDirty();
}

void AForestYasmine::Arrive(int32 Concepts)
{
	if (UMaterialInterface* Material = FleshMaterial.LoadSynchronous())
	{
		Rooms->SetMaterial(0, Material);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Yasmine's flesh material %s is missing"), *FleshMaterial.ToString());
	}
	if (UMaterialInterface* Material = EyeMaterial.LoadSynchronous())
	{
		Eye->SetMaterial(0, Material);
	}
	Lay(FMath::Clamp(40 + FMath::RoundToInt32(RoomsPerConcept * Concepts), RoomRange.X, RoomRange.Y));
	Since = 0.0;
	bHere = true;
	UE_LOG(LogForest, Log, TEXT("Yasmine stands in the room: %d concepts, %d rooms"), Concepts, Spots.Num());
}

void AForestYasmine::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bHere || Spots.Num() == 0)
	{
		return;
	}
	const double Step = FMath::Min(static_cast<double>(DeltaSeconds), 0.1);
	Clock += Step;
	Since += Step;
	Phase += Step * 0.9; // the slow sway of arms at rest

	// She faces whoever is there.
	FVector ViewLocation = GetActorLocation() + FVector(100.0, 0.0, 150.0);
	if (const APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0))
	{
		FRotator ViewRotation;
		Player->GetPlayerViewPoint(ViewLocation, ViewRotation);
		const FVector Toward = ViewLocation - GetActorLocation();
		if (!Toward.IsNearlyZero(1.0))
		{
			const FRotator Wanted(0.0, FMath::RadiansToDegrees(FMath::Atan2(Toward.Y, Toward.X)), 0.0);
			SetActorRotation(FMath::RInterpTo(GetActorRotation(), Wanted, DeltaSeconds, TurnSpeed));
		}
	}

	FVector Joints[NumJoints];
	Skeleton(Phase, 1.0, Joints);
	const double Unit = HeightCm / FigureHeight;
	const double Sigma = Drift * FigureHeight;

	TArray<FTransform> Transforms;
	Transforms.SetNumUninitialized(Spots.Num());
	double Top = 0.0;
	for (int32 I = 0; I < Spots.Num(); ++I)
	{
		const FSpot& Spot = Spots[I];
		const FVector A = Joints[Spot.From];
		const FVector B = Joints[Spot.To];
		const FVector Axis = (B - A).GetSafeNormal();
		// any two directions across the bone
		const FVector Pick = FMath::Abs(Axis.Z) > 0.9 ? FVector(1.0, 0.0, 0.0) : FVector(0.0, 0.0, 1.0);
		const FVector U = FVector::CrossProduct(Axis, Pick).GetSafeNormal();
		const FVector V = FVector::CrossProduct(Axis, U);
		const double Radius = (Spot.RadiusFrom + (Spot.RadiusTo - Spot.RadiusFrom) * Spot.Along) * FigureHeight * Spot.Out;
		FVector Place = A + (B - A) * Spot.Along + U * (FMath::Cos(Spot.Around) * Radius) + V * (FMath::Sin(Spot.Around) * Radius);
		Place += Wander(I + 1, Clock) * Sigma;
		Top = FMath::Max(Top, Place.Y);

		// She gathers room by room, the core first: each swells from nothing in its turn.
		const double Turn = static_cast<double>(I) / Spots.Num() * GatherSeconds * 0.7;
		double Grown = FMath::Clamp((Since - Turn) / (GatherSeconds * 0.3), 0.0, 1.0);
		Grown = Grown * Grown * (3.0 - 2.0 * Grown);
		// and breathes
		const double Breath = 1.0 + 0.03 * FMath::Sin(Clock * 0.95 + I * 0.7);
		const double Size = Sizes[I] * Unit / 50.0 * Grown * Breath; // the engine's sphere is 50 cm in radius
		Transforms[I] = FTransform(FQuat::Identity, ToUnreal(Place) * Unit, FVector(Size, Size, Size * 0.85));
	}
	Rooms->BatchUpdateInstancesTransforms(0, Transforms, false, true, false);

	// The eye rides above her head and looks at whoever is there.
	const double Opened = FMath::Clamp((Since - GatherSeconds * 0.8) / 2.0, 0.0, 1.0);
	const FVector EyePlace(Joints[Head].Z * Unit, 0.0, (Top + 1.9) * Unit + 2.0 * FMath::Sin(Clock * 0.6));
	Eye->SetRelativeLocation(EyePlace);
	Eye->SetRelativeScale3D(FVector(1.05 * Unit / 50.0 * Opened));
	const FVector Gaze = ViewLocation - Eye->GetComponentLocation();
	if (!Gaze.IsNearlyZero(1.0))
	{
		Eye->SetWorldRotation(FMath::RInterpTo(Eye->GetComponentRotation(), Gaze.Rotation(), DeltaSeconds, 4.f));
	}
}
