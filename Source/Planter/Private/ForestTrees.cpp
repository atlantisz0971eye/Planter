#include "ForestTrees.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "ForestLink.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
	/** Per-instance floats: 0 birth time, 1-3 lineage (human, AI, wild), 4 species hue, 5 wither (0 alive .. 1 gone),
	 *  6 girth and 7 length of this instance in cm (so the bark keeps its scale however the piece is stretched). */
	constexpr int32 NumTreeFloats = 8;

	/** Per-instance floats of a bough of needles: 0 how far gone it is (0 alive .. 1 gone), 1 spare. */
	constexpr int32 NumNeedleFloats = 2;

	const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);

	/** Slow at both ends. */
	double Ease(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	/** A small repeatable random stream, seeded by the cell. */
	struct FCellRandom
	{
		uint32 State;

		explicit FCellRandom(const FIntPoint& Cell)
			: State(GetTypeHash(Cell) * 2654435761u + 0x9e3779b9u)
		{
		}

		double Next()
		{
			State = State * 1664525u + 1013904223u;
			return ((State >> 8) & 0xffff) / 65535.0;
		}
	};

	/**
	 * A crooked, faceted column built at run time: a profile (height 0..1, radius 0..1) turned around an axis that
	 * wanders. It fills the same box as the engine's basic shapes (100 cm tall, 100 cm across, pivot in the centre),
	 * so a modelled mesh with that convention can replace it. Until real models exist, this is what keeps trunks
	 * from looking like pencils.
	 */
	UStaticMesh* BuildLathe(UObject* Outer, FName Name, TConstArrayView<FVector2D> Profile, int32 Sides, int32 Seed, float Wobble, float Bend)
	{
		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Bark");

		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();

		FRandomStream Random(Seed);
		const int32 Rings = Profile.Num();
		// The seam column is doubled, so the bark's U can run from 0 to 1 once around.
		const int32 Columns = Sides + 1;
		TArray<FVertexID> Vertices;
		TArray<FVector3f> Outwards;
		TArray<FVector2f> Coordinates;
		Vertices.Reserve(Rings * Columns);
		for (int32 I = 0; I < Rings; ++I)
		{
			const float Height = static_cast<float>(Profile[I].X);
			const float Radius = static_cast<float>(Profile[I].Y) * 50.f;
			// The foot stays put; everything above it drifts.
			const float Drift = I == 0 ? 0.f : Wobble;
			const FVector3f Centre(
				Bend * FMath::Sin(Height * UE_PI) * 50.f + Random.FRandRange(-Drift, Drift),
				Random.FRandRange(-Drift, Drift),
				(Height - 0.5f) * 100.f);
			float SeamRadius = 0.f;
			for (int32 S = 0; S < Columns; ++S)
			{
				const float Angle = static_cast<float>(S) / Sides * UE_TWO_PI;
				float Lumpy = Radius * Random.FRandRange(0.9f, 1.1f);
				if (S == 0)
				{
					SeamRadius = Lumpy;
				}
				else if (S == Sides)
				{
					Lumpy = SeamRadius;
				}
				const FVector3f Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
				const FVertexID Vertex = Description.CreateVertex();
				Positions[Vertex] = Centre + Direction * Lumpy;
				Vertices.Add(Vertex);
				Outwards.Add(Direction);
				// V runs down the trunk, like the texture.
				Coordinates.Add(FVector2f(static_cast<float>(S) / Sides, 1.f - Height));
			}
		}

		const auto AddTriangle = [&](int32 A, int32 B, int32 C)
		{
			const FVector3f Cross = FVector3f::CrossProduct(Positions[Vertices[B]] - Positions[Vertices[A]], Positions[Vertices[C]] - Positions[Vertices[A]]);
			if (Cross.SizeSquared() < 1e-4f)
			{
				return; // the profile closes to a point here
			}
			// Unreal's front faces wind so that this cross product points into the surface.
			if (FVector3f::DotProduct(Cross, Outwards[A] + Outwards[B] + Outwards[C]) > 0.f)
			{
				Swap(B, C);
			}
			TArray<FVertexInstanceID> Corners;
			for (const int32 Index : { A, B, C })
			{
				// Round, not faceted: the bark's normal map supplies the roughness now.
				const FVector3f Normal = Outwards[Index];
				const FVertexInstanceID Corner = Description.CreateVertexInstance(Vertices[Index]);
				Normals[Corner] = Normal;
				Tangents[Corner] = FVector3f(-Normal.Y, Normal.X, 0.f); // the way U increases, around the trunk
				BinormalSigns[Corner] = -1.f;                          // V increases downward
				UVs[Corner] = Coordinates[Index];
				Corners.Add(Corner);
			}
			Description.CreateTriangle(Group, Corners);
		};

		for (int32 I = 0; I + 1 < Rings; ++I)
		{
			for (int32 S = 0; S < Sides; ++S)
			{
				const int32 A = I * Columns + S;
				const int32 B = I * Columns + S + 1;
				const int32 C = (I + 1) * Columns + S;
				const int32 D = (I + 1) * Columns + S + 1;
				AddTriangle(A, B, D);
				AddTriangle(A, D, C);
			}
		}

		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, Name, RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Bark")));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bFastBuild = true;
		const TArray<const FMeshDescription*> Descriptions = { &Description };
		Mesh->BuildFromMeshDescriptions(Descriptions, Params);
		return Mesh;
	}

	/**
	 * Two crossed cards for a photographed bough: one in the XZ plane, one in the YZ plane, both 100 cm square,
	 * the bough's stem at the bottom (-Z) and its tip at the top. Same box and pivot as the other pieces.
	 */
	UStaticMesh* BuildCards(UObject* Outer, FName Name)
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
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Needles");

		const auto AddCard = [&](const FVector3f& Across, const FVector3f& Normal)
		{
			const FVector3f Up(0.f, 0.f, 1.f);
			const FVector3f Corners[4] = { -Across * 50.f - Up * 50.f, Across * 50.f - Up * 50.f, Across * 50.f + Up * 50.f, -Across * 50.f + Up * 50.f };
			const FVector2f Coordinates[4] = { {0.f, 1.f}, {1.f, 1.f}, {1.f, 0.f}, {0.f, 0.f} };
			FVertexID Vertices[4];
			for (int32 I = 0; I < 4; ++I)
			{
				Vertices[I] = Description.CreateVertex();
				Positions[Vertices[I]] = Corners[I];
			}
			// The material is two-sided, so one winding is enough.
			for (const TArray<int32>& Triangle : { TArray<int32>{0, 1, 2}, TArray<int32>{0, 2, 3} })
			{
				TArray<FVertexInstanceID> Instances;
				for (const int32 I : Triangle)
				{
					const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertices[I]);
					Normals[Instance] = Normal;
					Tangents[Instance] = Across;
					BinormalSigns[Instance] = -1.f;
					UVs[Instance] = Coordinates[I];
					Instances.Add(Instance);
				}
				Description.CreateTriangle(Group, Instances);
			}
		};
		AddCard(FVector3f(1.f, 0.f, 0.f), FVector3f(0.f, 1.f, 0.f));
		AddCard(FVector3f(0.f, 1.f, 0.f), FVector3f(1.f, 0.f, 0.f));

		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, Name, RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Needles")));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bFastBuild = true;
		const TArray<const FMeshDescription*> Descriptions = { &Description };
		Mesh->BuildFromMeshDescriptions(Descriptions, Params);
		return Mesh;
	}

	void SetUpInstances(UInstancedStaticMeshComponent* Component)
	{
		Component->SetMobility(EComponentMobility::Movable);
		// The walker collides against the cell table, never against these meshes.
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
	}
}

