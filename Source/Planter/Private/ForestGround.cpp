#include "ForestGround.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshAttributes.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** A small repeatable random stream, seeded by a cell: the same stones lie in the same place every time. */
	struct FSpotRandom
	{
		uint32 State;

		explicit FSpotRandom(const FIntPoint& Cell)
			: State(GetTypeHash(FIntPoint(Cell.X * 5 + 11, Cell.Y * 3 - 7)) * 2654435761u + 0x51ed270bu)
		{
		}

		double Next()
		{
			State = State * 1664525u + 1013904223u;
			return ((State >> 8) & 0xffff) / 65535.0;
		}
	};

	/** Which way the ground faces at a point (X, Y in cells). */
	FVector GroundNormal(double X, double Y)
	{
		const double Reach = 0.05;
		const double SlopeX = (Forest::GroundHeight(X + Reach, Y) - Forest::GroundHeight(X - Reach, Y)) / (2.0 * Reach * Forest::CellSize);
		const double SlopeY = (Forest::GroundHeight(X, Y + Reach) - Forest::GroundHeight(X, Y - Reach)) / (2.0 * Reach * Forest::CellSize);
		return FVector(-SlopeX, -SlopeY, 1.0).GetSafeNormal();
	}

	/**
	 * A stone built at run time: a ball with flats cut into it at random, then pressed down. 100 cm across its
	 * widest way, centred, like the other generated pieces. Its UVs are laid from above (and sheared a little by
	 * height so the sides are not one smear), one tile of the texture across the stone.
	 */
	UStaticMesh* BuildStone(UObject* Outer, FName Name, int32 Seed)
	{
		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Stone");

		FRandomStream Random(Seed);
		struct FCut
		{
			FVector3f Normal;
			float Reach;
		};
		TArray<FCut> Cuts;
		const int32 NumCuts = Random.RandRange(7, 11);
		for (int32 I = 0; I < NumCuts; ++I)
		{
			Cuts.Add({ FVector3f(Random.GetUnitVector()), static_cast<float>(Random.FRandRange(0.58f, 0.92f)) });
		}
		const FVector3f Press(1.f, Random.FRandRange(0.65f, 0.95f), Random.FRandRange(0.42f, 0.7f));
		const FVector3f Phase(Random.FRandRange(0.f, 6.28f), Random.FRandRange(0.f, 6.28f), Random.FRandRange(0.f, 6.28f));

		const int32 Rings = 9; // between the two poles
		const int32 Sides = 14;
		TArray<FVector3f> Points;
		Points.Reserve(Rings * Sides + 2);
		const auto Push = [&](const FVector3f& Direction)
		{
			// A lumpy ball first, so the flats do not meet in the same way twice.
			FVector3f Point = Direction * (1.f
				+ 0.1f * FMath::Sin(Direction.X * 3.1f + Phase.X) * FMath::Sin(Direction.Y * 2.7f + Phase.Y)
				+ 0.07f * FMath::Sin(Direction.Z * 4.3f + Phase.Z));
			for (const FCut& Cut : Cuts)
			{
				const float Over = FVector3f::DotProduct(Point, Cut.Normal) - Cut.Reach;
				if (Over > 0.f)
				{
					Point -= Cut.Normal * Over;
				}
			}
			Points.Add(Point * Press);
		};
		Push(FVector3f(0.f, 0.f, 1.f));
		for (int32 I = 1; I <= Rings; ++I)
		{
			const float Polar = static_cast<float>(I) / (Rings + 1) * UE_PI;
			for (int32 S = 0; S < Sides; ++S)
			{
				const float Angle = static_cast<float>(S) / Sides * UE_TWO_PI;
				Push(FVector3f(FMath::Sin(Polar) * FMath::Cos(Angle), FMath::Sin(Polar) * FMath::Sin(Angle), FMath::Cos(Polar)));
			}
		}
		Push(FVector3f(0.f, 0.f, -1.f));

		// Fit it to the box: 100 cm across the wider of X and Y, centred.
		FBox3f Box(ForceInit);
		for (const FVector3f& Point : Points)
		{
			Box += Point;
		}
		const FVector3f Centre = Box.GetCenter();
		const float Fit = 100.f / FMath::Max(Box.GetSize().X, Box.GetSize().Y);
		for (FVector3f& Point : Points)
		{
			Point = (Point - Centre) * Fit;
		}

		// Triangles, turned the right way, and a smooth normal at each point from the faces around it.
		TArray<FIntVector> Triangles;
		TArray<FVector3f> Outward;
		Outward.SetNumZeroed(Points.Num());
		const auto AddTriangle = [&](int32 A, int32 B, int32 C)
		{
			FVector3f Cross = FVector3f::CrossProduct(Points[B] - Points[A], Points[C] - Points[A]);
			if (Cross.SizeSquared() < 1e-6f)
			{
				return;
			}
			// Unreal's front faces wind so that this cross product points into the surface.
			if (FVector3f::DotProduct(Cross, Points[A] + Points[B] + Points[C]) > 0.f)
			{
				Swap(B, C);
				Cross = -Cross;
			}
			Triangles.Add(FIntVector(A, B, C));
			Outward[A] -= Cross;
			Outward[B] -= Cross;
			Outward[C] -= Cross;
		};
		const int32 Top = 0;
		const int32 Bottom = Rings * Sides + 1;
		for (int32 S = 0; S < Sides; ++S)
		{
			const int32 Next = (S + 1) % Sides;
			AddTriangle(Top, 1 + S, 1 + Next);
			AddTriangle(Bottom, 1 + (Rings - 1) * Sides + Next, 1 + (Rings - 1) * Sides + S);
			for (int32 I = 0; I + 1 < Rings; ++I)
			{
				const int32 A = 1 + I * Sides + S;
				const int32 B = 1 + I * Sides + Next;
				const int32 C = 1 + (I + 1) * Sides + S;
				const int32 D = 1 + (I + 1) * Sides + Next;
				AddTriangle(A, B, D);
				AddTriangle(A, D, C);
			}
		}

		TArray<FVertexID> Vertices;
		Vertices.Reserve(Points.Num());
		for (const FVector3f& Point : Points)
		{
			const FVertexID Vertex = Description.CreateVertex();
			Positions[Vertex] = Point;
			Vertices.Add(Vertex);
		}
		for (const FIntVector& Triangle : Triangles)
		{
			TArray<FVertexInstanceID> Corners;
			for (const int32 Index : { Triangle.X, Triangle.Y, Triangle.Z })
			{
				const FVector3f Normal = Outward[Index].GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, 0.f, 1.f));
				FVector3f Tangent = FVector3f(1.f, 0.f, 0.f) - Normal * Normal.X;
				if (Tangent.SizeSquared() < 0.01f)
				{
					Tangent = FVector3f(0.f, 1.f, 0.f) - Normal * Normal.Y;
				}
				const FVertexInstanceID Corner = Description.CreateVertexInstance(Vertices[Index]);
				Normals[Corner] = Normal;
				Tangents[Corner] = Tangent.GetSafeNormal();
				BinormalSigns[Corner] = 1.f;
				UVs[Corner] = FVector2f(Points[Index].X + 0.6f * Points[Index].Z, Points[Index].Y + 0.6f * Points[Index].Z) / 100.f;
				Corners.Add(Corner);
			}
			Description.CreateTriangle(Group, Corners);
		}

		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, Name, RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Stone")));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bFastBuild = true;
		const TArray<const FMeshDescription*> Descriptions = { &Description };
		Mesh->BuildFromMeshDescriptions(Descriptions, Params);
		return Mesh;
	}
}

