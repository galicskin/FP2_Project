#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "PFRobotTestPawn.generated.h"

class UCameraComponent;
class UCurveFloat;
class USkeletalMeshComponent;
class UPFRobotGrounding;
class APFRobotCoopPilot;

struct FPFRobotInput
{
	enum : uint8 { Forward = 1, Back = 2, Left = 4, Right = 8, Bend = 16, Fold = 32, Grip = 64, HoldMask = Bend | Fold | Grip };
	static uint8 Read(const APlayerController& PC);
};

// Each motor keeps its own clock, even when two axes share a curve asset.
struct FPFRobotStroke
{
	float Start = 0.f;
	float Goal = 0.f;
	float Elapsed = 0.f;
	float TimeScale = 0.f;

	void Stop() { TimeScale = 0.f; }
	float Advance(float Current, float Target, float Range, const UCurveFloat* Curve, float Dt);
};

struct FPFRobotSideMotion
{
	FPFRobotStroke Hip, Thigh, Splay, Knee, Raise, Spread, Elbow, Grip;
	float TurnPhase = 0.f;
	float AimRaise = 0.f;
	float AimSpread = 0.f;
};

struct FPFLegAngles
{
	float HipY = 0.f;
	float Splay = 0.f;
	float Thigh = 0.f;
	float Knee = 0.f;
	float Yaw = 0.f; // Signed A/D heading relative to the body. Positive turns right.
};

struct FPFArmState
{
	float Raise = 0.f;
	float Spread = 0.f;
	float Elbow = 2.f;
	float Grip = 0.f;
	bool bFolding = false;
	bool bClosing = false;
	TWeakObjectPtr<AActor> Contact;
};

// Game v02 manual joint control with a switchable suspended test stand.
UCLASS()
class PF2_PROJECT_API APFRobotTestPawn : public APawn
{
	GENERATED_BODY()

public:
	APFRobotTestPawn();
	virtual void Tick(float DeltaSeconds) override;
	bool IsRigReady() const { return bReady; }
	bool IsRightSelected() const { return bRight; }
	const TCHAR* GetDriveModeName() const;
	const FPFLegAngles& GetTarget(bool bRightLeg) const { return Targets[bRightLeg ? 1 : 0]; }
	const FPFLegAngles& GetManualPose(bool bRightLeg) const { return ManualPose[bRightLeg ? 1 : 0]; }
	FPFLegAngles ReadAngles(bool bRightLeg) const;
	FVector ReadFootPosition(bool bRightLeg) const;
	UPFRobotGrounding* GetGrounding() const { return Grounding; }
	USkeletalMeshComponent* GetRobotMesh() const { return Robot; }
	void AssignPilot(bool bRightLeg, APFRobotCoopPilot* Pilot);
	bool HasPilot(bool bRightLeg) const;
	const FPFArmState& GetArm(bool bRightArm) const { return Arms[bRightArm ? 1 : 0]; }
	void AimArm(bool bRightArm, float MouseX, float MouseY);
	FVector GetViewOrigin() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<USkeletalMeshComponent> Robot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPFRobotGrounding> Grounding;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Motion", meta=(ClampMin="0.1", ClampMax="3.0"))
	float MotionRate = 1.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> StrideCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> SplayCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> KneeBendCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> KneeExtendCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> ShoulderCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> ElbowBendCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> ElbowExtendCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> GripCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Motion")
	TObjectPtr<UCurveFloat> ReleaseCurve;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Input", meta=(ClampMin="1.5", ClampMax="45"))
	float MaxSplayDegrees = 45.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Input", meta=(ClampMin="0.1"))
	float TurnSecondsPer45 = .4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0.01"))
	float MouseDegreesPerUnit = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="105"))
	float MaxArmRaise = 105.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="55"))
	float MaxArmBack = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="70"))
	float MaxArmSpread = 70.f;

	// Inward travel from neutral, in degrees. Used when creating the shoulder constraints.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="60"))
	float MaxArmInward = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="84"))
	float FoldedElbow = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="4"))
	float ExtendedElbow = 2.f;

private:
	enum class EDriveMode { Combined, Hip, Thigh };
	EDriveMode Mode = EDriveMode::Combined;
	bool bReady = false;
	bool bRight = false;
	bool bSideCamera = false;
	bool bArmView = false;
	bool bCoop = false;
	TWeakObjectPtr<APFRobotCoopPilot> Pilots[2];
	void ApplyInput(bool bRightLeg, uint8 Keys, float DeltaSeconds);
	void Steer(uint8 LeftKeys, uint8 RightKeys, float DeltaSeconds);
	void UpdateLegs(uint8 LeftKeys, uint8 RightKeys, float DeltaSeconds);
	// Only input modifies this pose. IK offsets never feed back into the W/S or A/D strokes.
	FPFLegAngles ManualPose[2];
	FPFLegAngles Targets[2];
	FPFArmState Arms[2];
	FPFRobotSideMotion Motion[2];
	uint8 SuppressedHolds = 0;
	bool bParkedKnee = false;
	void ReadLocalAim(const APlayerController* PC, bool bRightArm, uint8 Keys);
	void UpdateArms(float DeltaSeconds);
	void DriveArm(bool bRightArm);
	void UpdateContact(bool bRightArm);
	void ReleaseContact(bool bRightArm);
	FVector LastNormals[2] = {FVector::UpVector, FVector::UpVector};
	FQuat LastMeshRotation[2] = {FQuat::Identity, FQuat::Identity};
	void ResetPose(bool bGround);
	void UpdateCamera();
	bool InitializePhysics(bool bRestore = false);
	void DriveLeg(bool bRightLeg);
};