AForestTrees::AForestTrees()
{
	PrimaryActorTick.bCanEverTick = true;

	Trunks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Trunks"));
	SetRootComponent(Trunks);
	Limbs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Limbs"));
	Needles = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Needles"));
	BeyondTrunks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BeyondTrunks"));
	BeyondLimbs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BeyondLimbs"));
	BeyondNeedles = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BeyondNeedles"));

	for (UInstancedStaticMeshComponent* Component : { Trunks.Get(), Limbs.Get(), Needles.Get(), BeyondTrunks.Get(), BeyondLimbs.Get(), BeyondNeedles.Get() })
	{
		if (Component != Trunks)
		{
			Component->SetupAttachment(Trunks);
		}
		SetUpInstances(Component);
	}
	Trunks->SetNumCustomDataFloats(NumTreeFloats);
	Limbs->SetNumCustomDataFloats(NumTreeFloats);
	Needles->SetNumCustomDataFloats(NumNeedleFloats);
	BeyondNeedles->SetNumCustomDataFloats(NumNeedleFloats);
	// Scenery in the fog does not need shadows.
	BeyondTrunks->SetCastShadow(false);
	BeyondLimbs->SetCastShadow(false);
	BeyondNeedles->SetCastShadow(false);

	TreeMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestBark.M_ForestBark")));
	NeedleMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestNeedles.M_ForestNeedles")));
	BeyondMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Forest/Materials/M_ForestSolid.M_ForestSolid")));

	// What stands around each trunk and makes the cell impassable to the eye: dead branches propped against the
	// tree, dry bushes, ferns. (Poly Haven models, CC0; each mesh is one plant out of a set.)
	// Sizes and reaches are chosen so that everything stays within about 0.6 cells of the trunk: any wider and it
	// pokes into the next cell, where the walker's camera passes straight through it.
	const auto AddBrush = [this](const TCHAR* Path, float SizeCells, float Stretch, float Lean, float Reach, float Chance)
	{
		FForestBrush Entry;
		Entry.Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(Path));
		Entry.SizeCells = SizeCells;
		Entry.Stretch = Stretch;
		Entry.Lean = Lean;
		Entry.Reach = Reach;
		Entry.Chance = Chance;
		Brush.Add(Entry);
	};
	AddBrush(TEXT("/Game/Forest/Meshes/Branches/SM_Branches_dry_branches_medium_01_a.SM_Branches_dry_branches_medium_01_a"), 0.8f, 1.f, 66.f, 0.46f, 0.9f);
	AddBrush(TEXT("/Game/Forest/Meshes/Branches/SM_Branches_dry_branches_medium_01_b.SM_Branches_dry_branches_medium_01_b"), 0.75f, 1.f, 52.f, 0.44f, 0.85f);
	AddBrush(TEXT("/Game/Forest/Meshes/Branches/SM_Branches_dry_branches_medium_01_c.SM_Branches_dry_branches_medium_01_c"), 0.8f, 1.f, 16.f, 0.4f, 0.8f);
	AddBrush(TEXT("/Game/Forest/Meshes/Bush/SM_Bush_wild_rooibos_bush_a.SM_Bush_wild_rooibos_bush_a"), 0.75f, 2.0f, 0.f, 0.2f, 0.9f);
	AddBrush(TEXT("/Game/Forest/Meshes/Bush/SM_Bush_wild_rooibos_bush_b.SM_Bush_wild_rooibos_bush_b"), 0.7f, 2.2f, 0.f, 0.22f, 0.75f);
	AddBrush(TEXT("/Game/Forest/Meshes/Bush/SM_Bush_wild_rooibos_bush_c.SM_Bush_wild_rooibos_bush_c"), 0.65f, 2.0f, 0.f, 0.25f, 0.65f);
	AddBrush(TEXT("/Game/Forest/Meshes/Fern/SM_Fern_fern_02_b.SM_Fern_fern_02_b"), 0.6f, 1.3f, 0.f, 0.28f, 0.7f);
	AddBrush(TEXT("/Game/Forest/Meshes/Fern/SM_Fern_fern_02_c.SM_Fern_fern_02_c"), 0.55f, 1.3f, 0.f, 0.3f, 0.6f);
}

