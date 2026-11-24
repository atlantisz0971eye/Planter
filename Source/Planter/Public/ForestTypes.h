// Shared data types for the forest client. The mind server (forest/server.js) owns every rule;
// these structs only mirror what it streams (see forest/PROTOCOL.md).

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogForest, Log, All);

namespace Forest
{
	/** One server cell in centimetres. Everything visual scales from this. */
	inline constexpr double CellSize = 150.0;

	/** Walking speed in cells per second. The server's planting rules assume exactly this. */
	inline constexpr double WalkSpeed = 3.0;

	/** Server grid coordinates (y down) map straight onto UE X/Y: no flip needed. */
	inline FVector ToWorld(double X, double Y, double Z = 0.0)
	{
		return FVector(X * CellSize, Y * CellSize, Z);
	}
}

/** [x, y, born, h, a, w, species, seed] */
struct FForestCell
{
	int32 X = 0;
	int32 Y = 0;
	int32 Born = 0;
	float H = 0.f;
	float A = 0.f;
	float W = 1.f;
	int32 Species = 0;
	int32 Seed = 0;
};

/** The wall: 64 radii around a fixed centre, linearly interpolated between samples. */
struct FForestSpace
{
	bool bValid = false;
	double Cx = 0.5;
	double Cy = 0.5;
	TArray<double> R;
	double REq = 0.0;
	double Min = 0.0;
	double Max = 0.0;
	double Pressure = 0.0;
	double Spread = 0.0;

	/** Wall radius (cells) in direction Theta = atan2(dy, dx). */
	double WallAt(double Theta) const;

	/** True when (X, Y) is inside the wall by at least Margin cells. Always true before the first space arrives. */
	bool Contains(double X, double Y, double Margin = 0.0) const;
};

struct FForestDoor
{
	double X = 0.0;
	double Y = 0.0;
	/** 0..1, how far the door has appeared. 0 means it is gone. */
	double M = 0.0;
	bool bJumped = false;
	double JumpX = 0.0;
	double JumpY = 0.0;
};

struct FForestMind
{
	int32 Gen = 0;
	double P = 0.0;
	double A = 0.0;
	double D = 0.0;
	double Danger = 0.0;
	FString Mode;
};

struct FForestPlayerPose
{
	double X = 0.5;
	double Y = 0.5;
	double H = 0.0;
	bool bBlocked = false;
	bool bWall = false;
};

struct FForestLawChange
{
	int32 Gen = 0;
	FString Lever;
	double From = 0.0;
	double To = 0.0;
	FString Because;
};

struct FForestOver
{
	bool bValid = false;
	FString Reason;
	int32 Gen = 0;
	int32 Seconds = 0;
	int32 Distance = 0;
	double Peak = 0.0;
	int32 PlantedHuman = 0;
	int32 PlantedAi = 0;
	int32 RescueTries = 0;
	int32 RescueFreed = 0;
	int32 RescueFailed = 0;
	int32 Pushes = 0;
	int32 Blocked = 0;
	double MindP = 0.0;
	double MindA = 0.0;
	double MindD = 0.0;
	double MindFrus = 0.0;

	/** Only present when the walk ended at the door. */
	bool bHasLaw = false;
	TArray<FForestLawChange> History;
	int32 ImpJumps = 0;
	TArray<double> PBirth;
	TArray<double> PSurvive;
};

struct FForestSnapshot
{
	int32 Gen = 0;
	TArray<FForestCell> Cells;
	FForestSpace Space;
	FForestDoor Door;
	FForestOver Over;
	FForestPlayerPose Player;
	/** species id -> hue (0..1) */
	TMap<int32, float> SpeciesHue;
};
