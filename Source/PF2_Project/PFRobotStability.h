#pragma once

#include "CoreMinimal.h"

// Measurements from the physical pose, in level world axes with procedural lean removed.
struct FPFRobotStance
{
	FVector Ankle[2] = {};
	FVector Hand[2] = {};
	FVector Angles[2] = {}; // normalized pitch, splay and knee flexion
	FVector Overhang = FVector::ZeroVector;
	FVector Edge = FVector::ZeroVector;
	double Footing = 0.;
	double LandingSpeed = 0.;
	int32 Support = INDEX_NONE;
	bool bBendOnly = false;
	uint8 Contacts = 0;
	uint8 Planted = 0;
};

struct FPFRobotStability
{
	// Horizontal vectors in world coordinates. Magnitude is degrees or degrees/sec.
	FVector Lean = FVector::ZeroVector;
	FVector Rate = FVector::ZeroVector;
	double Posture = 0.;
	double Shock = 0.;
	bool Step(const FPFRobotStance& Stance, double Dt);
	void RotateSamples(const FQuat& Delta);

private:
	struct FSample
	{
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector Sample(const FVector& Current, double Dt, bool bSeed);
	};
	FSample Legs[2], Hands[2], Angles[2];
	int32 LastSupport = INDEX_NONE;
	uint8 LastPlanted = 0;
	bool bInitialized = false;
};
