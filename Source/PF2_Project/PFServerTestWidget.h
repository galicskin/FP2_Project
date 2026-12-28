#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PFOnlineTypes.h"
#include "PFServerTestWidget.generated.h"

class UButton;
class UEditableTextBox;
class UPFOnlineSubsystem;
class UTextBlock;

UCLASS()
class PF2_PROJECT_API UPFServerTestWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION()
	void HandleCreateLobbyClicked();

	UFUNCTION()
	void HandleFindLobbiesClicked();

	UFUNCTION()
	void HandleJoinLobbyByIdClicked();

	UFUNCTION()
	void HandleQuitGameClicked();

	UFUNCTION()
	void HandleStartGameClicked();

	UFUNCTION()
	void HandleStartRobotClicked();

	void StartTest(bool bRobot);

	UFUNCTION()
	void HandleServiceStateChanged(EPFOnlineServiceState State);

	UFUNCTION()
	void HandleLobbyCreated(FPFOnlineResult Result, FPFLobbySummary Lobby);

	UFUNCTION()
	void HandleLobbySearchCompleted(FPFOnlineResult Result, const TArray<FPFLobbySummary>& Lobbies);

	UFUNCTION()
	void HandleLobbyJoined(FPFOnlineResult Result, FPFLobbySummary Lobby);

	UFUNCTION()
	void HandleLobbyMembersChanged(const TArray<FPFUserId>& Members);

	UFUNCTION()
	void HandleOnlineError(FPFOnlineResult Result);

	void BindOnlineEvents();
	void UnbindOnlineEvents();
	void EnsureDirectJoinPanel();
	void EnsureJoinLobbyButtonLabel();
	void EnsureLobbyMembersPanel();
	void EnsureStartGameButton();
	void EnsureQuitGameButton();
	void ConfigureMouseInput();
	void UpdateLobbyMembers(const TArray<FPFUserId>& Members);
	void UpdateLobbyStatus();
	void UpdateStartGameButton();
	void HandleImmediateResult(const FPFOnlineResult& Result, const FText& PendingMessage);
	void SetStatus(const FText& Message);
	static FText DescribeResult(const FPFOnlineResult& Result);
	static FText DescribeServiceState(EPFOnlineServiceState State);

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CreateLobbyButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> FindLobbyButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UEditableTextBox> LobbyIdInput;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> JoinLobbyButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> QuitGameButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> StartGameButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> StartRobotButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LobbyMembersText;

	UPROPERTY(Transient)
	TObjectPtr<UPFOnlineSubsystem> OnlineSubsystem;
};
