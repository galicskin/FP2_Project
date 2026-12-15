#include "PFOnlineSteamProvider.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSubsystem.h"
#include "PFOnlineSessionMapping.h"
#include "PFOnlineAsyncOperation.h"
#include "Containers/Ticker.h"
#include <steam/steam_api.h>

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
        LobbyObservationTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateRaw(this, &FPFOnlineSteamProvider::TickLobbyObservation), 0.25f);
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

void FPFOnlineSteamProvider::SetLobbyObservedHandler(FPFOnLobbyObserved Handler)
{
    LobbyObservedHandler = MoveTemp(Handler);
}

void FPFOnlineSteamProvider::SetInviteAdmissionHandler(FPFOnInviteAdmission Handler)
{
    InviteAdmissionHandler = MoveTemp(Handler);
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
    }
    if (LobbyObservationTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(LobbyObservationTickerHandle);
        LobbyObservationTickerHandle.Reset();
    }

    ActiveSearch.Reset();
    PendingLobbyCompletion = nullptr;
    PendingFindCompletion = nullptr;
    PendingOperationCompletion = nullptr;
    PendingCancelFindCompletion = nullptr;
    InviteAcceptedHandler = nullptr;
    ConnectRequestedHandler = nullptr;
    LobbyObservedHandler = nullptr;
    InviteAdmissionHandler = nullptr;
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
    const uint64 AttemptId = ++LobbyAttemptId;
    PendingLobbyAttemptId = AttemptId;
    PendingLobbyCompletion = MoveTemp(Completion);
    CreateHandle = Sessions->AddOnCreateSessionCompleteDelegate_Handle(
        FOnCreateSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnCreateSessionComplete));

    if (!Sessions->CreateSession(0, LobbySessionName, PFOnline::BuildLobbySettings(Request)))
    {
        if (LobbyAttemptId != AttemptId || !PendingLobbyCompletion)
        {
            return true;
        }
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

bool FPFOnlineSteamProvider::CancelFindLobbies(FPFOnOperationComplete Completion)
{
    if (!Sessions.IsValid() || SearchPurpose != ESearchPurpose::PublicDiscovery
        || !ActiveSearch.IsValid() || !PendingFindCompletion)
    {
        return false;
    }
    const bool bCancelRequested = Sessions->CancelFindSessions();
    if (!bCancelRequested)
    {
        return false;
    }
    bCancelFindPending = true;
    PendingCancelFindCompletion = MoveTemp(Completion);
    return bCancelRequested;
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
    PendingLobbyAttemptId = ++LobbyAttemptId;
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
    if (SessionName != LobbySessionName)
    {
        return;
    }
    Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
    CreateHandle.Reset();
    FPFOnLobbyComplete Completion = PFOnline::TakeCompletion(PendingLobbyCompletion);
    if (!Completion)
    {
        return;
    }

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

    if (bCancelFindPending)
    {
        bCancelFindPending = false;
        ActiveSearch.Reset();
        PendingFindCompletion = nullptr;
        FPFOnOperationComplete Completion = PFOnline::TakeCompletion(PendingCancelFindCompletion);
        if (Completion)
        {
            Completion(FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies));
        }
        return;
    }

    TArray<FPFLobbySummary> Lobbies;
    FOnlineSessionSearchResult MatchingResult;
    bool bFoundDirectLobby = false;
    EPFOnlineError DirectJoinError = EPFOnlineError::LobbyNotFound;

    if (bWasSuccessful && ActiveSearch.IsValid())
    {
        for (const FOnlineSessionSearchResult& SearchResult : ActiveSearch->SearchResults)
        {
            FPFLobbySummary Lobby = MapSearchResult(SearchResult);
            const EPFOnlineError ValidationError = PFOnline::ValidateLobbyForJoin(Lobby, ActiveProtocolVersion);
            if (SearchPurpose == ESearchPurpose::DirectIdJoin && Lobby.LobbyId == DirectJoinLobbyId)
            {
                DirectJoinError = ValidationError;
                if (ValidationError == EPFOnlineError::None)
                {
                    MatchingResult = SearchResult;
                    bFoundDirectLobby = true;
                }
            }
            if (ValidationError != EPFOnlineError::None)
            {
                continue;
            }
            Lobbies.Add(Lobby);
        }
    }

    ActiveSearch.Reset();

    if (SearchPurpose == ESearchPurpose::PublicDiscovery)
    {
        FPFOnFindLobbiesComplete Completion = PFOnline::TakeCompletion(PendingFindCompletion);
        if (Completion) Completion(
            bWasSuccessful
                ? FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies)
                : FPFOnlineResult::Failure(EPFOnlineOperation::FindLobbies, EPFOnlineError::UnknownProviderFailure),
            Lobbies);
        return;
    }

    if (!bWasSuccessful || !bFoundDirectLobby)
    {
        FPFOnLobbyComplete Completion = PFOnline::TakeCompletion(PendingLobbyCompletion);
        if (Completion) Completion(FPFOnlineResult::Failure(
            EPFOnlineOperation::JoinLobby,
            bWasSuccessful ? DirectJoinError : EPFOnlineError::UnknownProviderFailure), {});
        return;
    }

    PendingJoinSearchResult = MatchingResult;
    const uint64 AttemptId = PendingLobbyAttemptId;
    JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(
        FOnJoinSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnJoinSessionComplete));
    if (!Sessions->JoinSession(0, LobbySessionName, PendingJoinSearchResult))
    {
        if (PendingLobbyAttemptId != AttemptId || !PendingLobbyCompletion)
        {
            return;
        }
        Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
        JoinHandle.Reset();
        FPFOnLobbyComplete Completion = PFOnline::TakeCompletion(PendingLobbyCompletion);
        if (Completion)
        {
            Completion(FPFOnlineResult::Failure(
                EPFOnlineOperation::JoinLobby, EPFOnlineError::ConnectionFailure), {});
        }
    }
}

