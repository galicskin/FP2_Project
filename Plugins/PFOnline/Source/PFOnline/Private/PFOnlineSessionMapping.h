#pragma once

#include "CoreMinimal.h"
#include "OnlineSessionSettings.h"
#include "PFOnlineTypes.h"

namespace PFOnline
{
    inline const FName LobbyDisplayNameKey(TEXT("PF_LOBBY_NAME"));
    inline const FName ProtocolVersionKey(TEXT("PF_PROTOCOL_VERSION"));
    inline const FName MatchStateKey(TEXT("PF_MATCH_STATE"));
    inline const FName JoinableKey(TEXT("PF_JOINABLE"));
    inline const FName VisibilityKey(TEXT("PF_VISIBILITY"));

    FOnlineSessionSettings BuildLobbySettings(const FPFLobbyCreateRequest& Request);

    FPFLobbySummary MapLobby(
        const FString& LobbyId,
        const FString& OwnerId,
        const FString& OwnerDisplayName,
        int32 CurrentMembers,
        const FOnlineSessionSettings& Settings);

    EPFOnlineError ValidateLobbyForJoin(
        const FPFLobbySummary& Lobby,
        const FString& ExpectedProtocolVersion);
    bool ShouldRequestConnection(
        EPFLobbyMatchState PreviousState,
        EPFLobbyMatchState CurrentState,
        bool bIsLobbyOwner);
}
