#include "PFOnlineSubsystem.h"

#include "PFOnlineProvider.h"
#include "PFOnlineSteamProvider.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "OnlineSubsystem.h"

void UPFOnlineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    TravelExecutor = [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this)](
        const FString& Url, const bool bServerTravel)
    {
        if (!WeakThis.IsValid() || !WeakThis->GetWorld())
        {
            return false;
        }
        if (bServerTravel)
        {
            return WeakThis->GetWorld()->ServerTravel(Url, true);
        }
        if (APlayerController* PlayerController = WeakThis->GetWorld()->GetFirstPlayerController())
        {
            PlayerController->ClientTravel(Url, TRAVEL_Absolute);
            return true;
        }
        return false;
    };
    InstallProvider(MakeShared<FPFOnlineSteamProvider>(IOnlineSubsystem::Get(FName(TEXT("Steam")))));
}

void UPFOnlineSubsystem::Deinitialize()
{
    ResetProvider();
    Super::Deinitialize();
}

void UPFOnlineSubsystem::InstallProvider(TSharedPtr<IPFOnlineProvider> InProvider)
{
    ResetProvider();
    Provider = MoveTemp(InProvider);
    bAcceptCallbacks = Provider.IsValid();
    ServiceState = Provider.IsValid() && Provider->IsAvailable()
        ? EPFOnlineServiceState::Ready
        : EPFOnlineServiceState::Unavailable;
    OnServiceStateChanged.Broadcast(ServiceState);

    if (Provider)
    {
        const uint32 Generation = LifecycleGeneration;
        Provider->SetInviteAcceptedHandler(
            [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](
                const FPFOnlineResult& Result, const FPFLobbySummary& Lobby)
            {
                if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
                {
                    return;
                }
                if (Result.bSuccess)
                {
                    WeakThis->CurrentLobby = Lobby;
                }
                else
                {
                    WeakThis->OnOnlineError.Broadcast(Result);
                }
                WeakThis->OnInviteAccepted.Broadcast(Result, Lobby);
            });
        Provider->SetConnectRequestedHandler(
            [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](const FString& ConnectString)
            {
                if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
                {
                    return;
                }
                const bool bTravelStarted = WeakThis->ExecuteTravel(ConnectString, false);
                const FPFOnlineResult Result = bTravelStarted
                    ? FPFOnlineResult::Success(EPFOnlineOperation::StartListenMatch)
                    : FPFOnlineResult::Failure(
                        EPFOnlineOperation::StartListenMatch, EPFOnlineError::TravelFailure);
                if (!bTravelStarted)
                {
                    WeakThis->OnOnlineError.Broadcast(Result);
                }
                WeakThis->OnConnectionStateChanged.Broadcast(Result);
            });
        Provider->SetLobbyObservedHandler(
            [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](
                const FPFLobbySummary& Lobby, const TArray<FPFUserId>& Members)
            {
                if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
                {
                    return;
                }
                WeakThis->CurrentLobby = Lobby;
                WeakThis->LobbyMembers = Members;
                WeakThis->OnLobbyMembersChanged.Broadcast(Members);
            });
    }
}

void UPFOnlineSubsystem::ResetProvider()
{
    bAcceptCallbacks = false;
    ++LifecycleGeneration;
    ActiveOperation = EPFOnlineOperation::None;
    ServiceState = EPFOnlineServiceState::Unavailable;

    if (Provider)
    {
        Provider->Shutdown();
        Provider.Reset();
    }
}

bool UPFOnlineSubsystem::AcceptsCallback(const uint32 CallbackGeneration) const
{
    return bAcceptCallbacks && CallbackGeneration == LifecycleGeneration;
}

FPFOnlineResult UPFOnlineSubsystem::BeginOperation(const EPFOnlineOperation Operation)
{
    if (!Provider || !Provider->IsAvailable() || ServiceState != EPFOnlineServiceState::Ready)
    {
        return FPFOnlineResult::Failure(Operation, EPFOnlineError::ServiceUnavailable);
    }

    if (ActiveOperation != EPFOnlineOperation::None)
    {
        return FPFOnlineResult::Failure(Operation, EPFOnlineError::OperationAlreadyActive);
    }

    ActiveOperation = Operation;
    ++OperationGeneration;
    return FPFOnlineResult::Success(Operation);
}

void UPFOnlineSubsystem::CompleteOperation(
    const EPFOnlineOperation Operation,
    const FPFOnlineResult& Result)
{
    if (ActiveOperation == Operation)
    {
        ActiveOperation = EPFOnlineOperation::None;
    }

    if (!Result.bSuccess)
    {
        OnOnlineError.Broadcast(Result);
    }
}