void FPFOnlineSteamProvider::OnJoinSessionComplete(
    const FName SessionName,
    const EOnJoinSessionCompleteResult::Type Result)
{
    if (SessionName != LobbySessionName)
    {
        return;
    }
    Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
    JoinHandle.Reset();
    FPFOnLobbyComplete Completion = PFOnline::TakeCompletion(PendingLobbyCompletion);
    if (!Completion)
    {
        return;
    }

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
    const uint64 AttemptId = ++SessionOperationAttemptId;
    DestroyHandle = Sessions->AddOnDestroySessionCompleteDelegate_Handle(
        FOnDestroySessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnDestroySessionComplete));
    if (!Sessions->DestroySession(LobbySessionName))
    {
        if (SessionOperationAttemptId != AttemptId || !PendingOperationCompletion)
        {
            return true;
        }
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
    if (SessionName != LobbySessionName)
    {
        return;
    }
    Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
    DestroyHandle.Reset();
    FPFOnOperationComplete Completion = PFOnline::TakeCompletion(PendingOperationCompletion);
    if (!Completion)
    {
        return;
    }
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
    FOnlineSessionSettings UpdatedSettings = Session->SessionSettings;
    UpdatedSettings.Set(PFOnline::JoinableKey, bJoinable, EOnlineDataAdvertisementType::ViaOnlineService);
    UpdatedSettings.bAllowJoinInProgress = bJoinable;
    PendingOperationCompletion = MoveTemp(Completion);
    const uint64 AttemptId = ++SessionOperationAttemptId;
    UpdateHandle = Sessions->AddOnUpdateSessionCompleteDelegate_Handle(
        FOnUpdateSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnUpdateSessionComplete));
    if (!Sessions->UpdateSession(LobbySessionName, UpdatedSettings, true))
    {
        if (SessionOperationAttemptId != AttemptId || !PendingOperationCompletion)
        {
            return true;
        }
        if (UpdateHandle.IsValid()) Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(UpdateHandle);
        UpdateHandle.Reset();
        PendingOperationCompletion = nullptr;
        return false;
    }
    return true;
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
    FOnlineSessionSettings UpdatedSettings = Session->SessionSettings;
    UpdatedSettings.Set(
        PFOnline::MatchStateKey,
        static_cast<int32>(MatchState),
        EOnlineDataAdvertisementType::ViaOnlineService);
    PendingOperationCompletion = MoveTemp(Completion);
    const uint64 AttemptId = ++SessionOperationAttemptId;
    UpdateHandle = Sessions->AddOnUpdateSessionCompleteDelegate_Handle(
        FOnUpdateSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnUpdateSessionComplete));
    if (!Sessions->UpdateSession(LobbySessionName, UpdatedSettings, true))
    {
        if (SessionOperationAttemptId != AttemptId || !PendingOperationCompletion)
        {
            return true;
        }
        if (UpdateHandle.IsValid()) Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(UpdateHandle);
        UpdateHandle.Reset();
        PendingOperationCompletion = nullptr;
        return false;
    }
    return true;
}