void AForestTrees::BeginPlay()
{
	Super::BeginPlay();

	UStaticMesh* Trunk = TrunkMesh.IsNull() ? nullptr : TrunkMesh.LoadSynchronous();
	UStaticMesh* Limb = LimbMesh.IsNull() ? nullptr : LimbMesh.LoadSynchronous();
	if (!Trunk)
	{
		// Flared at the root, thick through the body, narrowing toward the top (which the leader continues).
		const FVector2D Profile[] = { {0.0, 1.0}, {0.03, 0.86}, {0.08, 0.76}, {0.2, 0.7}, {0.4, 0.64}, {0.6, 0.55}, {0.8, 0.43}, {1.0, 0.3} };
		Trunk = BuildLathe(this, TEXT("GeneratedTrunk"), Profile, 18, 1871, 3.5f, 0.f);
	}
	if (!Limb)
	{
		// A crooked branch that ends in a point.
		const FVector2D Profile[] = { {0.0, 1.0}, {0.2, 0.8}, {0.45, 0.62}, {0.7, 0.4}, {0.88, 0.22}, {1.0, 0.0} };
		Limb = BuildLathe(this, TEXT("GeneratedLimb"), Profile, 9, 4409, 5.f, 0.22f);
	}
	UStaticMesh* Cards = BuildCards(this, TEXT("GeneratedBough"));
	Trunks->SetStaticMesh(Trunk);
	BeyondTrunks->SetStaticMesh(Trunk);
	Limbs->SetStaticMesh(Limb);
	BeyondLimbs->SetStaticMesh(Limb);
	Needles->SetStaticMesh(Cards);
	BeyondNeedles->SetStaticMesh(Cards);

	if (UMaterialInterface* Material = TreeMaterial.LoadSynchronous())
	{
		BarkMID = UMaterialInstanceDynamic::Create(Material, this);
		BarkMID->SetScalarParameterValue(TEXT("Brightness"), BarkBrightness);
		BarkMID->SetScalarParameterValue(TEXT("TileCm"), BarkTileCm);
		Trunks->SetMaterial(0, BarkMID);
		Limbs->SetMaterial(0, BarkMID);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Tree material %s is missing: trees will have no bark"), *TreeMaterial.ToString());
	}
	if (UMaterialInterface* Material = NeedleMaterial.LoadSynchronous())
	{
		NeedleMID = UMaterialInstanceDynamic::Create(Material, this);
		NeedleMID->SetScalarParameterValue(TEXT("Brightness"), NeedleBrightness);
		Needles->SetMaterial(0, NeedleMID);
		// Scenery beyond the edge is only ever a shape in the fog.
		BeyondNeedleMID = UMaterialInstanceDynamic::Create(Material, this);
		BeyondNeedleMID->SetScalarParameterValue(TEXT("Brightness"), NeedleBrightness * 0.25f);
		BeyondNeedles->SetMaterial(0, BeyondNeedleMID);
	}
	else
	{
		UE_LOG(LogForest, Warning, TEXT("Needle material %s is missing: crowns will be blank cards"), *NeedleMaterial.ToString());
	}
	if (UMaterialInterface* Material = BeyondMaterial.LoadSynchronous())
	{
		BeyondMID = UMaterialInstanceDynamic::Create(Material, this);
		BeyondMID->SetVectorParameterValue(TEXT("Color"), BeyondColor);
		BeyondMID->SetScalarParameterValue(TEXT("Glow"), 0.f);
		BeyondTrunks->SetMaterial(0, BeyondMID);
		BeyondLimbs->SetMaterial(0, BeyondMID);
	}
	Trunks->SetNumCustomDataFloats(NumTreeFloats);
	Limbs->SetNumCustomDataFloats(NumTreeFloats);
	Needles->SetNumCustomDataFloats(NumNeedleFloats);
	BeyondNeedles->SetNumCustomDataFloats(NumNeedleFloats);

	// One instanced component per undergrowth mesh; tree i owns instance i in each of them.
	for (const FForestBrush& Entry : Brush)
	{
		UStaticMesh* Mesh = Entry.Mesh.IsNull() ? nullptr : Entry.Mesh.LoadSynchronous();
		if (!Mesh)
		{
			UE_LOG(LogForest, Warning, TEXT("Undergrowth mesh %s is missing"), *Entry.Mesh.ToString());
		}
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
		SetUpInstances(Component);
		Component->SetNumCustomDataFloats(1);
		Component->SetStaticMesh(Mesh);
		Component->SetupAttachment(Trunks);
		Component->RegisterComponent();
		// The fog hides everything long before this.
		Component->SetCullDistances(0, 2600);
		for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Material = Component->CreateDynamicMaterialInstance(Slot))
			{
				Material->SetScalarParameterValue(TEXT("Brightness"), BrushBrightness);
			}
		}
		BrushInstances.Add(Component);
		// The meshes come at any scale and with the pivot anywhere: place them by their bounds.
		const FBoxSphereBounds Bounds = Mesh ? Mesh->GetBounds() : FBoxSphereBounds(ForceInit);
		BrushOrigins.Add(Bounds.Origin);
		BrushExtents.Add(Bounds.BoxExtent);
	}

	// Fill the pool with hidden trees.
	TArray<int32> Prefilled;
	Prefilled.Reserve(PoolSize);
	for (int32 I = 0; I < PoolSize; ++I)
	{
		Prefilled.Add(Acquire());
	}
	Free.Append(Prefilled);

	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.AddUObject(this, &AForestTrees::HandleSnapshot);
		Link->OnDiff.AddUObject(this, &AForestTrees::HandleDiff);
		Link->OnSpace.AddUObject(this, &AForestTrees::HandleSpace);
		Link->OnSpecies.AddUObject(this, &AForestTrees::HandleSpecies);
		Link->OnForget.AddUObject(this, &AForestTrees::HandleForget);
	}
}

