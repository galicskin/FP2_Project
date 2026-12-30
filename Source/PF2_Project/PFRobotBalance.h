#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "PFRobotBalance.generated.h"

struct FPFSupportArea
{
	TArray<FVector> Boundary;
	FVector Overhang = FVector::ZeroVector; // horizontal vector from closest support to COM outside the hull
	double Margin = 0.; // cm in XY, positive inside, negative outside
	double PlaneZ = 0.; // mean contact height for the on-screen plumb line
};

UENUM()
enum class EPFRobotStability : uint8
{
	Safe, Supported, Airborne, Recovering, Fallen
};

// World axes relative to the rig origin. Includes the authoritative gameplay state.
USTRUCT()
struct FPFRobotBalance
{
	GENERATED_BODY()

	UPROPERTY()
	EPFRobotStability Stability = EPFRobotStability::Safe;

	UPROPERTY()
	uint8 DangerPercent = 0;

	UPROPERTY()
	uint8 PosturePercent = 0;

	UPROPERTY()
	uint8 ShockPercent = 0;

	UPROPERTY()
	float LeanDegrees = 0.f;

	UPROPERTY()
	FVector_NetQuantize10 Center = FVector::ZeroVector;

	UPROPERTY()
	float MassKg = 0.f;

	UPROPERTY()
	TArray<FVector_NetQuantize10> Left;

	UPROPERTY()
	TArray<FVector_NetQuantize10> Right;

	static TArray<FVector> Hull(TArray<FVector> Points);
	FPFSupportArea Measure() const;
};
