#include "PFOnlineSubsystem.h"

#include "PFOnlineProvider.h"
#include "PFOnlineSteamProvider.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/NetConnection.h"
#include "GameFramework/PlayerController.h"
#include "OnlineSubsystem.h"
#include "Misc/PackageName.h"
#include "Containers/Ticker.h"
#include "UObject/UObjectGlobals.h"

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
    PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(
        this, &UPFOnlineSubsystem::OnPostLoadMap);
    if (GEngine)
    {
        TravelFailureHandle = GEngine->OnTravelFailure().AddWeakLambda(
            this, [this](UWorld* World, ETravelFailure::Type, const FString&)
            {
                if (World == GetWorld()) HandlePendingTravelFailure();
            });
        NetworkFailureHandle = GEngine->OnNetworkFailure().AddWeakLambda(
            this, [this](UWorld* World, UNetDriver* Driver, ENetworkFailure::Type, const FString&)
            {
                bool bOwnedPendingDriver = false;
                if (Driver)
                {
                    if (const FWorldContext* Context =
                        GEngine->GetWorldContextFromPendingNetGameNetDriver(Driver))
                    {
                        bOwnedPendingDriver = Context->OwningGameInstance == GetGameInstance();
                    }
                }
                if (bClientTravelPending && Driver
                    && (bOwnedPendingDriver || Driver == PendingClientDriver.Get()))
                {
                    HandlePendingTravelFailure();
                }
            });
    }
    InstallProvider(MakeShared<FPFOnlineSteamProvider>(IOnlineSubsystem::Get(FName(TEXT("Steam")))));
}

void UPFOnlineSubsystem::Deinitialize()
{
    if (PostLoadMapHandle.IsValid())
    {
        FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
        PostLoadMapHandle.Reset();
    }
    if (GEngine && TravelFailureHandle.IsValid())
    {
        GEngine->OnTravelFailure().Remove(TravelFailureHandle);
        TravelFailureHandle.Reset();
    }
    if (GEngine && NetworkFailureHandle.IsValid())
    {
        GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
        NetworkFailureHandle.Reset();
    }
    if (ClientConnectionTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ClientConnectionTickerHandle);
        ClientConnectionTickerHandle.Reset();
    }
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
        Provider->SetInviteAdmissionHandler(
            [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation]()
            {
                if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation))
                {
                    return false;
                }
                WeakThis->bInviteJoinAdmitted =
                    WeakThis->BeginOperation(EPFOnlineOperation::JoinLobby).bSuccess;
                return WeakThis->bInviteJoinAdmitted;
            });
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
                if (WeakThis->bInviteJoinAdmitted)
                {
                    WeakThis->bInviteJoinAdmitted = false;
                    WeakThis->CompleteOperation(EPFOnlineOperation::JoinLobby, Result);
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
                APlayerController* ExistingController = WeakThis->GetWorld()
                    ? WeakThis->GetWorld()->GetFirstPlayerController()
                    : nullptr;
                WeakThis->PreviousClientConnection = ExistingController
                    ? ExistingController->GetNetConnection()
                    : nullptr;
                const bool bTravelStarted = !ConnectString.IsEmpty()
                    && WeakThis->ExecuteTravel(ConnectString, false);
                if (bTravelStarted)
                {
                    WeakThis->bClientTravelPending = true;
                    WeakThis->ClientConnectionTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
                        FTickerDelegate::CreateUObject(
                            WeakThis.Get(), &UPFOnlineSubsystem::PollClientConnection));
                    return;
                }
                const FPFOnlineResult Result = FPFOnlineResult::Failure(
                    EPFOnlineOperation::StartListenMatch, EPFOnlineError::TravelFailure);
                WeakThis->PreviousClientConnection.Reset();
                WeakThis->PendingClientDriver.Reset();
                WeakThis->OnOnlineError.Broadcast(Result);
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
    bFindCancellationPending = false;
    bInviteJoinAdmitted = false;
    PendingHostTravelOperation = EPFOnlineOperation::None;
    PendingHostTravelGeneration = 0;
    PendingHostDestination.Reset();
    bClientTravelPending = false;
    PreviousClientConnection.Reset();
    PendingClientDriver.Reset();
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
    if (MatchState == EPFLobbyMatchState::Starting && CurrentLobby.bJoinable)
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
    if (!FPackageName::IsValidLongPackageName(MapPath) || !CurrentLobby.LobbyId.IsValid()
        || CurrentLobby.MatchState != EPFLobbyMatchState::Waiting)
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
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, TravelUrl, MapPath](const FPFOnlineResult& JoinableResult)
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
                [WeakThis, Generation, TravelUrl, MapPath](const FPFOnlineResult& StartingResult)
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

                    WeakThis->PendingHostTravelOperation = EPFOnlineOperation::StartListenMatch;
                    WeakThis->PendingHostTravelGeneration = Generation;
                    WeakThis->PendingHostDestination =
                        FPackageName::ObjectPathToPackageName(MapPath);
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

