#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PFRobotBalance.h"
#include "PFRobotStability.h"
#include "PFRobotGrounding.generated.h"

class USkeletalMeshComponent;

// Coordinates the entire rig after Chaos has solved the joint drives.
UCLASS()
class UPFRobotGrounding : public UActorComponent
{
	GENERATED_BODY()

public:
	UPFRobotGrounding();
	bool Initialize(USkeletalMeshComponent* Mesh);
	void Reset(bool bUseGround);
	void PrepareInput(bool bRight, bool bLifting, bool bPitching);
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

	bool IsEnabled() const { return bGround; }
	bool HasFallen() const { return Balance.Stability == EPFRobotStability::Fallen; }
	void ToggleFalls();
	bool BothDown() const { return Feet[0].bDown && Feet[1].bDown; }
	bool IsFootDown(int32 Side) const { return Feet[Side].bDown; }
	void TurnBody(float Degrees);
	int32 SupportIndex() const { return Support; }
	FVector SolePosition(int32 Index) const;
	FVector SurfaceNormal(int32 Index) const { return Feet[Index].Normal; }
	FTransform SoleLocal(int32 Index) const;
	void SetBendOnly(bool bEnabled);
	float Clearance(int32 Index) const { return Feet[Index].Gap; }
	float Slip() const;
	float Travel() const;
	const TCHAR* ContactName() const;
	const FPFRobotBalance& GetBalance() const { return Balance; }

private:
	struct FFoot
	{
		FName Bone;
		FTransform Box;
		FVector HalfSize;
		FVector Normal = FVector::UpVector;
		FVector ContactOffset = FVector::ZeroVector;
		float Gap = 0.f;
		bool bDown = false;
		ECollisionResponse StaticResponse = ECR_Block;
	};
	struct FSurface
	{
		struct FSample
		{
			FVector Point = FVector::ZeroVector;
			double Lift = -BIG_NUMBER;
		};
		FSample Samples[9];
		double Lift = -BIG_NUMBER;
		FVector Normal = FVector::UpVector;
		FVector ContactOffset = FVector::ZeroVector;
		bool Found() const { return Lift > -BIG_NUMBER; }
	};
	FSurface Probe(int32 Index, FVector Offset, double Drop) const;
	FVector ContactPosition(int32 Index) const;
	void Plant(int32 Index, FVector Position);
	void MoveRig(FVector Delta);
	void MeasureBalance(const FSurface (&Ground)[2], double VerticalCorrection);
	void ApplyLean();
	void UpdateStability(const FSurface (&Ground)[2], double VerticalCorrection, double LandingSpeed, double Dt);
	void StartFall();
	FPFRobotStability Stability;
	bool bFallsEnabled = false;
	void MeasureFoot(const FSurface& Surface, double VerticalCorrection, TArray<FVector_NetQuantize10>& Outline) const;
	FPFRobotBalance Balance;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Robot;
	FFoot Feet[2];
	FVector Start = FVector::ZeroVector;
	FQuat StartRotation = FQuat::Identity;
	FVector Anchor = FVector::ZeroVector;
	int32 Support = INDEX_NONE;
	double VerticalSpeed = 0.;
	bool bGround = true;
	bool bBendOnly = false;
};