FPFOnlineResult UPFOnlineSubsystem::CreateLobby(const FPFLobbyCreateRequest& Request)
{
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::CreateLobby);
    if (!Accepted.bSuccess)
    {
        return Accepted;
    }

    const uint32 Generation = LifecycleGeneration;
    const bool bStarted = Provider->CreateLobby(Request,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](
            const FPFOnlineResult& Result, const FPFLobbySummary& Lobby)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
            {
                return;
            }
            WeakThis->CompleteOperation(EPFOnlineOperation::CreateLobby, Result);
            if (Result.bSuccess)
            {
                WeakThis->CurrentLobby = Lobby;
            }
            WeakThis->OnLobbyCreated.Broadcast(Result, Lobby);
        });

    if (!bStarted)
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::CreateLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::FindLobbies(const FPFLobbySearchRequest& Request)
{
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::FindLobbies);
    if (!Accepted.bSuccess)
    {
        return Accepted;
    }

    const uint32 Generation = LifecycleGeneration;
    const uint32 SearchGeneration = OperationGeneration;
    const bool bStarted = Provider->FindLobbies(Request,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, SearchGeneration](
            const FPFOnlineResult& Result, const TArray<FPFLobbySummary>& Lobbies)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)
                || WeakThis->OperationGeneration != SearchGeneration)
            {
                return;
            }
            WeakThis->CompleteOperation(EPFOnlineOperation::FindLobbies, Result);
            WeakThis->OnLobbySearchCompleted.Broadcast(Result, Lobbies);
        });

    if (!bStarted)
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::FindLobbies, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::JoinLobbyById(const FString& LobbyIdText)
{
    FPFLobbyId LobbyId;
    if (!FPFLobbyId::TryParseSteamLobbyId(LobbyIdText, LobbyId))
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, EPFOnlineError::InvalidRequest);
    }
    return JoinLobby(LobbyId);
}