AForestGround::AForestGround()
{
	PrimaryActorTick.bCanEverTick = true;

	Earth = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Earth"));
	SetRootComponent(Earth);
	Earth->SetMobility(EComponentMobility::Movable);
	// Nothing collides with the ground: the walker rides Forest::GroundHeight, the same function this is built from.
	Earth->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Earth->SetCanEverAffectNavigation(false);
	Earth->SetCastShadow(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	Water = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Water"));
	Water->SetupAttachment(Earth);
	Water->SetStaticMesh(Plane.Object);
	Water->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Water->SetCanEverAffectNavigation(false);
	Water->SetCastShadow(false);

	GroundMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestGround.M_ForestGround")));
	WaterMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestWater.M_ForestWater")));
	StoneMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestStone.M_ForestStone")));
}

void AForestGround::BeginPlay()
{
	Super::BeginPlay();

	const float Level = static_cast<float>(Forest::WaterLevel);

	if (UMaterialInterface* Material = GroundMaterial.LoadSynchronous())
	{
		GroundMID = UMaterialInstanceDynamic::Create(Material, this);
		GroundMID->SetVectorParameterValue(TEXT("Tint"), GroundTint);
		GroundMID->SetScalarParameterValue(TEXT("WaterLevel"), Level);
		GroundMID->SetScalarParameterValue(TEXT("WetBand"), WetBand);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Ground material %s is missing"), *GroundMaterial.ToString());
	}

	if (UMaterialInterface* Material = WaterMaterial.LoadSynchronous())
	{
		WaterMID = UMaterialInstanceDynamic::Create(Material, this);
		WaterMID->SetVectorParameterValue(TEXT("Color"), WaterColor);
		WaterMID->SetScalarParameterValue(TEXT("Roughness"), WaterRoughness);
		Water->SetMaterial(0, WaterMID);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Water material %s is missing"), *WaterMaterial.ToString());
		Water->SetVisibility(false);
	}
	// The engine's plane is 100 cm square. One sheet under the whole patch; it shows only where the ground dips below it.
	const double Sheet = 2.0 * PatchHalfCells * Forest::CellSize / 100.0;
	Water->SetWorldScale3D(FVector(Sheet, Sheet, 1.0));

	if (UMaterialInterface* Material = StoneMaterial.LoadSynchronous())
	{
		StoneMID = UMaterialInstanceDynamic::Create(Material, this);
		StoneMID->SetScalarParameterValue(TEXT("Brightness"), StoneBrightness);
		StoneMID->SetScalarParameterValue(TEXT("WaterLevel"), Level);
		StoneMID->SetScalarParameterValue(TEXT("WetBand"), WetBand);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Stone material %s is missing"), *StoneMaterial.ToString());
	}

	// The stones: the meshes given, or lumps built here.
	TArray<UStaticMesh*> Meshes;
	for (const TSoftObjectPtr<UStaticMesh>& Given : StoneMeshes)
	{
		if (UStaticMesh* Mesh = Given.IsNull() ? nullptr : Given.LoadSynchronous())
		{
			Meshes.Add(Mesh);
		}
		else
		{
			UE_LOG(LogForest, Warning, TEXT("Stone mesh %s is missing"), *Given.ToString());
		}
	}
	if (Meshes.Num() == 0)
	{
		for (int32 I = 0; I < StoneVariants; ++I)
		{
			UStaticMesh* Built = BuildStone(this, *FString::Printf(TEXT("ForestStone%d"), I), 4217 + I * 131);
			BuiltStones.Add(Built);
			Meshes.Add(Built);
		}
	}
	for (UStaticMesh* Mesh : Meshes)
	{
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetStaticMesh(Mesh);
		Component->SetupAttachment(Earth);
		Component->RegisterComponent();
		// The fog hides everything long before this.
		Component->SetCullDistances(0, 2600);
		if (StoneMID)
		{
			for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
			{
				Component->SetMaterial(Slot, StoneMID);
			}
		}
		Stones.Add(Component);
		// Given meshes come at any scale and with the pivot anywhere: place them by their bounds.
		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		StoneOrigins.Add(Bounds.Origin);
		StoneExtents.Add(Bounds.BoxExtent);
	}

	Lay(FIntPoint::ZeroValue);
}

void AForestGround::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}
	const FVector Location = Pawn->GetActorLocation();
	const FIntPoint Here(FMath::FloorToInt32(Location.X / Forest::CellSize), FMath::FloorToInt32(Location.Y / Forest::CellSize));
	if (FMath::Abs(Here.X - Middle.X) >= RecentreCells || FMath::Abs(Here.Y - Middle.Y) >= RecentreCells)
	{
		Lay(Here);
	}
}