bool UPFOnlineSubsystem::IsLobbyOwner() const
{
    return Provider && Provider->IsLobbyOwner();
}

FPFOnlineResult UPFOnlineSubsystem::ReturnToLobby(const FString& MapPath)
{
    if (!FPackageName::IsValidLongPackageName(MapPath) || !CurrentLobby.LobbyId.IsValid()
        || CurrentLobby.MatchState != EPFLobbyMatchState::InGame
        || !Provider || !Provider->IsLobbyOwner())
    {
        return FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::InvalidRequest);
    }
    const FPFOnlineResult Accepted = BeginOperation(EPFOnlineOperation::ReturnToLobby);
    if (!Accepted.bSuccess) return Accepted;
    const uint32 Generation = LifecycleGeneration;
    const FString TravelUrl = MapPath + TEXT("?listen");

    if (!Provider->SetMatchState(EPFLobbyMatchState::Returning,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, TravelUrl, MapPath](const FPFOnlineResult& ReturningResult)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
            if (!ReturningResult.bSuccess)
            {
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::ReturnToLobby,
                    EPFLobbyMatchState::InGame,
                    FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::TravelFailure));
                return;
            }
            if (!WeakThis->ExecuteTravel(TravelUrl, true))
            {
                if (!WeakThis->Provider->SetMatchState(
                    EPFLobbyMatchState::InGame,
                    [WeakThis, Generation](const FPFOnlineResult& RollbackResult)
                    {
                        if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                        WeakThis->FinishTravelOperation(
                            EPFOnlineOperation::ReturnToLobby,
                            RollbackResult.bSuccess
                                ? EPFLobbyMatchState::InGame
                                : EPFLobbyMatchState::Returning,
                            FPFOnlineResult::Failure(
                                EPFOnlineOperation::ReturnToLobby,
                                RollbackResult.bSuccess
                                    ? EPFOnlineError::TravelFailure
                                    : RollbackResult.Error));
                    }))
                {
                    WeakThis->FinishTravelOperation(
                        EPFOnlineOperation::ReturnToLobby,
                        EPFLobbyMatchState::Returning,
                        FPFOnlineResult::Failure(
                            EPFOnlineOperation::ReturnToLobby,
                            EPFOnlineError::UnknownProviderFailure));
                }
                return;
            }
            WeakThis->CurrentLobby.MatchState = EPFLobbyMatchState::Returning;
            WeakThis->PendingHostTravelOperation = EPFOnlineOperation::ReturnToLobby;
            WeakThis->PendingHostTravelGeneration = Generation;
            WeakThis->PendingHostDestination = FPackageName::ObjectPathToPackageName(MapPath);
        }))
    {
        ActiveOperation = EPFOnlineOperation::None;
        return FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, EPFOnlineError::UnknownProviderFailure);
    }
    return Accepted;
}

FPFOnlineResult UPFOnlineSubsystem::CancelFindLobbies()
{
    if (!Provider || ActiveOperation != EPFOnlineOperation::FindLobbies
        || bFindCancellationPending)
    {
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::FindLobbies, EPFOnlineError::InvalidRequest);
    }
    const uint32 Generation = LifecycleGeneration;
    const uint32 SearchGeneration = ++OperationGeneration;
    bFindCancellationPending = true;
    if (!Provider->CancelFindLobbies(
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation, SearchGeneration](
            const FPFOnlineResult& Result)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)
                || WeakThis->OperationGeneration != SearchGeneration)
            {
                return;
            }
            WeakThis->bFindCancellationPending = false;
            WeakThis->CompleteOperation(EPFOnlineOperation::FindLobbies, Result);
            WeakThis->OnLobbySearchCompleted.Broadcast(Result, {});
        }))
    {
        bFindCancellationPending = false;
        --OperationGeneration;
        return FPFOnlineResult::Failure(
            EPFOnlineOperation::FindLobbies, EPFOnlineError::UnknownProviderFailure);
    }
    return FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies);
}

