#include "PFOnlineSteamProvider.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSubsystem.h"
#include "PFOnlineSessionMapping.h"

const FName FPFOnlineSteamProvider::LobbySessionName(TEXT("PFGameLobby"));

FPFOnlineSteamProvider::FPFOnlineSteamProvider(IOnlineSubsystem* InSubsystem)
    : Subsystem(InSubsystem)
    , Sessions(InSubsystem ? InSubsystem->GetSessionInterface() : nullptr)
    , ExternalUI(InSubsystem ? InSubsystem->GetExternalUIInterface() : nullptr)
{
    if (Sessions.IsValid())
    {
        InviteAcceptedHandle = Sessions->AddOnSessionUserInviteAcceptedDelegate_Handle(
            FOnSessionUserInviteAcceptedDelegate::CreateRaw(
                this, &FPFOnlineSteamProvider::OnInviteAccepted));
        SessionSettingsUpdatedHandle = Sessions->AddOnSessionSettingsUpdatedDelegate_Handle(
            FOnSessionSettingsUpdatedDelegate::CreateRaw(
                this, &FPFOnlineSteamProvider::OnSessionSettingsUpdated));
    }
}

FPFOnlineSteamProvider::~FPFOnlineSteamProvider()
{
    Shutdown();
}

bool FPFOnlineSteamProvider::IsAvailable() const
{
    return Subsystem != nullptr && Sessions.IsValid();
}

bool FPFOnlineSteamProvider::IsLobbyOwner() const
{
    if (!Subsystem || !Sessions.IsValid()) return false;
    const FNamedOnlineSession* Session = Sessions->GetNamedSession(LobbySessionName);
    const IOnlineIdentityPtr Identity = Subsystem->GetIdentityInterface();
    const FUniqueNetIdPtr LocalUserId = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : nullptr;
    return Session && Session->OwningUserId.IsValid() && LocalUserId.IsValid()
        && *Session->OwningUserId == *LocalUserId;
}

void FPFOnlineSteamProvider::SetInviteAcceptedHandler(FPFOnLobbyComplete Handler)
{
    InviteAcceptedHandler = MoveTemp(Handler);
}

void FPFOnlineSteamProvider::SetConnectRequestedHandler(FPFOnConnectRequested Handler)
{
    ConnectRequestedHandler = MoveTemp(Handler);
}

void FPFOnlineSteamProvider::Shutdown()
{
    if (Sessions.IsValid())
    {
        if (ActiveSearch.IsValid())
        {
            Sessions->CancelFindSessions();
        }
        ClearSessionDelegates();
        if (InviteAcceptedHandle.IsValid())
        {
            Sessions->ClearOnSessionUserInviteAcceptedDelegate_Handle(InviteAcceptedHandle);
            InviteAcceptedHandle.Reset();
        }
        if (SessionSettingsUpdatedHandle.IsValid())
        {
            Sessions->ClearOnSessionSettingsUpdatedDelegate_Handle(SessionSettingsUpdatedHandle);
            SessionSettingsUpdatedHandle.Reset();
        }
    }

    ActiveSearch.Reset();
    PendingLobbyCompletion = nullptr;
    PendingFindCompletion = nullptr;
    PendingOperationCompletion = nullptr;
    InviteAcceptedHandler = nullptr;
    ConnectRequestedHandler = nullptr;
    ExternalUI.Reset();
    Sessions.Reset();
    Subsystem = nullptr;
}

bool FPFOnlineSteamProvider::CreateLobby(
    const FPFLobbyCreateRequest& Request,
    FPFOnLobbyComplete Completion)
{
    if (!IsAvailable() || PendingLobbyCompletion)
    {
        return false;
    }

    ActiveProtocolVersion = Request.ProtocolVersion;
    PendingLobbyCompletion = MoveTemp(Completion);
    CreateHandle = Sessions->AddOnCreateSessionCompleteDelegate_Handle(
        FOnCreateSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnCreateSessionComplete));

    if (!Sessions->CreateSession(0, LobbySessionName, PFOnline::BuildLobbySettings(Request)))
    {
        Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
        CreateHandle.Reset();
        PendingLobbyCompletion = nullptr;
        return false;
    }
    return true;
}

bool FPFOnlineSteamProvider::FindLobbies(
    const FPFLobbySearchRequest& Request,
    FPFOnFindLobbiesComplete Completion)
{
    if (!IsAvailable() || PendingFindCompletion || PendingLobbyCompletion)
    {
        return false;
    }

    PendingFindCompletion = MoveTemp(Completion);
    return BeginSearch(Request, ESearchPurpose::PublicDiscovery);
}