void AForestGround::Lay(const FIntPoint& Around)
{
	Middle = Around;

	const int32 Resolution = FMath::Max(1, PatchResolution);
	const int32 Side = 2 * PatchHalfCells * Resolution + 1;
	const double Step = 1.0 / Resolution;

	// Heights once, with one extra row all round, so each point's slope comes from its neighbours instead of from
	// asking the height function four more times (this runs while the walker is walking).
	const int32 Wide = Side + 2;
	TArray<double> Heights;
	Heights.SetNumUninitialized(Wide * Wide);
	for (int32 J = 0; J < Wide; ++J)
	{
		const double Y = Middle.Y - PatchHalfCells + (J - 1) * Step;
		for (int32 I = 0; I < Wide; ++I)
		{
			Heights[J * Wide + I] = Forest::GroundHeight(Middle.X - PatchHalfCells + (I - 1) * Step, Y);
		}
	}

	TArray<FVector> Points;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	Points.Reserve(Side * Side);
	Normals.Reserve(Side * Side);
	UVs.Reserve(Side * Side);
	const double Span = 2.0 * Step * Forest::CellSize;
	for (int32 J = 0; J < Side; ++J)
	{
		const double Y = Middle.Y - PatchHalfCells + J * Step;
		for (int32 I = 0; I < Side; ++I)
		{
			const double X = Middle.X - PatchHalfCells + I * Step;
			const int32 At = (J + 1) * Wide + (I + 1);
			Points.Add(Forest::ToWorld(X, Y, Heights[At]));
			Normals.Add(FVector(-(Heights[At + 1] - Heights[At - 1]) / Span, -(Heights[At + Wide] - Heights[At - Wide]) / Span, 1.0).GetSafeNormal());
			// In cells, so the litter lies the same wherever the patch is.
			UVs.Add(FVector2D(X, Y));
		}
	}

	const TArray<FLinearColor> NoColors;
	const TArray<FProcMeshTangent> NoTangents;
	if (Side != LaidSide)
	{
		TArray<int32> Triangles;
		Triangles.Reserve((Side - 1) * (Side - 1) * 6);
		for (int32 J = 0; J + 1 < Side; ++J)
		{
			for (int32 I = 0; I + 1 < Side; ++I)
			{
				const int32 A = J * Side + I;
				const int32 B = A + 1;
				const int32 C = A + Side;
				const int32 D = C + 1;
				// Front faces up: (C-A)x(B-A) points down, into the ground.
				Triangles.Append({ A, C, B, B, C, D });
			}
		}
		Earth->ClearAllMeshSections();
		Earth->CreateMeshSection_LinearColor(0, Points, Triangles, Normals, UVs, NoColors, NoTangents, false);
		if (GroundMID)
		{
			Earth->SetMaterial(0, GroundMID);
		}
		LaidSide = Side;
	}
	else
	{
		Earth->UpdateMeshSection_LinearColor(0, Points, Normals, UVs, NoColors, NoTangents);
	}

	Water->SetWorldLocation(Forest::ToWorld(Middle.X, Middle.Y, Forest::WaterLevel));

	Scatter();
}