void AForestTrees::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr)
	{
		Link->OnSnapshot.RemoveAll(this);
		Link->OnDiff.RemoveAll(this);
		Link->OnSpace.RemoveAll(this);
		Link->OnSpecies.RemoveAll(this);
		Link->OnForget.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

int32 AForestTrees::Acquire()
{
	if (Free.Num() > 0)
	{
		return Free.Pop(EAllowShrinking::No);
	}
	const int32 Index = Trunks->AddInstance(Hidden);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		Limbs->AddInstance(Hidden);
		Needles->AddInstance(Hidden);
	}
	for (UInstancedStaticMeshComponent* Component : BrushInstances)
	{
		Component->AddInstance(Hidden);
	}
	if (Trees.Num() <= Index)
	{
		Trees.SetNum(Index + 1);
	}
	return Index;
}

void AForestTrees::Release(int32 Index)
{
	// "Removing" a tree only hides its instances, so instance indices never shift.
	Trees[Index] = FTree();
	Trunks->UpdateInstanceTransform(Index, Hidden, false, false, true);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		Limbs->UpdateInstanceTransform(Index * LimbsPerTree + J, Hidden, false, false, true);
		Needles->UpdateInstanceTransform(Index * LimbsPerTree + J, Hidden, false, false, true);
	}
	for (UInstancedStaticMeshComponent* Component : BrushInstances)
	{
		Component->UpdateInstanceTransform(Index, Hidden, false, false, true);
	}
	Free.Add(Index);
}

double AForestTrees::SizeForAge(int32 Born) const
{
	const double Age = FMath::Max(0, Gen - Born);
	return FMath::Min(1.0, FMath::Loge(1.0 + Age) / FMath::Loge(1.0 + FMath::Max(1.f, FullGrownGens)));
}

void AForestTrees::Plant(const FForestCell& Cell, double BirthTime, bool bFullSize)
{
	const FIntPoint Key(Cell.X, Cell.Y);
	int32 Index;
	double ShownSize = bFullSize ? SizeForAge(Cell.Born) : 0.0;
	if (const int32* Existing = Live.Find(Key))
	{
		// A birth on a live cell overwrites it in place; it does not sprout again.
		Index = *Existing;
		BirthTime = Trees[Index].BirthTime;
		ShownSize = Trees[Index].ShownSize;
	}
	else
	{
		Index = Acquire();
		Live.Add(Key, Index);
	}

	FTree& Tree = Trees[Index];
	Tree.bUsed = true;
	Tree.Cell = Key;
	Tree.Born = Cell.Born;
	Tree.Species = Cell.Species;
	Tree.Human = Cell.H;
	Tree.Ai = Cell.A;
	Tree.Wild = Cell.W;
	Tree.BirthTime = BirthTime;
	Tree.DeathTime = 0.0;
	Tree.ShownSize = ShownSize;
	WriteData(Index);
}

void AForestTrees::Kill(const FIntPoint& Cell, double Now)
{
	int32 Index;
	if (Live.RemoveAndCopyValue(Cell, Index))
	{
		Trees[Index].DeathTime = Now;
	}
}

void AForestTrees::WriteData(int32 Index)
{
	const FTree& Tree = Trees[Index];
	// The three bark families are blended by lineage in the material. A forgotten species turns toward the
	// wild bark (dark, mossy) before its trees die.
	float Human = Tree.Human;
	float Ai = Tree.Ai;
	float Wild = Tree.Wild;
	if (Tree.Species != 0 && Forgotten.Contains(Tree.Species))
	{
		Human *= 0.3f;
		Ai *= 0.3f;
		Wild = 1.f - Human - Ai;
	}
	const float* Hue = Tree.Species != 0 ? SpeciesHue.Find(Tree.Species) : nullptr;
	// Floats 5, 6 and 7 belong to WriteTransforms: leave them alone here.
	const float Data[5] = { static_cast<float>(Tree.BirthTime), Human, Ai, Wild, Hue ? *Hue : -1.f };
	for (int32 F = 0; F < 5; ++F)
	{
		Trunks->SetCustomDataValue(Index, F, Data[F], true);
		for (int32 J = 0; J < LimbsPerTree; ++J)
		{
			Limbs->SetCustomDataValue(Index * LimbsPerTree + J, F, Data[F], true);
		}
	}
}

