#include "ForestWall.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "ForestLink.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr int32 WallSection = 0;
	constexpr int32 GroundSection = 1;
	/** Points around the wall. Twice the server's 64 samples, like the 2D client. */
	constexpr int32 Steps = 128;
}

AForestWall::AForestWall()
{
	PrimaryActorTick.bCanEverTick = true;

	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
	// The walker checks the wall with FForestSpace::Contains, exactly like the server.
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetCastShadow(false);

	WallMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestWall.M_ForestWall")));
	GroundMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestGround.M_ForestGround")));
}

void AForestWall::BeginPlay()
{
	Super::BeginPlay();

	if (UMaterialInterface* Material = WallMaterial.LoadSynchronous())
	{
		WallMID = UMaterialInstanceDynamic::Create(Material, this);
		WallMID->SetScalarParameterValue(TEXT("Opacity"), WallOpacity);
		WallMID->SetVectorParameterValue(TEXT("Color"), CalmColor * WallBrightness);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Wall material %s is missing"), *WallMaterial.ToString());
	}
	if (UMaterialInterface* Material = GroundMaterial.LoadSynchronous())
	{
		GroundMID = UMaterialInstanceDynamic::Create(Material, this);
		GroundMID->SetVectorParameterValue(TEXT("Tint"), GroundTint);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Ground material %s is missing"), *GroundMaterial.ToString());
	}

	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.AddUObject(this, &AForestWall::HandleSnapshot);
		Link->OnSpace.AddUObject(this, &AForestWall::HandleSpace);
	}
}

void AForestWall::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnSpace.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AForestWall::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	// A new forest: jump straight to its wall instead of easing from the old one.
	Shown.Reset();
	HandleSpace(Snapshot.Space);
}

void AForestWall::HandleSpace(const FForestSpace& InSpace)
{
	Space = InSpace;
	if (!Space.bValid)
	{
		Mesh->SetVisibility(false);
		return;
	}
	Mesh->SetVisibility(true);

	if (Shown.Num() != Space.R.Num())
	{
		Shown = Space.R;
		Rebuild();
	}
	bMoving = true;

	// Red as the space nears collapse.
	const float Tight = static_cast<float>(FMath::Clamp((Space.REq - Space.Min) / 10.0, 0.0, 1.0));
	if (WallMID)
	{
		WallMID->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(CollapseColor, CalmColor, Tight) * WallBrightness);
	}
}

void AForestWall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateFog(DeltaSeconds);

	// The ground never moves; only the debug wall follows the shape.
	if (!bShowWall || !bMoving || !Space.bValid || Shown.Num() != Space.R.Num())
	{
		return;
	}

	const double Blend = FMath::Clamp(static_cast<double>(DeltaSeconds) * EaseSpeed, 0.0, 1.0);
	double Largest = 0.0;
	for (int32 I = 0; I < Shown.Num(); ++I)
	{
		Shown[I] += (Space.R[I] - Shown[I]) * Blend;
		Largest = FMath::Max(Largest, FMath::Abs(Space.R[I] - Shown[I]));
	}
	if (Largest < 0.002)
	{
		Shown = Space.R;
		bMoving = false;
	}
	Rebuild();
}

void AForestWall::UpdateFog(float DeltaSeconds)
{
	if (!Fog)
	{
		for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
		{
			Fog = It->GetComponent();
			break;
		}
		if (!Fog)
		{
			return;
		}
		// Even fog from the ground up: the default falloff leaves almost none at eye height.
		Fog->SetFogHeightFalloff(0.001f);
		Fog->SetStartDistance(0.f);
		Fog->SetFogMaxOpacity(1.f);
		// Volumetric: the lamp's beam and the trunks' shadows show in the mist. Density still comes from the
		// height fog, so the sight rule above holds; only where the fog's own light comes from changes.
		Fog->SetVolumetricFog(bVolumetricFog);
		Fog->SetVolumetricFogDistance(VolumetricDistanceCells * Forest::CellSize);
		Fog->SetVolumetricFogScatteringDistribution(0.3f);
		Fog->SetVolumetricFogExtinctionScale(1.f);
	}

	double SightCells = FogMaxSightCells;
	double Tight = 1.0;
	if (Space.bValid)
	{
		FVector Location = FVector::ZeroVector;
		if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			Location = Pawn->GetActorLocation();
		}
		const double Px = Location.X / Forest::CellSize;
		const double Py = Location.Y / Forest::CellSize;
		const double Dx = Px - Space.Cx;
		const double Dy = Py - Space.Cy;

		// How far the walker is from the edge: straight outward, or to the nearest stretch of it, whichever is less.
		EdgeDistance = Space.WallAt(FMath::Atan2(Dy, Dx)) - FMath::Sqrt(Dx * Dx + Dy * Dy);
		if (EdgeDistance > 0.0)
		{
			const int32 N = Space.R.Num();
			for (int32 I = 0; I < N; ++I)
			{
				const double Theta = static_cast<double>(I) / N * UE_DOUBLE_TWO_PI;
				const double Wx = Space.Cx + FMath::Cos(Theta) * Space.R[I] - Px;
				const double Wy = Space.Cy + FMath::Sin(Theta) * Space.R[I] - Py;
				EdgeDistance = FMath::Min(EdgeDistance, FMath::Sqrt(Wx * Wx + Wy * Wy));
			}
		}

		Tight = FMath::Clamp((Space.REq - Space.Min) / 10.0, 0.0, 1.0);

		// The server stops the walker 0.3 cells inside the edge: sight reaches zero exactly there.
		SightCells = FogSightShare * FMath::Max(0.0, EdgeDistance - 0.3);
		SightCells *= 1.0 - FogPressure * FMath::Clamp(Space.Pressure, 0.0, 1.0);
		SightCells *= 1.0 - FogCollapse * FMath::Square(1.0 - Tight);
	}
	SightCells = FMath::Clamp(SightCells, static_cast<double>(FogMinSightCells), static_cast<double>(FogMaxSightCells));

	// Height fog thins light by exp(-density * 0.001 * cm). Things are gone at about three such lengths,
	// so density = 3000 / (sight in cm).
	const double Wanted = 3000.0 / (SightCells * Forest::CellSize);

	if (!bFogStarted)
	{
		bFogStarted = true;
		ShownDensity = Wanted;
	}
	ShownDensity += (Wanted - ShownDensity) * FMath::Clamp(static_cast<double>(DeltaSeconds) * FogEaseSpeed, 0.0, 1.0);

	Fog->SetFogDensity(static_cast<float>(ShownDensity));
	const FLinearColor FogColor = FMath::Lerp(FogColorCollapse, FogColorCalm, static_cast<float>(Tight));
	Fog->SetFogInscatteringColor(FogColor);
	if (bVolumetricFog)
	{
		// Volumetric fog has no colour of its own, only light it scatters or emits. Emission is per length of
		// fog, so it must rise with the density or thick fog would come out darker instead of the same grey.
		Fog->SetVolumetricFogEmissive(FogColor * static_cast<float>(ShownDensity * FogGlow));
	}
}

