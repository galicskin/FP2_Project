#pragma once

#include "CoreMinimal.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "PFOnlineProvider.h"

class IOnlineSubsystem;

class FPFOnlineSteamProvider final : public IPFOnlineProvider
{
public:
    explicit FPFOnlineSteamProvider(IOnlineSubsystem* InSubsystem);
    virtual ~FPFOnlineSteamProvider() override;

    virtual bool IsAvailable() const override;
    virtual void Shutdown() override;
    virtual bool CreateLobby(const FPFLobbyCreateRequest& Request, FPFOnLobbyComplete Completion) override;
    virtual bool FindLobbies(const FPFLobbySearchRequest& Request, FPFOnFindLobbiesComplete Completion) override;
    virtual bool JoinLobby(const FPFLobbyId& LobbyId, FPFOnLobbyComplete Completion) override;
    virtual bool LeaveLobby(FPFOnOperationComplete Completion) override;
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
    void ClearSessionDelegates();

    IOnlineSubsystem* Subsystem = nullptr;
    IOnlineSessionPtr Sessions;
    TSharedPtr<FOnlineSessionSearch> ActiveSearch;
    FString ActiveProtocolVersion;
    FPFLobbyId DirectJoinLobbyId;
    ESearchPurpose SearchPurpose = ESearchPurpose::PublicDiscovery;
    FOnlineSessionSearchResult PendingJoinSearchResult;

    FPFOnLobbyComplete PendingLobbyCompletion;
    FPFOnFindLobbiesComplete PendingFindCompletion;
    FPFOnOperationComplete PendingOperationCompletion;

    FDelegateHandle CreateHandle;
    FDelegateHandle FindHandle;
    FDelegateHandle JoinHandle;
    FDelegateHandle DestroyHandle;
    FDelegateHandle UpdateHandle;
};