FPFOnlineResult UPFOnlineSubsystem::JoinLobby(const FPFLobbyId& LobbyId)
{
    FPFLobbyId CanonicalLobbyId;
    if (!FPFLobbyId::TryParseSteamLobbyId(LobbyId.Value, CanonicalLobbyId))
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, EPFOnlineError::InvalidRequest);
    }

    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::JoinLobby);
    if (!Accepted.bSuccess)
    {
        return Accepted;
    }

    const uint32 Generation = LifecycleGeneration;
    const bool bStarted = Provider->JoinLobby(CanonicalLobbyId,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](
            const FPFOnlineResult& Result, const FPFLobbySummary& Lobby)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
            {
                return;
            }
            WeakThis->CompleteOperation(EPFOnlineOperation::JoinLobby, Result);
            if (Result.bSuccess)
            {
                WeakThis->CurrentLobby = Lobby;
            }
            WeakThis->OnLobbyJoined.Broadcast(Result, Lobby);
        });

    if (!bStarted)
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::LeaveLobby()
{
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::LeaveLobby);
    if (!Accepted.bSuccess)
    {
        return Accepted;
    }

    const uint32 Generation = LifecycleGeneration;
    const bool bStarted = Provider->LeaveLobby(
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](const FPFOnlineResult& Result)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
            {
                return;
            }
            WeakThis->CompleteOperation(EPFOnlineOperation::LeaveLobby, Result);
            if (Result.bSuccess)
            {
                WeakThis->CurrentLobby = FPFLobbySummary();
                WeakThis->LobbyMembers.Reset();
                WeakThis->OnLobbyMembersChanged.Broadcast(WeakThis->LobbyMembers);
            }
            WeakThis->OnLobbyLeft.Broadcast(Result);
        });

    if (!bStarted)
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::LeaveLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::OpenInviteUI()
{
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::OpenInviteUI);
    if (!Accepted.bSuccess)
    {
        return Accepted;
    }
    const uint32 Generation = LifecycleGeneration;
    if (!Provider->OpenInviteUI(
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](const FPFOnlineResult& Result)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
            WeakThis->CompleteOperation(EPFOnlineOperation::OpenInviteUI, Result);
        }))
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::OpenInviteUI, EPFOnlineError::InviteRejected);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::SetLobbyJoinable(const bool bJoinable)
{
    if (!Provider || !Provider->IsLobbyOwner() || !CurrentLobby.LobbyId.IsValid()
        || (bJoinable && CurrentLobby.MatchState != EPFLobbyMatchState::Waiting))
    {
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::UpdateLobby, EPFOnlineError::InvalidRequest);
    }
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::UpdateLobby);
    if (!Accepted.bSuccess) return Accepted;
    const uint32 Generation = LifecycleGeneration;
    if (!Provider->SetLobbyJoinable(bJoinable,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, bJoinable](const FPFOnlineResult& Result)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
            if (Result.bSuccess) WeakThis->CurrentLobby.bJoinable = bJoinable;
            WeakThis->CompleteOperation(EPFOnlineOperation::UpdateLobby, Result);
        }))
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::UpdateLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::SetMatchState(const EPFLobbyMatchState MatchState)
{
    if (!Provider || !Provider->IsLobbyOwner() || !CurrentLobby.LobbyId.IsValid())
    {
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::UpdateLobby, EPFOnlineError::InvalidRequest);
    }
    const bool bLegalTransition =
        (CurrentLobby.MatchState == EPFLobbyMatchState::Waiting
            && MatchState == EPFLobbyMatchState::Starting)
        || (CurrentLobby.MatchState == EPFLobbyMatchState::Starting
            && (MatchState == EPFLobbyMatchState::InGame
                || MatchState == EPFLobbyMatchState::Waiting))
        || (CurrentLobby.MatchState == EPFLobbyMatchState::InGame
            && MatchState == EPFLobbyMatchState::Returning)
        || (CurrentLobby.MatchState == EPFLobbyMatchState::Returning
            && (MatchState == EPFLobbyMatchState::Waiting
                || MatchState == EPFLobbyMatchState::InGame));
    if (!bLegalTransition)
    {
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::UpdateLobby, EPFOnlineError::InvalidRequest);
    }
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::UpdateLobby);
    if (!Accepted.bSuccess) return Accepted;
    const uint32 Generation = LifecycleGeneration;
    if (!Provider->SetMatchState(MatchState,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, MatchState](const FPFOnlineResult& Result)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
            if (Result.bSuccess) WeakThis->CurrentLobby.MatchState = MatchState;
            WeakThis->CompleteOperation(EPFOnlineOperation::UpdateLobby, Result);
        }))
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::UpdateLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::StartListenMatch(const FString& MapPath, const FString& Options)
{
    if (MapPath.IsEmpty() || !CurrentLobby.LobbyId.IsValid())
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::StartListenMatch, EPFOnlineError::InvalidRequest);
    }
    if (!Provider || !Provider->IsLobbyOwner())
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::StartListenMatch, EPFOnlineError::InvalidRequest);
    }

    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::StartListenMatch);
    if (!Accepted.bSuccess) return Accepted;
    const uint32 Generation = LifecycleGeneration;
    const FString TravelUrl = MapPath + TEXT("?listen")
        + (Options.IsEmpty() ? FString() : TEXT("?") + Options);

    const bool bStarted = Provider->SetLobbyJoinable(false,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, TravelUrl](const FPFOnlineResult& JoinableResult)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
            if (!JoinableResult.bSuccess)
            {
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::StartListenMatch,
                    EPFLobbyMatchState::Waiting,
                    FPFOnlineResult::Failure(EPFOnlineOperation::StartListenMatch, JoinableResult.Error));
                return;
            }
            WeakThis->CurrentLobby.bJoinable = false;

            const bool bStateStarted = WeakThis->Provider->SetMatchState(
                EPFLobbyMatchState::Starting,
                [WeakThis, Generation, TravelUrl](const FPFOnlineResult& StartingResult)
                {
                    if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                    if (!StartingResult.bSuccess)
                    {
                        WeakThis->RestoreWaitingAfterTravelFailure(Generation);
                        return;
                    }
                    WeakThis->CurrentLobby.MatchState = EPFLobbyMatchState::Starting;
                    if (!WeakThis->ExecuteTravel(TravelUrl, true))
                    {
                        WeakThis->RestoreWaitingAfterTravelFailure(Generation);
                        return;
                    }

                    if (!WeakThis->Provider->SetMatchState(
                        EPFLobbyMatchState::InGame,
                        [WeakThis, Generation](const FPFOnlineResult& InGameResult)
                        {
                            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                            WeakThis->FinishTravelOperation(
                                EPFOnlineOperation::StartListenMatch,
                                InGameResult.bSuccess ? EPFLobbyMatchState::InGame : EPFLobbyMatchState::Starting,
                                InGameResult.bSuccess
                                    ? FPFOnlineResult::Success(EPFOnlineOperation::StartListenMatch)
                                    : FPFOnlineResult::Failure(
                                        EPFOnlineOperation::StartListenMatch, InGameResult.Error));
                        }))
                    {
                        WeakThis->RestoreWaitingAfterTravelFailure(Generation);
                    }
                });
            if (!bStateStarted)
            {
                WeakThis->RestoreWaitingAfterTravelFailure(Generation);
            }
        });

    if (!bStarted)
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::StartListenMatch, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::ReturnToLobby(const FString& MapPath)
{
    if (MapPath.IsEmpty() || !CurrentLobby.LobbyId.IsValid() || !Provider || !Provider->IsLobbyOwner())
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::InvalidRequest);
    }
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::ReturnToLobby);
    if (!Accepted.bSuccess) return Accepted;
    const uint32 Generation = LifecycleGeneration;
    const FString TravelUrl = MapPath + TEXT("?listen");

    if (!Provider->SetMatchState(EPFLobbyMatchState::Returning,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, TravelUrl](const FPFOnlineResult& ReturningResult)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
            if (!ReturningResult.bSuccess || !WeakThis->ExecuteTravel(TravelUrl, true))
            {
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::ReturnToLobby,
                    EPFLobbyMatchState::InGame,
                    FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::TravelFailure));
                return;
            }
            WeakThis->CurrentLobby.MatchState = EPFLobbyMatchState::Returning;
            if (!WeakThis->Provider->SetMatchState(
                EPFLobbyMatchState::Waiting,
                [WeakThis, Generation](const FPFOnlineResult& WaitingResult)
                {
                    if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                    if (!WaitingResult.bSuccess)
                    {
                        WeakThis->FinishTravelOperation(
                            EPFOnlineOperation::ReturnToLobby,
                            EPFLobbyMatchState::Returning,
                            FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, WaitingResult.Error));
                        return;
                    }
                    WeakThis->CurrentLobby.MatchState = EPFLobbyMatchState::Waiting;
                    if (!WeakThis->Provider->SetLobbyJoinable(true,
                        [WeakThis, Generation](const FPFOnlineResult& JoinableResult)
                        {
                            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                            if (JoinableResult.bSuccess) WeakThis->CurrentLobby.bJoinable = true;
                            WeakThis->FinishTravelOperation(
                                EPFOnlineOperation::ReturnToLobby,
                                EPFLobbyMatchState::Waiting,
                                JoinableResult.bSuccess
                                    ? FPFOnlineResult::Success(EPFOnlineOperation::ReturnToLobby)
                                    : FPFOnlineResult::Failure(
                                        EPFOnlineOperation::ReturnToLobby, JoinableResult.Error));
                        }))
                    {
                        WeakThis->FinishTravelOperation(
                            EPFOnlineOperation::ReturnToLobby,
                            EPFLobbyMatchState::Waiting,
                            FPFOnlineResult::Failure(
                                EPFOnlineOperation::ReturnToLobby, EPFOnlineError::UnknownProviderFailure));
                    }
                }))
            {
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::ReturnToLobby,
                    EPFLobbyMatchState::Returning,
                    FPFOnlineResult::Failure(
                        EPFOnlineOperation::ReturnToLobby, EPFOnlineError::UnknownProviderFailure));
            }
        }))
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::CancelFindLobbies()
{
    if (!Provider || ActiveOperation != EPFOnlineOperation::FindLobbies)
    {
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::FindLobbies, EPFOnlineError::InvalidRequest);
    }
    if (!Provider->CancelFindLobbies())
    {
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::FindLobbies, EPFOnlineError::UnknownProviderFailure);
    }
    ++OperationGeneration;
    ActiveOperation = EPFOnlineOperation::None;
    const FPFOnlineResult Result = FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies);
    OnLobbySearchCompleted.Broadcast(Result, {});
    return Result;
}

