#include "PFOnlineSubsystem.h"

#include "PFOnlineProvider.h"
#include "PFOnlineSteamProvider.h"
#include "OnlineSubsystem.h"

void UPFOnlineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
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
    const bool bStarted = Provider->FindLobbies(Request,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](
            const FPFOnlineResult& Result, const TArray<FPFLobbySummary>& Lobbies)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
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
    if (!LobbyId.IsValid())
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, EPFOnlineError::InvalidRequest);
    }

    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::JoinLobby);
    if (!Accepted.bSuccess)
    {
        return Accepted;
    }

    const uint32 Generation = LifecycleGeneration;
    const bool bStarted = Provider->JoinLobby(LobbyId,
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
    return FPFOnlineResult::Failure(EPFOnlineOperation::OpenInviteUI, EPFOnlineError::ServiceUnavailable);
}

FPFOnlineResult UPFOnlineSubsystem::SetLobbyJoinable(const bool bJoinable)
{
    return FPFOnlineResult::Failure(EPFOnlineOperation::UpdateLobby, EPFOnlineError::ServiceUnavailable);
}

FPFOnlineResult UPFOnlineSubsystem::SetMatchState(const EPFLobbyMatchState MatchState)
{
    return FPFOnlineResult::Failure(EPFOnlineOperation::UpdateLobby, EPFOnlineError::ServiceUnavailable);
}

FPFOnlineResult UPFOnlineSubsystem::StartListenMatch(const FString& MapPath, const FString& Options)
{
    return FPFOnlineResult::Failure(EPFOnlineOperation::StartListenMatch, EPFOnlineError::ServiceUnavailable);
}

FPFOnlineResult UPFOnlineSubsystem::ReturnToLobby(const FString& MapPath)
{
    return FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::ServiceUnavailable);
}

FPFOnlineResult UPFOnlineSubsystem::CancelFindLobbies()
{
    return FPFOnlineResult::Failure(EPFOnlineOperation::FindLobbies, EPFOnlineError::ServiceUnavailable);
}
