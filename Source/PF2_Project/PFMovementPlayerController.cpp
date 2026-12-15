#include "PFMovementPlayerController.h"

#include "Blueprint/UserWidget.h"
#include "Components/InputComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PFMovementPauseMenu.h"
#include "PFOnlineSubsystem.h"

#define LOCTEXT_NAMESPACE "PFMovementPlayerController"

void APFMovementPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}

	OnlineSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPFOnlineSubsystem>() : nullptr;
	if (OnlineSubsystem)
	{
		OnlineSubsystem->OnLobbyLeft.AddUniqueDynamic(this, &ThisClass::HandleLobbyLeft);
	}

	FInputModeGameOnly InputMode;
	SetInputMode(InputMode);
	SetShowMouseCursor(false);
}

void APFMovementPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (OnlineSubsystem)
	{
		OnlineSubsystem->OnLobbyLeft.RemoveDynamic(this, &ThisClass::HandleLobbyLeft);
	}
	OnlineSubsystem = nullptr;
	PauseMenu = nullptr;

	Super::EndPlay(EndPlayReason);
}

void APFMovementPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	check(InputComponent);
	InputComponent->BindAction(TEXT("PauseMenu"), IE_Pressed, this, &ThisClass::TogglePauseMenu);
}

void APFMovementPlayerController::TogglePauseMenu()
{
	if (PauseMenu && PauseMenu->IsInViewport())
	{
		ClosePauseMenu();
	}
	else
	{
		OpenPauseMenu();
	}
}

void APFMovementPlayerController::OpenPauseMenu()
{
	if (!IsLocalController())
	{
		return;
	}

	if (!PauseMenu)
	{
		PauseMenu = CreateWidget<UPFMovementPauseMenu>(this, UPFMovementPauseMenu::StaticClass());
	}
	if (!PauseMenu)
	{
		return;
	}

	PauseMenu->SetStatus(FText::GetEmpty());
	PauseMenu->AddToViewport(100);

	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(PauseMenu->TakeWidget());
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);
	SetShowMouseCursor(true);
	SetIgnoreMoveInput(true);
	SetIgnoreLookInput(true);
}

void APFMovementPlayerController::ClosePauseMenu()
{
	if (PauseMenu)
	{
		PauseMenu->RemoveFromParent();
	}

	FInputModeGameOnly InputMode;
	SetInputMode(InputMode);
	SetShowMouseCursor(false);
	ResetIgnoreMoveInput();
	ResetIgnoreLookInput();
}

void APFMovementPlayerController::QuitGameFromMenu()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void APFMovementPlayerController::LeaveRoomFromMenu()
{
	if (!OnlineSubsystem)
	{
		OpenServerTestMap();
		return;
	}
	if (!OnlineSubsystem->GetCurrentLobby().LobbyId.IsValid())
	{
		OpenServerTestMap();
		return;
	}

	if (PauseMenu)
	{
		PauseMenu->SetStatus(LOCTEXT("LeavingRoom", "방에서 나가는 중..."));
	}

	const FPFOnlineResult Result = OnlineSubsystem->LeaveLobby();
	if (!Result.bSuccess)
	{
		if (PauseMenu)
		{
			PauseMenu->SetStatus(LOCTEXT("LeaveRoomFailed", "방 나가기에 실패했습니다."));
		}
	}
}

void APFMovementPlayerController::HandleLobbyLeft(const FPFOnlineResult Result)
{
	if (Result.bSuccess)
	{
		OpenServerTestMap();
	}
	else if (PauseMenu)
	{
		PauseMenu->SetStatus(LOCTEXT("LeaveRoomFailed", "방 나가기에 실패했습니다."));
	}
}

void APFMovementPlayerController::OpenServerTestMap()
{
	ClosePauseMenu();
	UGameplayStatics::OpenLevel(this, TEXT("/Game/ServerTest/L_ServerTest"), true);
}

#undef LOCTEXT_NAMESPACE