bool FPFOnlineSteamProvider::JoinLobby(
    const FPFLobbyId& LobbyId,
    FPFOnLobbyComplete Completion)
{
    if (!IsAvailable() || PendingLobbyCompletion || PendingFindCompletion)
    {
        return false;
    }

    PendingLobbyCompletion = MoveTemp(Completion);
    DirectJoinLobbyId = LobbyId;

    FPFLobbySearchRequest Request;
    Request.MaxResults = 50;
    Request.ProtocolVersion = ActiveProtocolVersion.IsEmpty() ? TEXT("1") : ActiveProtocolVersion;
    return BeginSearch(Request, ESearchPurpose::DirectIdJoin);
}

bool FPFOnlineSteamProvider::BeginSearch(
    const FPFLobbySearchRequest& Request,
    const ESearchPurpose Purpose)
{
    ActiveProtocolVersion = Request.ProtocolVersion;
    SearchPurpose = Purpose;
    ActiveSearch = MakeShared<FOnlineSessionSearch>();
    ActiveSearch->MaxSearchResults = FMath::Clamp(Request.MaxResults, 1, 50);
    ActiveSearch->bIsLanQuery = false;
    ActiveSearch->QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);
    ActiveSearch->QuerySettings.Set(PFOnline::ProtocolVersionKey, Request.ProtocolVersion, EOnlineComparisonOp::Equals);

    FindHandle = Sessions->AddOnFindSessionsCompleteDelegate_Handle(
        FOnFindSessionsCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnFindSessionsComplete));

    if (!Sessions->FindSessions(0, ActiveSearch.ToSharedRef()))
    {
        Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
        FindHandle.Reset();
        ActiveSearch.Reset();
        PendingFindCompletion = nullptr;
        PendingLobbyCompletion = nullptr;
        return false;
    }
    return true;
}

FPFLobbySummary FPFOnlineSteamProvider::MapSearchResult(
    const FOnlineSessionSearchResult& SearchResult) const
{
    const int32 MaximumMembers = SearchResult.Session.SessionSettings.NumPublicConnections
        + SearchResult.Session.SessionSettings.NumPrivateConnections;
    const int32 OpenConnections = SearchResult.Session.NumOpenPublicConnections
        + SearchResult.Session.NumOpenPrivateConnections;
    const int32 CurrentMembers = FMath::Max(0, MaximumMembers - OpenConnections);

    return PFOnline::MapLobby(
        SearchResult.GetSessionIdStr(),
        SearchResult.Session.OwningUserId.IsValid() ? SearchResult.Session.OwningUserId->ToString() : FString(),
        SearchResult.Session.OwningUserName,
        CurrentMembers,
        SearchResult.Session.SessionSettings);
}

void FPFOnlineSteamProvider::OnCreateSessionComplete(
    const FName SessionName,
    const bool bWasSuccessful)
{
    Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
    CreateHandle.Reset();
    FPFOnLobbyComplete Completion = MoveTemp(PendingLobbyCompletion);

    FPFLobbySummary Lobby;
    if (bWasSuccessful)
    {
        if (const FNamedOnlineSession* NamedSession = Sessions->GetNamedSession(LobbySessionName))
        {
            const int32 MaximumMembers = NamedSession->SessionSettings.NumPublicConnections
                + NamedSession->SessionSettings.NumPrivateConnections;
            Lobby = PFOnline::MapLobby(
                NamedSession->GetSessionIdStr(),
                NamedSession->OwningUserId.IsValid() ? NamedSession->OwningUserId->ToString() : FString(),
                NamedSession->OwningUserName,
                FMath::Max(1, MaximumMembers - NamedSession->NumOpenPublicConnections),
                NamedSession->SessionSettings);
        }
        Completion(FPFOnlineResult::Success(EPFOnlineOperation::CreateLobby), Lobby);
    }
    else
    {
        Completion(FPFOnlineResult::Failure(
            EPFOnlineOperation::CreateLobby, EPFOnlineError::UnknownProviderFailure), Lobby);
    }
}