bool UPFOnlineSubsystem::ExecuteTravel(const FString& Url, const bool bServerTravel)
{
    return TravelExecutor && TravelExecutor(Url, bServerTravel);
}

void UPFOnlineSubsystem::OnPostLoadMap(UWorld* LoadedWorld)
{
    if (LoadedWorld && LoadedWorld == GetWorld())
    {
        const FString LoadedPackage = UWorld::RemovePIEPrefix(
            LoadedWorld->GetPackage()->GetName());
        if (PendingHostTravelOperation != EPFOnlineOperation::None
            && LoadedPackage == PendingHostDestination)
        {
            if (LoadedWorld->GetNetMode() == NM_ListenServer)
            {
                CompletePendingHostTravel();
            }
            else
            {
                HandlePendingTravelFailure();
            }
        }
    }
}

void UPFOnlineSubsystem::CompletePendingHostTravel()
{
    const EPFOnlineOperation Operation = PendingHostTravelOperation;
    const uint32 Generation = PendingHostTravelGeneration;
    PendingHostTravelOperation = EPFOnlineOperation::None;
    PendingHostTravelGeneration = 0;
    PendingHostDestination.Reset();
    if (Operation == EPFOnlineOperation::None || !AcceptsCallback(Generation)) return;

    if (Operation == EPFOnlineOperation::StartListenMatch)
    {
        if (!Provider->SetMatchState(EPFLobbyMatchState::InGame,
            [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](const FPFOnlineResult& Result)
            {
                if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::StartListenMatch,
                    Result.bSuccess ? EPFLobbyMatchState::InGame : EPFLobbyMatchState::Starting,
                    Result.bSuccess
                        ? FPFOnlineResult::Success(EPFOnlineOperation::StartListenMatch)
                        : FPFOnlineResult::Failure(EPFOnlineOperation::StartListenMatch, Result.Error));
            }))
        {
            RestoreWaitingAfterTravelFailure(Generation);
        }
        return;
    }

    if (!Provider->SetMatchState(EPFLobbyMatchState::Waiting,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](const FPFOnlineResult& WaitingResult)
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
                            : FPFOnlineResult::Failure(EPFOnlineOperation::ReturnToLobby, JoinableResult.Error));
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
        FinishTravelOperation(
            EPFOnlineOperation::ReturnToLobby,
            EPFLobbyMatchState::Returning,
            FPFOnlineResult::Failure(
                EPFOnlineOperation::ReturnToLobby, EPFOnlineError::UnknownProviderFailure));
    }
}

void UPFOnlineSubsystem::HandlePendingTravelFailure()
{
    if (bClientTravelPending)
    {
        bClientTravelPending = false;
        PreviousClientConnection.Reset();
        PendingClientDriver.Reset();
        if (ClientConnectionTickerHandle.IsValid())
        {
            FTSTicker::GetCoreTicker().RemoveTicker(ClientConnectionTickerHandle);
            ClientConnectionTickerHandle.Reset();
        }
        const FPFOnlineResult Result = FPFOnlineResult::Failure(
            EPFOnlineOperation::StartListenMatch, EPFOnlineError::ConnectionFailure);
        OnOnlineError.Broadcast(Result);
        OnConnectionStateChanged.Broadcast(Result);
    }

    const EPFOnlineOperation Operation = PendingHostTravelOperation;
    const uint32 Generation = PendingHostTravelGeneration;
    PendingHostTravelOperation = EPFOnlineOperation::None;
    PendingHostTravelGeneration = 0;
    PendingHostDestination.Reset();
    if (Operation == EPFOnlineOperation::StartListenMatch)
    {
        RestoreWaitingAfterTravelFailure(Generation);
    }
    else if (Operation == EPFOnlineOperation::ReturnToLobby && AcceptsCallback(Generation))
    {
        if (!Provider->SetMatchState(EPFLobbyMatchState::InGame,
            [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), Generation](const FPFOnlineResult& Result)
            {
                if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(Generation)) return;
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::ReturnToLobby,
                    Result.bSuccess ? EPFLobbyMatchState::InGame : EPFLobbyMatchState::Returning,
                    FPFOnlineResult::Failure(
                        EPFOnlineOperation::ReturnToLobby,
                        Result.bSuccess ? EPFOnlineError::TravelFailure : Result.Error));
            }))
        {
            FinishTravelOperation(
                EPFOnlineOperation::ReturnToLobby,
                EPFLobbyMatchState::Returning,
                FPFOnlineResult::Failure(
                    EPFOnlineOperation::ReturnToLobby, EPFOnlineError::UnknownProviderFailure));
        }
    }
}

