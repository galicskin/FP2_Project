#pragma once

#include "CoreMinimal.h"
#include "PFOnlineTypes.h"

using FPFOnOperationComplete = TFunction<void(const FPFOnlineResult&)>;
using FPFOnFindLobbiesComplete = TFunction<void(const FPFOnlineResult&, const TArray<FPFLobbySummary>&)>;
using FPFOnLobbyComplete = TFunction<void(const FPFOnlineResult&, const FPFLobbySummary&)>;
using FPFOnConnectRequested = TFunction<void(const FString&)>;
using FPFOnLobbyObserved = TFunction<void(const FPFLobbySummary&, const TArray<FPFUserId>&)>;
using FPFOnInviteAdmission = TFunction<bool()>;

class IPFOnlineProvider
{
public:
    virtual ~IPFOnlineProvider() = default;

    virtual bool IsAvailable() const = 0;
    virtual bool IsLobbyOwner() const { return false; }
    virtual void Shutdown() = 0;
    virtual void SetInviteAcceptedHandler(FPFOnLobbyComplete) { }
    virtual void SetConnectRequestedHandler(FPFOnConnectRequested) { }
    virtual void SetLobbyObservedHandler(FPFOnLobbyObserved) { }
    virtual void SetInviteAdmissionHandler(FPFOnInviteAdmission) { }

    virtual bool CreateLobby(const FPFLobbyCreateRequest&, FPFOnLobbyComplete) { return false; }
    virtual bool FindLobbies(const FPFLobbySearchRequest&, FPFOnFindLobbiesComplete) { return false; }
    virtual bool CancelFindLobbies(FPFOnOperationComplete) { return false; }
    virtual bool JoinLobby(const FPFLobbyId&, FPFOnLobbyComplete) { return false; }
    virtual bool LeaveLobby(FPFOnOperationComplete) { return false; }
    virtual bool OpenInviteUI(FPFOnOperationComplete) { return false; }
    virtual bool SetLobbyJoinable(bool, FPFOnOperationComplete) { return false; }
    virtual bool SetMatchState(EPFLobbyMatchState, FPFOnOperationComplete) { return false; }
};