void AForestTrees::Shape(const FIntPoint& Cell, double Size, double Grow, double Decay, FShape& Out) const
{
	FCellRandom Random(Cell);
	const double CellSize = Forest::CellSize;

	// --- growing: a thin shoot goes up first, and only then does it fill out
	const double Ragged = 1.0 + (Random.Next() - 0.5) * 2.0 * HeightVariation;
	const double FullHeight = CellSize * FMath::Lerp(HeightCells.X, HeightCells.Y, Size) * Ragged;
	const double Rise = Ease(Grow / 0.55);
	const double Fill = 0.1 + 0.9 * Ease((Grow - 0.2) / 0.8);
	const double Height = FullHeight * Rise;
	const double Width = CellSize * TrunkWidthCells * Fill * FMath::Lerp(0.7, 1.0, Size);

	// --- dying: nothing shrinks and nothing bends over. The needles brown and come down first, then the limbs
	// are eaten back from their tips, and last the trunk from the top; the material does the eating
	// (it reads each piece's "wither", 0 = alive, 1 = gone).
	const double BoughDecay = FMath::Clamp(Decay / 0.4, 0.0, 1.0);
	Out.TrunkWither = static_cast<float>(FMath::Clamp((Decay - 0.45) / 0.55, 0.0, 1.0));

	// No trunk stands quite straight.
	const double LeanYaw = Random.Next() * UE_DOUBLE_TWO_PI;
	const double LeanAngle = FMath::DegreesToRadians(Random.Next() * 3.0);
	const FVector Up(FMath::Cos(LeanYaw) * FMath::Sin(LeanAngle), FMath::Sin(LeanYaw) * FMath::Sin(LeanAngle), FMath::Cos(LeanAngle));
	const FQuat UpRotation = FRotationMatrix::MakeFromZ(Up).ToQuat();
	// It stands on the ground, which is not level: rooted a hand's depth in, so no edge of it shows on a slope.
	const FVector Flat = Forest::ToWorld(Cell.X + 0.5, Cell.Y + 0.5);
	const FVector Base = Flat + FVector(0.0, 0.0, Forest::GroundHeight(Cell.X + 0.5, Cell.Y + 0.5) - 9.0);

	const double TipShare = FMath::Lerp(0.8, 1.5, Random.Next());
	const double TopShare = FMath::Lerp(1.4, 2.1, Random.Next());
	const double TopYaw = Random.Next() * UE_DOUBLE_TWO_PI;
	const double Whorl = Random.Next() * UE_DOUBLE_TWO_PI;

	// --- undergrowth. It comes up first and fast, so the cell looks as closed as the server already says it is;
	// it is the last thing to rot away.
	{
		FCellRandom BrushRandom(FIntPoint(Cell.X * 31 + 7, Cell.Y * 17 - 3));
		const double Risen = Ease(Grow / 0.22) * FMath::Lerp(0.8, 1.0, Size);
		Out.BrushWither = static_cast<float>(FMath::Clamp((Decay - 0.5) / 0.5, 0.0, 1.0));
		Out.Brush.SetNum(Brush.Num(), EAllowShrinking::No);
		for (int32 B = 0; B < Brush.Num(); ++B)
		{
			const FForestBrush& Entry = Brush[B];
			const bool bPresent = BrushRandom.Next() < Entry.Chance;
			const double Angle = BrushRandom.Next() * UE_DOUBLE_TWO_PI;
			const double Bigger = FMath::Lerp(0.85, 1.15, BrushRandom.Next());
			const double Spin = BrushRandom.Next() * UE_DOUBLE_TWO_PI;
			const FVector Extent = BrushExtents.IsValidIndex(B) ? BrushExtents[B] : FVector::ZeroVector;
			const double NativeWidth = 2.0 * FMath::Max(Extent.X, Extent.Y);
			if (!bPresent || Risen <= 0.001 || NativeWidth <= UE_DOUBLE_SMALL_NUMBER)
			{
				Out.Brush[B] = Hidden;
				continue;
			}
			const double Scale = Entry.SizeCells * CellSize / NativeWidth * Bigger * Risen;
			const FVector Scale3(Scale, Scale, Scale * Entry.Stretch);
			FVector Ground = Flat + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * (Entry.Reach * CellSize);
			Ground.Z = Forest::GroundHeightAt(Ground) - 3.0;
			FQuat Rotation;
			FVector Foot = BrushOrigins[B] - FVector(0.0, 0.0, Extent.Z);
			if (Entry.Lean > 0.f)
			{
				// Propped up: its far edge rests on the ground, the rest leans in toward the trunk.
				Foot.X -= Extent.X;
				const double Tip = FMath::DegreesToRadians(Entry.Lean);
				const FVector Inward(-FMath::Cos(Angle), -FMath::Sin(Angle), 0.0);
				const FVector Along = Inward * FMath::Cos(Tip) + FVector(0.0, 0.0, FMath::Sin(Tip));
				const FVector Across(-Inward.Y, Inward.X, 0.0);
				Rotation = FRotationMatrix::MakeFromXY(Along, Across).ToQuat();
			}
			else
			{
				Rotation = FQuat(FVector::UpVector, Spin);
			}
			Out.Brush[B] = FTransform(Rotation, Ground - Rotation.RotateVector(Foot * Scale3), Scale3);
		}
	}

	if (Height < 1.0 || Width < 0.5)
	{
		Out.Trunk = Hidden;
		for (int32 J = 0; J < LimbsPerTree; ++J)
		{
			Out.Limbs[J] = Hidden;
			Out.Boughs[J] = Hidden;
			Out.LimbWither[J] = 0.f;
			Out.BoughWither[J] = 0.f;
		}
		return;
	}

	// All the meshes are 100 cm long and 100 cm across with the pivot in the centre.
	Out.Trunk = FTransform(UpRotation, Base + Up * (Height * 0.5), FVector(Width / 100.0, Width / 100.0, Height / 100.0));

	// --- slot 0: the leader. The trunk narrows into it (the generated trunk is 0.3 of its width at the top),
	// and the fir's own top stands on it.
	const double TipLength = CellSize * TipShare * Rise;
	const double TipGirth = Width * 0.32;
	Out.LimbWither[0] = static_cast<float>(FMath::Clamp((Decay - 0.3) / 0.4, 0.0, 1.0));
	Out.BoughWither[0] = static_cast<float>(BoughDecay);
	Out.Limbs[0] = TipLength > 1.0
		? FTransform(UpRotation, Base + Up * (Height + TipLength * 0.5 - 2.0), FVector(TipGirth / 100.0, TipGirth / 100.0, TipLength / 100.0))
		: Hidden;
	const double TopLength = CellSize * TopShare * Ease((Grow - 0.5) / 0.5) * FMath::Lerp(0.6, 1.0, Size) * NeedleAmount;
	Out.Boughs[0] = TopLength > 20.0
		? FTransform(UpRotation * FQuat(FVector::UpVector, TopYaw),
			Base + Up * (Height + TipLength * 0.3 + TopLength * 0.5) - FVector(0.0, 0.0, BoughDecay * BoughDecay * 150.0),
			FVector(TopLength * 0.75 / 100.0, TopLength * 0.75 / 100.0, TopLength / 100.0))
		: Hidden;

	// --- side limbs, in a rough spiral up the trunk: long and sagging low in the crown, short and reaching
	// near the top, which is what makes the outline a conifer's.
	const int32 Sides = LimbsPerTree - 1;
	for (int32 J = 1; J < LimbsPerTree; ++J)
	{
		// Draw the same numbers every time, whether or not this limb shows yet.
		const double Up01 = static_cast<double>(J - 1) / FMath::Max(1, Sides - 1);
		const double HeightShare = FMath::Lerp(0.36, 0.97, Up01) + (Random.Next() - 0.5) * 0.05;
		const double Yaw = Whorl + J * 2.39996 + (Random.Next() - 0.5) * 0.7;
		const double RestElevation = FMath::Lerp(-10.0, 34.0, Up01) + (Random.Next() - 0.5) * 16.0;
		const double LengthCells = FMath::Lerp(LimbLengthCells.Y, LimbLengthCells.X, FMath::Pow(Up01, 0.8)) * FMath::Lerp(0.8, 1.15, Random.Next());
		const double Thickness = FMath::Lerp(0.2, 0.1, Up01) * FMath::Lerp(0.85, 1.2, Random.Next());
		// Low in the crown some limbs are only dead stubs: short, and bare.
		const bool bSnag = Random.Next() < 0.3 && Up01 < 0.45;

		const double Open = Ease((Grow - (0.35 + 0.04 * J)) / 0.3);
		const double LimbDecay = FMath::Clamp((Decay - 0.12 - 0.02 * J) / 0.4, 0.0, 1.0);
		const double AttachHeight = FMath::Max(HeightShare * Height, static_cast<double>(MinLimbHeight));
		const double Length = CellSize * LengthCells * Open * FMath::Lerp(0.45, 1.0, Size) * (bSnag ? 0.3 : 1.0);
		Out.LimbWither[J] = static_cast<float>(LimbDecay);
		Out.BoughWither[J] = static_cast<float>(BoughDecay);

		if (Length < 2.0 || AttachHeight > Height * 0.99)
		{
			Out.Limbs[J] = Hidden;
			Out.Boughs[J] = Hidden;
			continue;
		}

		// A limb starts folded up against the trunk and swings out; a dying one sags a little, no more.
		const double Elevation = FMath::DegreesToRadians(FMath::Lerp(82.0, RestElevation, Open) - LimbDecay * 18.0);
		const FVector Direction(FMath::Cos(Yaw) * FMath::Cos(Elevation), FMath::Sin(Yaw) * FMath::Cos(Elevation), FMath::Sin(Elevation));
		const FVector Attach = Base + Up * AttachHeight;
		const double Girth = Width * Thickness;
		Out.Limbs[J] = FTransform(FRotationMatrix::MakeFromZ(Direction).ToQuat(),
			Attach + Direction * (Length * 0.5), FVector(Girth / 100.0, Girth / 100.0, Length / 100.0));

		// Its needles: one flat spray lying along the limb and past its tip. Dying, the spray hangs, then drops.
		const double BoughLength = Length * 1.15 * NeedleAmount;
		if (bSnag || BoughLength < 40.0)
		{
			Out.Boughs[J] = Hidden;
			continue;
		}
		const double BoughElevation = Elevation - FMath::DegreesToRadians(6.0 + BoughDecay * 45.0);
		const FVector BoughDirection(FMath::Cos(Yaw) * FMath::Cos(BoughElevation), FMath::Sin(Yaw) * FMath::Cos(BoughElevation), FMath::Sin(BoughElevation));
		const FVector Sideways(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0.0);
		const double BoughWidth = BoughLength * 0.8;
		Out.Boughs[J] = FTransform(FRotationMatrix::MakeFromZX(BoughDirection, Sideways).ToQuat(),
			Attach + Direction * (Length * 0.25) + BoughDirection * (BoughLength * 0.5) - FVector(0.0, 0.0, BoughDecay * BoughDecay * 150.0),
			FVector(BoughWidth / 100.0, BoughWidth / 100.0, BoughLength / 100.0));
	}
}