double AForestWall::ShownRadius(double Theta) const
{
	const int32 N = Shown.Num();
	const double U = Theta / UE_DOUBLE_TWO_PI * N;
	const int32 Floor = FMath::FloorToInt32(U);
	const double F = U - Floor;
	return Shown[((Floor % N) + N) % N] * (1.0 - F) + Shown[(((Floor + 1) % N) + N) % N] * F;
}

void AForestWall::Rebuild()
{
	if (Shown.Num() == 0)
	{
		return;
	}

	const double Height = WallHeightCells * Forest::CellSize;
	const FVector Centre = Forest::ToWorld(Space.Cx, Space.Cy);

	TArray<FVector> WallVerts;
	TArray<FVector> WallNormals;
	TArray<FVector2D> WallUVs;
	TArray<FVector> GroundVerts;
	TArray<FVector> GroundNormals;
	TArray<FVector2D> GroundUVs;
	WallVerts.Reserve((Steps + 1) * 2);
	WallNormals.Reserve((Steps + 1) * 2);
	WallUVs.Reserve((Steps + 1) * 2);
	GroundVerts.Reserve(Steps + 2);
	GroundNormals.Reserve(Steps + 2);
	GroundUVs.Reserve(Steps + 2);

	GroundVerts.Add(Centre);
	GroundNormals.Add(FVector::UpVector);
	GroundUVs.Add(FVector2D(Space.Cx, Space.Cy));

	// One extra column closes the ring without sharing UVs across the seam.
	for (int32 I = 0; I <= Steps; ++I)
	{
		const double Theta = static_cast<double>(I % Steps) / Steps * UE_DOUBLE_TWO_PI;
		const double Radius = ShownRadius(Theta);
		const FVector Dir(FMath::Cos(Theta), FMath::Sin(Theta), 0.0);
		const FVector Foot = Centre + Dir * (Radius * Forest::CellSize);

		WallVerts.Add(Foot);
		WallVerts.Add(Foot + FVector(0.0, 0.0, Height));
		WallNormals.Add(-Dir);
		WallNormals.Add(-Dir);
		const double U = static_cast<double>(I) / Steps * 32.0;
		WallUVs.Add(FVector2D(U, 1.0));
		WallUVs.Add(FVector2D(U, 0.0));

		// The ground does not stop at the edge: the forest is meant to feel endless.
		const FVector Far = Centre + Dir * (GroundRadiusCells * Forest::CellSize);
		GroundVerts.Add(Far);
		GroundNormals.Add(FVector::UpVector);
		GroundUVs.Add(FVector2D(Far.X, Far.Y) / Forest::CellSize);
	}

	const TArray<FLinearColor> NoColors;
	const TArray<FProcMeshTangent> NoTangents;

	if (!bSectionsCreated)
	{
		TArray<int32> WallTris;
		TArray<int32> GroundTris;
		WallTris.Reserve(Steps * 6);
		GroundTris.Reserve(Steps * 3);
		for (int32 I = 0; I < Steps; ++I)
		{
			const int32 A = I * 2;
			// Both materials are two-sided, so winding only has to be consistent.
			WallTris.Append({ A, A + 1, A + 2, A + 2, A + 1, A + 3 });
			GroundTris.Append({ 0, I + 2, I + 1 });
		}
		Mesh->CreateMeshSection_LinearColor(WallSection, WallVerts, WallTris, WallNormals, WallUVs, NoColors, NoTangents, false);
		Mesh->CreateMeshSection_LinearColor(GroundSection, GroundVerts, GroundTris, GroundNormals, GroundUVs, NoColors, NoTangents, false);
		if (WallMID)
		{
			Mesh->SetMaterial(WallSection, WallMID);
		}
		if (GroundMID)
		{
			Mesh->SetMaterial(GroundSection, GroundMID);
		}
		Mesh->SetMeshSectionVisible(WallSection, bShowWall);
		bSectionsCreated = true;
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(WallSection, WallVerts, WallNormals, WallUVs, NoColors, NoTangents);
		Mesh->UpdateMeshSection_LinearColor(GroundSection, GroundVerts, GroundNormals, GroundUVs, NoColors, NoTangents);
	}
}
