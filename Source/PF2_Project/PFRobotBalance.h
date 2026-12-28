#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "PFRobotBalance.generated.h"

struct FPFSupportArea
{
	TArray<FVector> Boundary;
	double Margin = 0.; // cm in XY, positive inside, negative outside
	double PlaneZ = 0.; // mean contact height for the on-screen plumb line
};

// World axes relative to the rig origin. No forces or pose corrections.
USTRUCT()
struct FPFRobotBalance
{
	GENERATED_BODY()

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