double AForestTrees::GetTrunkRadius(const FIntPoint& Cell) const
{
	const int32* Index = Live.Find(Cell);
	const UWorld* World = GetWorld();
	if (!Index || !Trees.IsValidIndex(*Index) || !World)
	{
		return 0.0;
	}
	const FTree& Tree = Trees[*Index];
	const double Grow = GrowSeconds > 0.f ? FMath::Clamp((World->GetTimeSeconds() - Tree.BirthTime) / GrowSeconds, 0.0, 1.0) : 1.0;
	FShape Look;
	Shape(Tree.Cell, Tree.ShownSize, Grow, 0.0, Look);
	// The trunk's mesh is 100 cm across at the root; above the flare it is about 0.7 of that.
	return Look.Trunk.GetScale3D().X * 50.0 * 0.7;
}

void AForestTrees::WriteTransforms(int32 Index, double Now)
{
	const FTree& Tree = Trees[Index];
	const double Grow = GrowSeconds > 0.f ? FMath::Clamp((Now - Tree.BirthTime) / GrowSeconds, 0.0, 1.0) : 1.0;
	double Decay = 0.0;
	if (Tree.DeathTime > 0.0)
	{
		Decay = WitherSeconds > 0.f ? FMath::Clamp((Now - Tree.DeathTime) / WitherSeconds, 0.0, 1.0) : 1.0;
	}

	FShape Look;
	Shape(Tree.Cell, Tree.ShownSize, Grow, Decay, Look);

	// Each piece tells the bark how far gone it is (float 5) and how thick and long it currently is (6, 7).
	Trunks->UpdateInstanceTransform(Index, Look.Trunk, false, false, true);
	Trunks->SetCustomDataValue(Index, 5, Look.TrunkWither, false);
	Trunks->SetCustomDataValue(Index, 6, static_cast<float>(Look.Trunk.GetScale3D().X * 100.0), false);
	Trunks->SetCustomDataValue(Index, 7, static_cast<float>(Look.Trunk.GetScale3D().Z * 100.0), false);
	for (int32 J = 0; J < LimbsPerTree; ++J)
	{
		const int32 Piece = Index * LimbsPerTree + J;
		Limbs->UpdateInstanceTransform(Piece, Look.Limbs[J], false, false, true);
		Limbs->SetCustomDataValue(Piece, 5, Look.LimbWither[J], false);
		Limbs->SetCustomDataValue(Piece, 6, static_cast<float>(Look.Limbs[J].GetScale3D().X * 100.0), false);
		Limbs->SetCustomDataValue(Piece, 7, static_cast<float>(Look.Limbs[J].GetScale3D().Z * 100.0), false);
		Needles->UpdateInstanceTransform(Piece, Look.Boughs[J], false, false, true);
		Needles->SetCustomDataValue(Piece, 0, Look.BoughWither[J], false);
	}
	for (int32 B = 0; B < BrushInstances.Num() && B < Look.Brush.Num(); ++B)
	{
		BrushInstances[B]->UpdateInstanceTransform(Index, Look.Brush[B], false, false, true);
		BrushInstances[B]->SetCustomDataValue(Index, 0, Look.BrushWither, false);
	}
}

