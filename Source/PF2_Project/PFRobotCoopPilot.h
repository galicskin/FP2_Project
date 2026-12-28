#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "PFRobotBalance.h"
#include "PFRobotCoopPilot.generated.h"

class APFRobotTestPawn;
class UCameraComponent;
class UPoseableMeshComponent;

USTRUCT()
struct FPFRobotFrame
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 Origin = FVector::ZeroVector;

	UPROPERTY()
	FRotator Facing = FRotator::ZeroRotator;

	UPROPERTY()
	TArray<FRotator> Bones;

	UPROPERTY()
	float Travel = 0.f;

	UPROPERTY()
	float LeftKnee = 0.f;

	UPROPERTY()
	float RightKnee = 0.f;

	UPROPERTY()
	int8 Support = -1;

	UPROPERTY()
	bool bBothDown = false;

	UPROPERTY()
	bool bPaired = false;

	UPROPERTY()
	float ArmRaise = 0.f;

	UPROPERTY()
	float ArmSpread = 0.f;

	UPROPERTY()
	float Elbow = 0.f;

	UPROPERTY()
	float Grip = 0.f;

	UPROPERTY()
	bool bContact = false;

	UPROPERTY()
	FPFRobotBalance Balance;
};

// Each connection owns one input/camera pawn. Only the server owns the physical rig.
UCLASS()
class APFRobotCoopPilot : public APawn
{
	GENERATED_BODY()
public:
	APFRobotCoopPilot();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void AttachToRig(APFRobotTestPawn* Rig, bool bGuest);
	bool IsRightSide() const { return bRightSide; }
	uint8 GetRemoteKeys() const;
	bool IsGripHeld() const { return (GetRemoteKeys() & GripBit) != 0; }
	const FPFRobotFrame& GetFrame() const { return Frame; }

private:
	UFUNCTION(Server, Unreliable)
	void ServerSetKeys(uint8 Keys, uint16 Sequence, uint16 MouseX, uint16 MouseY);

	UFUNCTION(Server, Reliable)
	void ServerToggleArm();

	UFUNCTION(Server, Reliable)
	void ServerGripEdge(uint8 Keys, uint16 Sequence, uint16 MouseX, uint16 MouseY);

	void CaptureFrame();
	void DisplayFrame(float DeltaSeconds);
	void UpdateView();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> Display;

	UPROPERTY(Transient)
	TObjectPtr<APFRobotTestPawn> ServerRig;

	UPROPERTY(Replicated)
	FPFRobotFrame Frame;

	UPROPERTY(Replicated)
	bool bRightSide = false;

	bool bSideCamera = false;
	uint8 LastKeys = 0;
	uint16 KeySequence = 0;
	static constexpr uint8 GripBit = 0x40;
	uint16 MouseTotalX = 0;
	uint16 MouseTotalY = 0;
	FVector2D PendingMouse = FVector2D::ZeroVector;
	double LastInputTime = -1.0;
};
