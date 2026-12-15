#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "PFOnlineTypes.h"
#include "PFMovementPlayerController.generated.h"

class UPFMovementPauseMenu;
class UPFOnlineSubsystem;

UCLASS()
class PF2_PROJECT_API APFMovementPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	void ClosePauseMenu();
	void QuitGameFromMenu();
	void LeaveRoomFromMenu();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;

private:
	void TogglePauseMenu();
	void OpenPauseMenu();
	void OpenServerTestMap();

	UFUNCTION()
	void HandleLobbyLeft(FPFOnlineResult Result);

	UPROPERTY(Transient)
	TObjectPtr<UPFMovementPauseMenu> PauseMenu;

	UPROPERTY(Transient)
	TObjectPtr<UPFOnlineSubsystem> OnlineSubsystem;
};