bool UPFOnlineSubsystem::PollClientConnection(const float DeltaSeconds)
{
    if (!bClientTravelPending)
    {
        ClientConnectionTickerHandle.Reset();
        return false;
    }
    UWorld* World = GetWorld();
    if (!PendingClientDriver.IsValid() && GEngine && World)
    {
        if (const FWorldContext* Context = GEngine->GetWorldContextFromWorld(World))
        {
            if (Context->PendingNetGame)
            {
                PendingClientDriver = Context->PendingNetGame->GetNetDriver();
            }
        }
    }
    APlayerController* PlayerController = World ? World->GetFirstPlayerController() : nullptr;
    UNetConnection* Connection = PlayerController ? PlayerController->GetNetConnection() : nullptr;
    if (!Connection || Connection == PreviousClientConnection.Get()
        || Connection->GetConnectionState() != USOCK_Open)
    {
        return true;
    }

    bClientTravelPending = false;
    PreviousClientConnection.Reset();
    PendingClientDriver.Reset();
    ClientConnectionTickerHandle.Reset();
    OnConnectionStateChanged.Broadcast(
        FPFOnlineResult::Success(EPFOnlineOperation::StartListenMatch));
    return false;
}

void UPFOnlineSubsystem::RestoreWaitingAfterTravelFailure(const uint32 CallbackGeneration)
{
    if (!AcceptsCallback(CallbackGeneration)) return;
    if (!Provider->SetMatchState(EPFLobbyMatchState::Waiting,
        [WeakThis = TWeakObjectPtr<UPFOnlineSubsystem>(this), CallbackGeneration](const FPFOnlineResult& WaitingResult)
        {
            if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(CallbackGeneration)) return;
            if (!WaitingResult.bSuccess)
            {
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::StartListenMatch,
                    EPFLobbyMatchState::Starting,
                    FPFOnlineResult::Failure(
                        EPFOnlineOperation::StartListenMatch, WaitingResult.Error));
                return;
            }
            WeakThis->CurrentLobby.MatchState = EPFLobbyMatchState::Waiting;
            if (!WeakThis->Provider->SetLobbyJoinable(true,
                [WeakThis, CallbackGeneration](const FPFOnlineResult& JoinableResult)
                {
                    if (!WeakThis.IsValid() || !WeakThis->AcceptsCallback(CallbackGeneration)) return;
                    if (JoinableResult.bSuccess) WeakThis->CurrentLobby.bJoinable = true;
                    WeakThis->FinishTravelOperation(
                        EPFOnlineOperation::StartListenMatch,
                        EPFLobbyMatchState::Waiting,
                        FPFOnlineResult::Failure(
                            EPFOnlineOperation::StartListenMatch,
                            JoinableResult.bSuccess
                                ? EPFOnlineError::TravelFailure
                                : JoinableResult.Error));
                }))
            {
                WeakThis->FinishTravelOperation(
                    EPFOnlineOperation::StartListenMatch,
                    EPFLobbyMatchState::Waiting,
                    FPFOnlineResult::Failure(
                        EPFOnlineOperation::StartListenMatch, EPFOnlineError::UnknownProviderFailure));
            }
        }))
    {
        FinishTravelOperation(
            EPFOnlineOperation::StartListenMatch,
            CurrentLobby.MatchState,
            FPFOnlineResult::Failure(
                EPFOnlineOperation::StartListenMatch, EPFOnlineError::UnknownProviderFailure));
    }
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