void FPFOnlineSteamProvider::OnUpdateSessionComplete(
    const FName SessionName,
    const bool bWasSuccessful)
{
    if (SessionName != LobbySessionName)
    {
        return;
    }
    Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(UpdateHandle);
    UpdateHandle.Reset();
    FPFOnOperationComplete Completion = PFOnline::TakeCompletion(PendingOperationCompletion);
    if (!Completion)
    {
        return;
    }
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
    if (!PFOnline::CanAcceptInvite(
        !!PendingLobbyCompletion, !!PendingFindCompletion, !!PendingOperationCompletion))
    {
        return;
    }
    if (!InviteAdmissionHandler || !InviteAdmissionHandler())
    {
        InviteAcceptedHandler(
            FPFOnlineResult::Failure(
                EPFOnlineOperation::JoinLobby, EPFOnlineError::OperationAlreadyActive), {});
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
    const uint64 AttemptId = ++LobbyAttemptId;
    PendingLobbyAttemptId = AttemptId;
    bJoiningFromInvite = true;
    JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(
        FOnJoinSessionCompleteDelegate::CreateRaw(this, &FPFOnlineSteamProvider::OnJoinSessionComplete));
    if (!Sessions->JoinSession(0, LobbySessionName, PendingJoinSearchResult))
    {
        if (PendingLobbyAttemptId != AttemptId || !PendingLobbyCompletion)
        {
            return;
        }
        Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
        JoinHandle.Reset();
        FPFOnLobbyComplete Completion = PFOnline::TakeCompletion(PendingLobbyCompletion);
        bJoiningFromInvite = false;
        if (Completion)
        {
            Completion(
                FPFOnlineResult::Failure(
                    EPFOnlineOperation::JoinLobby, EPFOnlineError::ConnectionFailure), Lobby);
        }
    }
}

bool FPFOnlineSteamProvider::TickLobbyObservation(const float DeltaSeconds)
{
    ObserveNamedLobby();
    return true;
}

void FPFOnlineSteamProvider::ObserveNamedLobby()
{
    const FNamedOnlineSession* Session = Sessions.IsValid()
        ? Sessions->GetNamedSession(LobbySessionName)
        : nullptr;
    if (!Session)
    {
        if (LobbyObservedHandler && ObservedLobby.LobbyId.IsValid())
        {
            LobbyObservedHandler({}, {});
        }
        bHasObservedMatchState = false;
        ObservedMembers.Reset();
        ObservedLobby = {};
        return;
    }

    FPFLobbyId ConfirmedLobbyId;
    if (!FPFLobbyId::TryParseSteamLobbyId(Session->GetSessionIdStr(), ConfirmedLobbyId))
    {
        return;
    }

    FOnlineSessionSettings EffectiveSettings = Session->SessionSettings;
    ISteamMatchmaking* Matchmaking = SteamMatchmaking();
    const uint64 LobbyIdValue = FCString::Strtoui64(*Session->GetSessionIdStr(), nullptr, 10);
    const CSteamID SteamLobbyId(LobbyIdValue);
    if (Matchmaking && SteamLobbyId.IsValid())
    {
        const auto ReadLobbyString = [Matchmaking, SteamLobbyId](const FName Key)
        {
            return FString(UTF8_TO_TCHAR(Matchmaking->GetLobbyData(
                SteamLobbyId, TCHAR_TO_UTF8(*Key.ToString()))));
        };
        const FString MatchStateText = ReadLobbyString(
            FName(*(PFOnline::MatchStateKey.ToString() + TEXT("_i"))));
        const FString JoinableText = ReadLobbyString(
            FName(*(PFOnline::JoinableKey.ToString() + TEXT("_b"))));
        if (!MatchStateText.IsEmpty())
        {
            EffectiveSettings.Set(
                PFOnline::MatchStateKey, FCString::Atoi(*MatchStateText),
                EOnlineDataAdvertisementType::ViaOnlineService);
        }
        if (!JoinableText.IsEmpty())
        {
            EffectiveSettings.Set(
                PFOnline::JoinableKey, JoinableText.ToBool(),
                EOnlineDataAdvertisementType::ViaOnlineService);
        }
    }

    int32 MatchState = static_cast<int32>(EPFLobbyMatchState::Waiting);
    EffectiveSettings.Get(PFOnline::MatchStateKey, MatchState);
    const EPFLobbyMatchState CurrentState = static_cast<EPFLobbyMatchState>(FMath::Clamp(
        MatchState,
        static_cast<int32>(EPFLobbyMatchState::Waiting),
        static_cast<int32>(EPFLobbyMatchState::Returning)));
    const EPFLobbyMatchState PreviousState = bHasObservedMatchState
        ? ObservedMatchState
        : EPFLobbyMatchState::Waiting;
    bHasObservedMatchState = true;
    ObservedMatchState = CurrentState;

    TArray<FPFUserId> Members;
    const IOnlineIdentityPtr Identity = Subsystem ? Subsystem->GetIdentityInterface() : nullptr;
    auto AddMember = [&Members, &Identity](const FUniqueNetIdRef& PlayerId)
    {
        FPFUserId Member;
        Member.Value = PlayerId->ToString();
        Member.DisplayName = Identity.IsValid() ? Identity->GetPlayerNickname(*PlayerId) : FString();
        if (Member.IsValid() && !Members.Contains(Member)) Members.Add(MoveTemp(Member));
    };
    if (Matchmaking && SteamLobbyId.IsValid())
    {
        const int32 MemberCount = Matchmaking->GetNumLobbyMembers(SteamLobbyId);
        for (int32 Index = 0; Index < MemberCount; ++Index)
        {
            const CSteamID SteamMemberId = Matchmaking->GetLobbyMemberByIndex(SteamLobbyId, Index);
            FPFUserId Member;
            Member.Value = LexToString(SteamMemberId.ConvertToUint64());
            if (ISteamFriends* Friends = SteamFriends())
            {
                Friends->RequestUserInformation(SteamMemberId, true);
                const char* PersonaName = SteamUser() && SteamMemberId == SteamUser()->GetSteamID()
                    ? Friends->GetPersonaName()
                    : Friends->GetFriendPersonaName(SteamMemberId);
                if (PersonaName && PersonaName[0] != '\0')
                {
                    Member.DisplayName = UTF8_TO_TCHAR(PersonaName);
                    if (Member.DisplayName == TEXT("[unknown]"))
                    {
                        Member.DisplayName.Reset();
                    }
                }
            }
            if (Member.DisplayName.IsEmpty() && Identity.IsValid())
            {
                const FUniqueNetIdPtr PlayerId = Identity->CreateUniquePlayerId(Member.Value);
                Member.DisplayName = PlayerId.IsValid()
                    ? Identity->GetPlayerNickname(*PlayerId)
                    : FString();
            }
            if (Member.IsValid() && !Members.Contains(Member)) Members.Add(MoveTemp(Member));
        }
    }
    else
    {
        if (Session->OwningUserId.IsValid()) AddMember(Session->OwningUserId.ToSharedRef());
        for (const FUniqueNetIdRef& PlayerId : Session->RegisteredPlayers) AddMember(PlayerId);
    }

    const FPFLobbySummary CurrentLobby = PFOnline::MapLobby(
        Session->GetSessionIdStr(),
        Session->OwningUserId.IsValid() ? Session->OwningUserId->ToString() : FString(),
        Session->OwningUserName,
        Members.Num(),
        EffectiveSettings);
    const bool bLobbyChanged = !(CurrentLobby.LobbyId == ObservedLobby.LobbyId)
        || CurrentLobby.MatchState != ObservedLobby.MatchState
        || CurrentLobby.bJoinable != ObservedLobby.bJoinable
        || CurrentLobby.CurrentMembers != ObservedLobby.CurrentMembers;
    bool bMemberListChanged = Members.Num() != ObservedMembers.Num();
    for (int32 Index = 0; !bMemberListChanged && Index < Members.Num(); ++Index)
    {
        bMemberListChanged = Members[Index].Value != ObservedMembers[Index].Value
            || Members[Index].DisplayName != ObservedMembers[Index].DisplayName;
    }
    if (LobbyObservedHandler && (bMemberListChanged || bLobbyChanged))
    {
        ObservedMembers = Members;
        ObservedLobby = CurrentLobby;
        LobbyObservedHandler(CurrentLobby, Members);
    }

    if (PFOnline::ShouldRequestConnection(PreviousState, CurrentState, IsLobbyOwner())
        && ConnectRequestedHandler)
    {
        FString ConnectString;
        if (Sessions->GetResolvedConnectString(LobbySessionName, ConnectString) && !ConnectString.IsEmpty())
        {
            ConnectRequestedHandler(ConnectString);
        }
        else
        {
            ConnectRequestedHandler(FString());
        }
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