void AForestGround::StonesIn(const FIntPoint& Cell, FStones& Out) const
{
	// Everything about a cell's stones comes from the cell's own numbers, in this order: change the order and
	// every stone in the forest moves.
	FSpotRandom Random(Cell);
	if (Random.Next() >= StoneChance)
	{
		return;
	}
	const int32 Count = 1 + (Random.Next() < 0.35 ? 1 : 0) + (Random.Next() < 0.12 ? 1 : 0);
	for (int32 K = 0; K < Count; ++K)
	{
		FForestStone Spot;
		Spot.X = Cell.X + Random.Next();
		Spot.Y = Cell.Y + Random.Next();
		Spot.Pick = Random.Next();
		Spot.AcrossCm = FMath::Lerp(StoneSizeCm.X, StoneSizeCm.Y, FMath::Pow(Random.Next(), static_cast<double>(StoneSizeBias)));
		Spot.Yaw = Random.Next() * UE_DOUBLE_TWO_PI;
		Spot.Uneven = FVector(FMath::Lerp(0.85, 1.15, Random.Next()), FMath::Lerp(0.85, 1.15, Random.Next()), FMath::Lerp(0.8, 1.25, Random.Next()));
		Spot.Sunk = FMath::Lerp(StoneSink.X, StoneSink.Y, Random.Next());
		Spot.Tilt = FVector((Random.Next() - 0.5) * 0.3, (Random.Next() - 0.5) * 0.3, 0.0);
		Out.Add(Spot);
	}
}

void AForestGround::Scatter()
{
	const int32 Kinds = Stones.Num();
	if (Kinds == 0)
	{
		return;
	}
	TArray<TArray<FTransform>> Batches;
	Batches.SetNum(Kinds);

	FStones Spots;
	for (int32 Y = Middle.Y - StoneRangeCells; Y <= Middle.Y + StoneRangeCells; ++Y)
	{
		for (int32 X = Middle.X - StoneRangeCells; X <= Middle.X + StoneRangeCells; ++X)
		{
			Spots.Reset();
			StonesIn(FIntPoint(X, Y), Spots);
			for (const FForestStone& Spot : Spots)
			{
				const int32 Kind = FMath::Min(Kinds - 1, static_cast<int32>(Spot.Pick * Kinds));
				const FVector Extent = StoneExtents[Kind];
				const double Native = 2.0 * FMath::Max(Extent.X, Extent.Y);
				if (Native <= UE_DOUBLE_SMALL_NUMBER)
				{
					continue;
				}
				const FVector Scale = Spot.Uneven * (Spot.AcrossCm / Native);
				// It lies the way the ground lies, give or take.
				const FVector Up = (GroundNormal(Spot.X, Spot.Y) + Spot.Tilt).GetSafeNormal();
				const FQuat Rotation = FRotationMatrix::MakeFromZX(Up, FVector(FMath::Cos(Spot.Yaw), FMath::Sin(Spot.Yaw), 0.0)).ToQuat();
				// The point of the stone that sits level with the ground: its underside, raised by how deep it is sunk.
				const FVector Waterline = StoneOrigins[Kind] - FVector(0.0, 0.0, Extent.Z * (1.0 - 2.0 * Spot.Sunk));
				Batches[Kind].Add(FTransform(Rotation, Forest::OnGround(Spot.X, Spot.Y) - Rotation.RotateVector(Waterline * Scale), Scale));
			}
		}
	}

	for (int32 Kind = 0; Kind < Kinds; ++Kind)
	{
		Stones[Kind]->ClearInstances();
		if (Batches[Kind].Num() > 0)
		{
			Stones[Kind]->AddInstances(Batches[Kind], false, false);
		}
	}
}
