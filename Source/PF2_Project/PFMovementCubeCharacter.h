#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "PFMovementCubeCharacter.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

UCLASS()
class PF2_PROJECT_API APFMovementCubeCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	APFMovementCubeCharacter();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PawnClientRestart() override;

protected:
	virtual void PossessedBy(AController* NewController) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

private:
	void MoveForward(float Value);
	void MoveRight(float Value);
	FString ResolvePlayerDisplayName() const;
	void RefreshPlayerNameLabel();
	void UpdateLabelFacingCamera();

	UFUNCTION()
	void OnRep_PlayerDisplayName();

	UPROPERTY(VisibleAnywhere, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> CubeVisual;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, Category = "Identity")
	TObjectPtr<UTextRenderComponent> PlayerNameLabel;

	UPROPERTY(ReplicatedUsing = OnRep_PlayerDisplayName)
	FString PlayerDisplayName;
};