void AForestTrees::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const double Now = GetWorld()->GetTimeSeconds();
	const double Blend = FMath::Clamp(static_cast<double>(DeltaSeconds) * AgeEaseSpeed, 0.0, 1.0);
	bool bChanged = false;

	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		FTree& Tree = Trees[Index];
		if (!Tree.bUsed)
		{
			continue;
		}
		if (Tree.DeathTime > 0.0)
		{
			if (Now - Tree.DeathTime >= WitherSeconds)
			{
				Release(Index);
				bChanged = true;
				continue;
			}
		}
		else
		{
			// Growing older is gradual, not a step every generation.
			const double Wanted = SizeForAge(Tree.Born);
			const bool bSettled = FMath::IsNearlyEqual(Tree.ShownSize, Wanted, 0.0005) && Now - Tree.BirthTime > GrowSeconds + 0.1;
			if (bSettled)
			{
				continue;
			}
			Tree.ShownSize += (Wanted - Tree.ShownSize) * Blend;
		}
		WriteTransforms(Index, Now);
		bChanged = true;
	}

	if (bChanged)
	{
		Trunks->MarkRenderStateDirty();
		Limbs->MarkRenderStateDirty();
		Needles->MarkRenderStateDirty();
		for (UInstancedStaticMeshComponent* Component : BrushInstances)
		{
			Component->MarkRenderStateDirty();
		}
	}

	// The scenery forest follows the walker and the edge of the space, a few times a second at most.
	if (BeyondRangeCells > 0 && Now - LastBeyondTime > 0.35)
	{
		FIntPoint Centre = BeyondCentre;
		if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			const FVector Location = Pawn->GetActorLocation();
			Centre = FIntPoint(FMath::FloorToInt32(Location.X / Forest::CellSize), FMath::FloorToInt32(Location.Y / Forest::CellSize));
		}
		const bool bWalkedFar = FMath::Abs(Centre.X - BeyondCentre.X) + FMath::Abs(Centre.Y - BeyondCentre.Y) >= 2;
		if (bBeyondDirty || bWalkedFar)
		{
			BeyondCentre = Centre;
			bBeyondDirty = false;
			LastBeyondTime = Now;
			RebuildBeyond();
		}
	}
}

void AForestTrees::RebuildBeyond()
{
	BeyondTrunks->ClearInstances();
	BeyondLimbs->ClearInstances();
	BeyondNeedles->ClearInstances();

	const UForestLink* Link = GetGameInstance() ? GetGameInstance()->GetSubsystem<UForestLink>() : nullptr;
	if (!Link || !Link->GetSpace().bValid)
	{
		return;
	}
	const FForestSpace& Space = Link->GetSpace();

	TArray<FTransform> TrunkTransforms;
	TArray<FTransform> LimbTransforms;
	TArray<FTransform> BoughTransforms;
	FShape Look;

	for (int32 Y = BeyondCentre.Y - BeyondRangeCells; Y <= BeyondCentre.Y + BeyondRangeCells; ++Y)
	{
		for (int32 X = BeyondCentre.X - BeyondRangeCells; X <= BeyondCentre.X + BeyondRangeCells; ++X)
		{
			// Only where nothing real can stand: a full cell beyond the edge. The fog is solid there.
			if (Space.Contains(X + 0.5, Y + 0.5, -1.0))
			{
				continue;
			}
			const FIntPoint Cell(X, Y);
			FCellRandom Random(FIntPoint(X * 7 + 3, Y * 13 - 5));
			if (Random.Next() > BeyondDensity)
			{
				continue;
			}
			Shape(Cell, FMath::Lerp(0.35, 1.0, Random.Next()), 1.0, 0.0, Look);
			TrunkTransforms.Add(Look.Trunk);
			for (int32 J = 0; J < LimbsPerTree; ++J)
			{
				if (!Look.Limbs[J].GetScale3D().IsNearlyZero())
				{
					LimbTransforms.Add(Look.Limbs[J]);
				}
				if (!Look.Boughs[J].GetScale3D().IsNearlyZero())
				{
					BoughTransforms.Add(Look.Boughs[J]);
				}
			}
		}
	}

	if (TrunkTransforms.Num() > 0)
	{
		BeyondTrunks->AddInstances(TrunkTransforms, false, false);
	}
	if (LimbTransforms.Num() > 0)
	{
		BeyondLimbs->AddInstances(LimbTransforms, false, false);
	}
	if (BoughTransforms.Num() > 0)
	{
		BeyondNeedles->AddInstances(BoughTransforms, false, false);
	}
}

