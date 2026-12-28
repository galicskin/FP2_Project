#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "PFRobotTestPawn.generated.h"

class UCameraComponent;
class USkeletalMeshComponent;
class UPFRobotGrounding;
class APFRobotCoopPilot;

struct FPFLegInput
{
	enum : uint8 { Forward = 1, Back = 2, Left = 4, Right = 8, Bend = 16, Extend = 32 };
	static uint8 Read(const APlayerController& PC);
};

struct FPFLegAngles
{
	float HipY = 0.f;
	float Splay = 0.f;
	float Thigh = 0.f;
	float Knee = 0.f;
};

struct FPFArmState
{
	float Raise = 0.f;
	float Spread = 0.f;
	float Elbow = 80.f;
	float Grip = 0.f;
	bool bExtended = false;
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
	FPFLegAngles ReadAngles(bool bRightLeg) const;
	FVector ReadFootPosition(bool bRightLeg) const;
	UPFRobotGrounding* GetGrounding() const { return Grounding; }
	USkeletalMeshComponent* GetRobotMesh() const { return Robot; }
	void AssignPilot(bool bRightLeg, APFRobotCoopPilot* Pilot);
	bool HasPilot(bool bRightLeg) const;
	const FPFArmState& GetArm(bool bRightArm) const { return Arms[bRightArm ? 1 : 0]; }
	void AimArm(bool bRightArm, float MouseX, float MouseY);
	void ToggleArm(bool bRightArm);
	void SetGrip(bool bRightArm, bool bClosing);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<USkeletalMeshComponent> Robot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPFRobotGrounding> Grounding;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Input", meta=(ClampMin="0.01"))
	float SecondsToEnd = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Input", meta=(ClampMin="0.01"))
	float KneeDegreesPerSecond = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Input", meta=(ClampMin="0.01"))
	float ExtendDegreesPerSecond = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Input", meta=(ClampMin="0.01"))
	float SplayDegreesPerSecond = 60.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Robot|Input", meta=(ClampMin="1.5", ClampMax="45"))
	float MaxSplayDegrees = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0.01"))
	float MouseDegreesPerUnit = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="105"))
	float MaxArmRaise = 105.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="55"))
	float MaxArmBack = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="70"))
	float MaxArmSpread = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="84"))
	float FoldedElbow = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0", ClampMax="4"))
	float ExtendedElbow = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="1"))
	float ElbowDegreesPerSecond = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Robot|Arms", meta=(ClampMin="0.1"))
	float GripPerSecond = 5.f;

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
	FPFLegAngles Targets[2];
	FPFArmState Arms[2];
	bool bArmDirty[2] = {true, true};
	void ReadLocalArm(const APlayerController* PC, bool bRightArm);
	void UpdateArms(float DeltaSeconds);
	void DriveArm(bool bRightArm);
	void UpdateContact(bool bRightArm);
	void ReleaseContact(bool bRightArm);
	FVector LastNormals[2] = {FVector::UpVector, FVector::UpVector};
	void ResetPose(bool bGround);
	void UpdateCamera();
	bool InitializePhysics();
	void DriveLeg(bool bRightLeg);
};
