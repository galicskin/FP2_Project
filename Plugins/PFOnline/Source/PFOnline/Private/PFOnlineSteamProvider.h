#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Interfaces/OnlineExternalUIInterface.h"
#include "OnlineSessionSettings.h"
#include "PFOnlineProvider.h"

class IOnlineSubsystem;

class FPFOnlineSteamProvider final : public IPFOnlineProvider
{
public:
    explicit FPFOnlineSteamProvider(IOnlineSubsystem* InSubsystem);
    virtual ~FPFOnlineSteamProvider() override;

    virtual bool IsAvailable() const override;
    virtual bool IsLobbyOwner() const override;
    virtual void Shutdown() override;
    virtual void SetInviteAcceptedHandler(FPFOnLobbyComplete Handler) override;
    virtual void SetConnectRequestedHandler(FPFOnConnectRequested Handler) override;
    virtual void SetLobbyObservedHandler(FPFOnLobbyObserved Handler) override;
    virtual void SetInviteAdmissionHandler(FPFOnInviteAdmission Handler) override;
    virtual bool CreateLobby(const FPFLobbyCreateRequest& Request, FPFOnLobbyComplete Completion) override;
    virtual bool FindLobbies(const FPFLobbySearchRequest& Request, FPFOnFindLobbiesComplete Completion) override;
    virtual bool CancelFindLobbies(FPFOnOperationComplete Completion) override;
    virtual bool JoinLobby(const FPFLobbyId& LobbyId, FPFOnLobbyComplete Completion) override;
    virtual bool LeaveLobby(FPFOnOperationComplete Completion) override;
    virtual bool OpenInviteUI(FPFOnOperationComplete Completion) override;
    virtual bool SetLobbyJoinable(bool bJoinable, FPFOnOperationComplete Completion) override;
    virtual bool SetMatchState(EPFLobbyMatchState MatchState, FPFOnOperationComplete Completion) override;

    static const FName LobbySessionName;

private:
    enum class ESearchPurpose : uint8
    {
        PublicDiscovery,
        DirectIdJoin
    };

    bool BeginSearch(const FPFLobbySearchRequest& Request, ESearchPurpose Purpose);
    FPFLobbySummary MapSearchResult(const FOnlineSessionSearchResult& SearchResult) const;
    void OnCreateSessionComplete(FName SessionName, bool bWasSuccessful);
    void OnFindSessionsComplete(bool bWasSuccessful);
    void OnJoinSessionComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result);
    void OnDestroySessionComplete(FName SessionName, bool bWasSuccessful);
    void OnUpdateSessionComplete(FName SessionName, bool bWasSuccessful);
    void OnInviteAccepted(
        bool bWasSuccessful,
        int32 ControllerId,
        FUniqueNetIdPtr UserId,
        const FOnlineSessionSearchResult& InviteResult);
    bool TickLobbyObservation(float DeltaSeconds);
    void ObserveNamedLobby();
    void ClearSessionDelegates();

    IOnlineSubsystem* Subsystem = nullptr;
    IOnlineSessionPtr Sessions;
    IOnlineExternalUIPtr ExternalUI;
    TSharedPtr<FOnlineSessionSearch> ActiveSearch;
    FString ActiveProtocolVersion;
    FPFLobbyId DirectJoinLobbyId;
    ESearchPurpose SearchPurpose = ESearchPurpose::PublicDiscovery;
    FOnlineSessionSearchResult PendingJoinSearchResult;

    FPFOnLobbyComplete PendingLobbyCompletion;
    FPFOnFindLobbiesComplete PendingFindCompletion;
    FPFOnOperationComplete PendingOperationCompletion;
    FPFOnOperationComplete PendingCancelFindCompletion;
    FPFOnLobbyComplete InviteAcceptedHandler;
    FPFOnConnectRequested ConnectRequestedHandler;
    FPFOnLobbyObserved LobbyObservedHandler;
    FPFOnInviteAdmission InviteAdmissionHandler;
    bool bJoiningFromInvite = false;
    bool bCancelFindPending = false;
    uint64 LobbyAttemptId = 0;
    uint64 PendingLobbyAttemptId = 0;
    uint64 SessionOperationAttemptId = 0;
    bool bHasObservedMatchState = false;
    EPFLobbyMatchState ObservedMatchState = EPFLobbyMatchState::Waiting;
    TArray<FPFUserId> ObservedMembers;
    FPFLobbySummary ObservedLobby;

    FDelegateHandle CreateHandle;
    FDelegateHandle FindHandle;
    FDelegateHandle JoinHandle;
    FDelegateHandle DestroyHandle;
    FDelegateHandle UpdateHandle;
    FDelegateHandle InviteAcceptedHandle;
    FTSTicker::FDelegateHandle LobbyObservationTickerHandle;
};