int32 AForestTrees::Hang(const FVector& Ceiling, double Scale, const FVector& Centre)
{
	if (Hung.Num() == 0)
	{
		// The same three meshes as the scenery beyond the edge, and its plain dark materials: seen from below,
		// against a lit ceiling, they are shapes more than surfaces.
		for (UInstancedStaticMeshComponent* Like : { BeyondTrunks.Get(), BeyondLimbs.Get(), BeyondNeedles.Get() })
		{
			UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetCanEverAffectNavigation(false);
			Component->SetStaticMesh(Like->GetStaticMesh());
			Component->SetNumCustomDataFloats(Like->NumCustomDataFloats);
			Component->SetupAttachment(Trunks);
			Component->RegisterComponent();
			Component->SetMaterial(0, Like->GetMaterial(0));
			Hung.Add(Component);
		}
	}
	Unhang();

	// A tree in the forest becomes a tree on the ceiling: moved so Centre is the origin, shrunk, turned over.
	const FTransform ToOrigin(FQuat::Identity, -Centre, FVector::OneVector);
	const FTransform Over(FQuat(FVector::ForwardVector, UE_DOUBLE_PI), Ceiling, FVector(Scale));
	TArray<FTransform> TrunkTransforms;
	TArray<FTransform> LimbTransforms;
	TArray<FTransform> BoughTransforms;
	FShape Look;
	for (const TPair<FIntPoint, int32>& Pair : Live)
	{
		Shape(Pair.Key, SizeForAge(Trees[Pair.Value].Born), 1.0, 0.0, Look);
		TrunkTransforms.Add(Look.Trunk * ToOrigin * Over);
		for (int32 J = 0; J < LimbsPerTree; ++J)
		{
			if (!Look.Limbs[J].GetScale3D().IsNearlyZero())
			{
				LimbTransforms.Add(Look.Limbs[J] * ToOrigin * Over);
			}
			if (!Look.Boughs[J].GetScale3D().IsNearlyZero())
			{
				BoughTransforms.Add(Look.Boughs[J] * ToOrigin * Over);
			}
		}
	}
	if (TrunkTransforms.Num() > 0)
	{
		Hung[0]->AddInstances(TrunkTransforms, false, true);
	}
	if (LimbTransforms.Num() > 0)
	{
		Hung[1]->AddInstances(LimbTransforms, false, true);
	}
	if (BoughTransforms.Num() > 0)
	{
		Hung[2]->AddInstances(BoughTransforms, false, true);
	}
	return TrunkTransforms.Num();
}

void AForestTrees::Unhang()
{
	for (UInstancedStaticMeshComponent* Component : Hung)
	{
		if (Component)
		{
			Component->ClearInstances();
		}
	}
}

void AForestTrees::HandleSnapshot(const FForestSnapshot& Snapshot)
{
	const double Now = GetWorld()->GetTimeSeconds();

	// Clear everything, then load: no withering for a forest that is being replaced.
	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		if (Trees[Index].bUsed)
		{
			Release(Index);
		}
	}
	Live.Reset();
	Forgotten.Reset();
	SpeciesHue = Snapshot.SpeciesHue;
	Gen = Snapshot.Gen;

	for (const FForestCell& Cell : Snapshot.Cells)
	{
		// Already standing: no sprouting.
		Plant(Cell, Now - GrowSeconds - 1.0, true);
	}
	for (const TPair<FIntPoint, int32>& Pair : Live)
	{
		WriteTransforms(Pair.Value, Now);
	}
	Trunks->MarkRenderStateDirty();
	Limbs->MarkRenderStateDirty();
	Needles->MarkRenderStateDirty();
	for (UInstancedStaticMeshComponent* Component : BrushInstances)
	{
		Component->MarkRenderStateDirty();
	}
	bBeyondDirty = true;
}

void AForestTrees::HandleDiff(int32 InGen, const TArray<FIntPoint>& Deaths, const TArray<FForestCell>& Births)
{
	const double Now = GetWorld()->GetTimeSeconds();
	Gen = InGen;
	// Deaths first, then births: the protocol's order.
	for (const FIntPoint& Cell : Deaths)
	{
		Kill(Cell, Now);
	}
	for (const FForestCell& Cell : Births)
	{
		Plant(Cell, Now, false);
	}
}

void AForestTrees::HandleSpace(const FForestSpace& Space)
{
	// The edge moved: the scenery beyond it has to follow.
	bBeyondDirty = true;
}

void AForestTrees::HandleSpecies(int32 Id, float Hue)
{
	SpeciesHue.Add(Id, Hue);
}

void AForestTrees::HandleForget(int32 Id)
{
	Forgotten.Add(Id);
	for (const TPair<FIntPoint, int32>& Pair : Live)
	{
		if (Trees[Pair.Value].Species == Id)
		{
			WriteData(Pair.Value);
		}
	}
}