void FPFOnlineSteamProvider::OnFindSessionsComplete(const bool bWasSuccessful)
{
    Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
    FindHandle.Reset();

    TArray<FPFLobbySummary> Lobbies;
    FOnlineSessionSearchResult MatchingResult;
    bool bFoundDirectLobby = false;

    if (bWasSuccessful && ActiveSearch.IsValid())
    {
        for (const FOnlineSessionSearchResult& SearchResult : ActiveSearch->SearchResults)
        {
            FPFLobbySummary Lobby = MapSearchResult(SearchResult);
            if (PFOnline::ValidateLobbyForJoin(Lobby, ActiveProtocolVersion) != EPFOnlineError::None)
            {
                continue;
            }
            Lobbies.Add(Lobby);

            if (SearchPurpose == ESearchPurpose::DirectIdJoin && Lobby.LobbyId == DirectJoinLobbyId)
            {
                MatchingResult = SearchResult;
                bFoundDirectLobby = true;
            }
        }
    }

    ActiveSearch.Reset();

    if (SearchPurpose == ESearchPurpose::PublicDiscovery)
    {
        FPFOnFindLobbiesComplete Completion = MoveTemp(PendingFindCompletion);
        Completion(
            bWasSuccessful
                ? FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies)
                : FPFOnlineResult::Failure(EPFOnlineOperation::FindLobbies, EPFOnlineError::UnknownProviderFailure),
            Lobbies);
        return;
    }

    if (!bWasSuccessful || !bFoundDirectLobby)
    {
        FPFOnLobbyComplete Completion = MoveTemp(PendingLobbyCompletion);
        Completion(FPFOnlineResult::Failure(
            EPFOnlineOperation::JoinLobby,
            bWasSuccessful ? EPFOnlineError::LobbyNotFound : EPFOnlineError::UnknownProviderFailure), {});
        return;
    }

    PendingJoinSearchResult = MatchingResult;
    JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(
        FOnJoinSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnJoinSessionComplete));
    if (!Sessions->JoinSession(0, LobbySessionName, PendingJoinSearchResult))
    {
        Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
        JoinHandle.Reset();
        FPFOnLobbyComplete Completion = MoveTemp(PendingLobbyCompletion);
        Completion(FPFOnlineResult::Failure(
            EPFOnlineOperation::JoinLobby, EPFOnlineError::ConnectionFailure), {});
    }
}

void FPFOnlineSteamProvider::OnJoinSessionComplete(
    const FName SessionName,
    const EOnJoinSessionCompleteResult::Type Result)
{
    Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
    JoinHandle.Reset();
    FPFOnLobbyComplete Completion = MoveTemp(PendingLobbyCompletion);

    if (Result == EOnJoinSessionCompleteResult::Success)
    {
        Completion(FPFOnlineResult::Success(EPFOnlineOperation::JoinLobby), MapSearchResult(PendingJoinSearchResult));
    }
    else
    {
        const EPFOnlineError Error = Result == EOnJoinSessionCompleteResult::SessionIsFull
            ? EPFOnlineError::LobbyFull
            : EPFOnlineError::ConnectionFailure;
        Completion(FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, Error), {});
    }
    bJoiningFromInvite = false;
}

bool FPFOnlineSteamProvider::OpenInviteUI(FPFOnOperationComplete Completion)
{
    if (!ExternalUI.IsValid() || !Sessions.IsValid() || !Sessions->GetNamedSession(LobbySessionName))
    {
        return false;
    }
    const bool bOpened = ExternalUI->ShowInviteUI(0, LobbySessionName);
    Completion(bOpened
        ? FPFOnlineResult::Success(EPFOnlineOperation::OpenInviteUI)
        : FPFOnlineResult::Failure(EPFOnlineOperation::OpenInviteUI, EPFOnlineError::InviteRejected));
    return bOpened;
}

bool FPFOnlineSteamProvider::LeaveLobby(FPFOnOperationComplete Completion)
{
    if (!IsAvailable() || PendingOperationCompletion || !Sessions->GetNamedSession(LobbySessionName))
    {
        return false;
    }

    PendingOperationCompletion = MoveTemp(Completion);
    DestroyHandle = Sessions->AddOnDestroySessionCompleteDelegate_Handle(
        FOnDestroySessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnDestroySessionComplete));
    if (!Sessions->DestroySession(LobbySessionName))
    {
        Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
        DestroyHandle.Reset();
        PendingOperationCompletion = nullptr;
        return false;
    }
    return true;
}

void FPFOnlineSteamProvider::OnDestroySessionComplete(
    const FName SessionName,
    const bool bWasSuccessful)
{
    Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
    DestroyHandle.Reset();
    FPFOnOperationComplete Completion = MoveTemp(PendingOperationCompletion);
    Completion(bWasSuccessful
        ? FPFOnlineResult::Success(EPFOnlineOperation::LeaveLobby)
        : FPFOnlineResult::Failure(EPFOnlineOperation::LeaveLobby, EPFOnlineError::UnknownProviderFailure));
}

bool FPFOnlineSteamProvider::SetLobbyJoinable(
    const bool bJoinable,
    FPFOnOperationComplete Completion)
{
    FNamedOnlineSession* Session = Sessions.IsValid() ? Sessions->GetNamedSession(LobbySessionName) : nullptr;
    if (!Session || PendingOperationCompletion)
    {
        return false;
    }
    Session->SessionSettings.Set(PFOnline::JoinableKey, bJoinable, EOnlineDataAdvertisementType::ViaOnlineService);
    Session->SessionSettings.bAllowJoinInProgress = bJoinable;
    PendingOperationCompletion = MoveTemp(Completion);
    UpdateHandle = Sessions->AddOnUpdateSessionCompleteDelegate_Handle(
        FOnUpdateSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnUpdateSessionComplete));
    return Sessions->UpdateSession(LobbySessionName, Session->SessionSettings, true);
}

