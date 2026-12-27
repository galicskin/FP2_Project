#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "PFRobotTestPawn.generated.h"

class UCameraComponent;
class USkeletalMeshComponent;

struct FPFLegAngles
{
	float HipY = 0.f;
	float Splay = 0.f;
	float Thigh = 0.f;
	float Knee = 0.f;
};

// Suspended joint test. Arm drives keep the hands clear of the legs.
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

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<USkeletalMeshComponent> Robot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UCameraComponent> Camera;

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

private:
	enum class EDriveMode { Combined, Hip, Thigh };
	EDriveMode Mode = EDriveMode::Combined;
	bool bReady = false;
	bool bRight = false;
	bool bSideCamera = false;
	FPFLegAngles Targets[2];
	void UpdateCamera();
	bool InitializePhysics();
	void DriveLeg(bool bRightLeg);
};