bool UPFOnlineSubsystem::ExecuteTravel(const FString& Url, const bool bServerTravel)
{
    return TravelExecutor && TravelExecutor(Url, bServerTravel);
}

void UPFOnlineSubsystem::RestoreWaitingAfterTravelFailure(const uint32 CallbackGeneration)
{
    if (!AcceptsCallback(CallbackGeneration)) return;
    Provider->SetMatchState(EPFLobbyMatchState::Waiting,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), CallbackGeneration](const FPFOnlineResult&)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(CallbackGeneration)) return;
            WeakThis->CurrentLobby.MatchState = EPFLobbyMatchState::Waiting;
            WeakThis->Provider->SetLobbyJoinable(true,
                [WeakThis, CallbackGeneration](const FPFOnlineResult&)
                {
                    if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(CallbackGeneration)) return;
                    WeakThis->CurrentLobby.bJoinable = true;
                    WeakThis->FinishTravelOperation(
                        EPFOnlineOperation::StartListenMatch,
                        EPFLobbyMatchState::Waiting,
                        FPFOnlineResult::Failure(
                            EPFOnlineOperation::StartListenMatch, EPFOnlineError::TravelFailure));
                });
        });
}

void UPFOnlineSubsystem::FinishTravelOperation(
    const EPFOnlineOperation Operation,
    const EPFLobbyMatchState FinalState,
    const FPFOnlineResult& Result)
{
    CurrentLobby.MatchState = FinalState;
    CompleteOperation(Operation, Result);
    OnConnectionStateChanged.Broadcast(Result);
}
