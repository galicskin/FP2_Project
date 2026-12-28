#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/Interface.h"
#include "PFRobotHandTarget.generated.h"

class APFRobotTestPawn;

UINTERFACE(BlueprintType)
class UPFRobotHandTarget : public UInterface
{
	GENERATED_BODY()
};

// Called on the physical rig's authority, once per contact and once on release.
class PF2_PROJECT_API IPFRobotHandTarget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Robot")
	void RobotHandContact(APFRobotTestPawn* Robot, bool bRightHand, bool bPressed);
};

// A non-blocking target on the robot test deck.
UCLASS()
class APFRobotHandPad : public AActor, public IPFRobotHandTarget
{
	GENERATED_BODY()
public:
	APFRobotHandPad();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void RobotHandContact_Implementation(APFRobotTestPawn* Robot, bool bRightHand, bool bPressed) override;
	bool IsPressed() const { return PressedHands != 0; }

private:
	UFUNCTION()
	void RefreshPad();

	UPROPERTY(ReplicatedUsing=RefreshPad)
	uint8 PressedHands = 0;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Face;
	UPROPERTY()
	TObjectPtr<class UMaterialInterface> IdleMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> ActiveMaterial;
};
