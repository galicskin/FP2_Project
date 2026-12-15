#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "PFOnlineTypes.h"
#include "PFOnlineSubsystem.generated.h"

class IPFOnlineProvider;
class FPFOnlineSubsystemTestAccessor;
class UWorld;
class UNetConnection;
class UNetDriver;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPFOnlineResultEvent, FPFOnlineResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
    FPFOnlineLobbyEvent, FPFOnlineResult, Result, FPFLobbySummary, Lobby);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
    FPFOnlineSearchEvent, FPFOnlineResult, Result, const TArray<FPFLobbySummary>&, Lobbies);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FPFOnlineServiceStateEvent, EPFOnlineServiceState, State);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FPFOnlineMembersEvent, const TArray<FPFUserId>&, Members);

UCLASS()
class PFONLINE_API UPFOnlineSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult CreateLobby(const FPFLobbyCreateRequest& Request);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult FindLobbies(const FPFLobbySearchRequest& Request);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult JoinLobbyById(const FString& LobbyIdText);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult JoinLobby(const FPFLobbyId& LobbyId);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult LeaveLobby();

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult OpenInviteUI();

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult SetLobbyJoinable(bool bJoinable);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult SetMatchState(EPFLobbyMatchState MatchState);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult StartListenMatch(const FString& MapPath, const FString& Options);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult ReturnToLobby(const FString& MapPath);

    UFUNCTION(BlueprintCallable, Category = "PF Online")
    FPFOnlineResult CancelFindLobbies();

    UFUNCTION(BlueprintPure, Category = "PF Online")
    EPFOnlineServiceState GetServiceState() const { return ServiceState; }

    UFUNCTION(BlueprintPure, Category = "PF Online")
    FPFLobbySummary GetCurrentLobby() const { return CurrentLobby; }

    UFUNCTION(BlueprintPure, Category = "PF Online")
    const TArray<FPFUserId>& GetLobbyMembers() const { return LobbyMembers; }

    UFUNCTION(BlueprintPure, Category = "PF Online")
    bool IsLobbyOwner() const;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineServiceStateEvent OnServiceStateChanged;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineLobbyEvent OnLobbyCreated;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineSearchEvent OnLobbySearchCompleted;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineLobbyEvent OnLobbyJoined;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineResultEvent OnLobbyLeft;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineMembersEvent OnLobbyMembersChanged;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineLobbyEvent OnInviteAccepted;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineResultEvent OnConnectionStateChanged;

    UPROPERTY(BlueprintAssignable, Category = "PF Online")
    FPFOnlineResultEvent OnOnlineError;

private:
    friend class FPFOnlineSubsystemTestAccessor;

    FPFOnlineResult BeginOperation(EPFOnlineOperation Operation);
    void CompleteOperation(EPFOnlineOperation Operation, const FPFOnlineResult& Result);
    void InstallProvider(TSharedPtr<IPFOnlineProvider> InProvider);
    void ResetProvider();
    bool AcceptsCallback(uint32 CallbackGeneration) const;
    bool ExecuteTravel(const FString& Url, bool bServerTravel);
    void RestoreWaitingAfterTravelFailure(uint32 CallbackGeneration);
    void FinishTravelOperation(
        EPFOnlineOperation Operation,
        EPFLobbyMatchState FinalState,
        const FPFOnlineResult& Result);
    void OnPostLoadMap(UWorld* LoadedWorld);
    void CompletePendingHostTravel();
    void HandlePendingTravelFailure();
    bool PollClientConnection(float DeltaSeconds);

    TSharedPtr<IPFOnlineProvider> Provider;
    EPFOnlineServiceState ServiceState = EPFOnlineServiceState::Unavailable;
    EPFOnlineOperation ActiveOperation = EPFOnlineOperation::None;
    FPFLobbySummary CurrentLobby;
    TArray<FPFUserId> LobbyMembers;
    uint32 LifecycleGeneration = 0;
    uint32 OperationGeneration = 0;
    bool bAcceptCallbacks = false;
    bool bFindCancellationPending = false;
    bool bInviteJoinAdmitted = false;
    TFunction<bool(const FString&, bool)> TravelExecutor;
    FDelegateHandle PostLoadMapHandle;
    FDelegateHandle TravelFailureHandle;
    FDelegateHandle NetworkFailureHandle;
    FTSTicker::FDelegateHandle ClientConnectionTickerHandle;
    EPFOnlineOperation PendingHostTravelOperation = EPFOnlineOperation::None;
    uint32 PendingHostTravelGeneration = 0;
    FString PendingHostDestination;
    bool bClientTravelPending = false;
    TWeakObjectPtr<UNetConnection> PreviousClientConnection;
    TWeakObjectPtr<UNetDriver> PendingClientDriver;
};