bool FPFOnlineSteamProvider::SetMatchState(
    const EPFLobbyMatchState MatchState,
    FPFOnOperationComplete Completion)
{
    FNamedOnlineSession* Session = Sessions.IsValid() ? Sessions->GetNamedSession(LobbySessionName) : nullptr;
    if (!Session || PendingOperationCompletion)
    {
        return false;
    }
    Session->SessionSettings.Set(
        PFOnline::MatchStateKey,
        static_cast<int32>(MatchState),
        EOnlineDataAdvertisementType::ViaOnlineService);
    PendingOperationCompletion = MoveTemp(Completion);
    UpdateHandle = Sessions->AddOnUpdateSessionCompleteDelegate_Handle(
        FOnUpdateSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnUpdateSessionComplete));
    return Sessions->UpdateSession(LobbySessionName, Session->SessionSettings, true);
}

void FPFOnlineSteamProvider::OnUpdateSessionComplete(
    const FName SessionName,
    const bool bWasSuccessful)
{
    Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(UpdateHandle);
    UpdateHandle.Reset();
    FPFOnOperationComplete Completion = MoveTemp(PendingOperationCompletion);
    Completion(bWasSuccessful
        ? FPFOnlineResult::Success(EPFOnlineOperation::UpdateLobby)
        : FPFOnlineResult::Failure(EPFOnlineOperation::UpdateLobby, EPFOnlineError::UnknownProviderFailure));
}

void FPFOnlineSteamProvider::OnInviteAccepted(
    const bool bWasSuccessful,
    const int32 ControllerId,
    FUniqueNetIdPtr UserId,
    const FOnlineSessionSearchResult& InviteResult)
{
    if (!InviteAcceptedHandler)
    {
        return;
    }
    if (!bWasSuccessful || !InviteResult.IsValid())
    {
        InviteAcceptedHandler(
            FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, EPFOnlineError::InviteRejected), {});
        return;
    }

    const FPFLobbySummary Lobby = MapSearchResult(InviteResult);
    const FString Protocol = ActiveProtocolVersion.IsEmpty() ? TEXT("1") : ActiveProtocolVersion;
    const EPFOnlineError ValidationError = PFOnline::ValidateLobbyForJoin(Lobby, Protocol);
    if (ValidationError != EPFOnlineError::None)
    {
        InviteAcceptedHandler(FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, ValidationError), Lobby);
        return;
    }

    PendingJoinSearchResult = InviteResult;
    PendingLobbyCompletion = InviteAcceptedHandler;
    bJoiningFromInvite = true;
    JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(
        FOnJoinSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnJoinSessionComplete));
    if (!Sessions->JoinSession(0, LobbySessionName, PendingJoinSearchResult))
    {
        Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
        JoinHandle.Reset();
        PendingLobbyCompletion = nullptr;
        bJoiningFromInvite = false;
        InviteAcceptedHandler(
            FPFOnlineResult::Failure(EPFOnlineOperation::JoinLobby, EPFOnlineError::ConnectionFailure), Lobby);
    }
}

void FPFOnlineSteamProvider::OnSessionSettingsUpdated(
    const FName SessionName,
    const FOnlineSessionSettings& Settings)
{
    if (SessionName != LobbySessionName || IsLobbyOwner() || !ConnectRequestedHandler)
    {
        return;
    }
    int32 MatchState = static_cast<int32>(EPFLobbyMatchState::Waiting);
    Settings.Get(PFOnline::MatchStateKey, MatchState);
    if (MatchState != static_cast<int32>(EPFLobbyMatchState::InGame))
    {
        return;
    }
    FString ConnectString;
    if (Sessions->GetResolvedConnectString(LobbySessionName, ConnectString) && !ConnectString.IsEmpty())
    {
        ConnectRequestedHandler(ConnectString);
    }
}

void FPFOnlineSteamProvider::ClearSessionDelegates()
{
    if (CreateHandle.IsValid()) Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
    if (FindHandle.IsValid()) Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
    if (JoinHandle.IsValid()) Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
    if (DestroyHandle.IsValid()) Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
    if (UpdateHandle.IsValid()) Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(UpdateHandle);
    CreateHandle.Reset();
    FindHandle.Reset();
    JoinHandle.Reset();
    DestroyHandle.Reset();
    UpdateHandle.Reset();
}
