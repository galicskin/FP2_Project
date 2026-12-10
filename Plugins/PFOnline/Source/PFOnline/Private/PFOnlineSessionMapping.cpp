#include "PFOnlineSessionMapping.h"

FOnlineSessionSettings PFOnline::BuildLobbySettings(const FPFLobbyCreateRequest& Request)
{
    FOnlineSessionSettings Settings;
    Settings.bIsLANMatch = false;
    Settings.NumPublicConnections = FMath::Clamp(Request.MaxMembers, 2, 4);
    Settings.NumPrivateConnections = 0;
    Settings.bUsesPresence = true;
    Settings.bUseLobbiesIfAvailable = true;
    Settings.bAllowInvites = true;
    Settings.bAllowJoinInProgress = true;
    Settings.bShouldAdvertise = true;
    Settings.bAllowJoinViaPresence = Request.Visibility == EPFLobbyVisibility::Public;
    Settings.bAllowJoinViaPresenceFriendsOnly = Request.Visibility == EPFLobbyVisibility::FriendsOnly;

    Settings.Set(LobbyDisplayNameKey, Request.DisplayName, EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(ProtocolVersionKey, Request.ProtocolVersion, EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(MatchStateKey, static_cast<int32>(EPFLobbyMatchState::Waiting), EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(JoinableKey, true, EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(VisibilityKey, static_cast<int32>(Request.Visibility), EOnlineDataAdvertisementType::ViaOnlineService);
    return Settings;
}

FPFLobbySummary PFOnline::MapLobby(
    const FString& LobbyId,
    const FString& OwnerId,
    const FString& OwnerDisplayName,
    const int32 CurrentMembers,
    const FOnlineSessionSettings& Settings)
{
    FPFLobbySummary Lobby;
    Lobby.LobbyId.Value = LobbyId;
    Lobby.OwnerId.Value = OwnerId;
    Lobby.OwnerDisplayName = OwnerDisplayName;
    Lobby.CurrentMembers = CurrentMembers;
    Lobby.MaxMembers = Settings.NumPublicConnections + Settings.NumPrivateConnections;

    Settings.Get(LobbyDisplayNameKey, Lobby.DisplayName);
    Settings.Get(ProtocolVersionKey, Lobby.ProtocolVersion);
    Settings.Get(JoinableKey, Lobby.bJoinable);

    int32 MatchStateValue = static_cast<int32>(EPFLobbyMatchState::Waiting);
    Settings.Get(MatchStateKey, MatchStateValue);
    if (MatchStateValue >= static_cast<int32>(EPFLobbyMatchState::Waiting)
        && MatchStateValue <= static_cast<int32>(EPFLobbyMatchState::Returning))
    {
        Lobby.MatchState = static_cast<EPFLobbyMatchState>(MatchStateValue);
    }

    int32 VisibilityValue = static_cast<int32>(EPFLobbyVisibility::Public);
    Settings.Get(VisibilityKey, VisibilityValue);
    if (VisibilityValue >= static_cast<int32>(EPFLobbyVisibility::Public)
        && VisibilityValue <= static_cast<int32>(EPFLobbyVisibility::InviteOnly))
    {
        Lobby.Visibility = static_cast<EPFLobbyVisibility>(VisibilityValue);
    }

    return Lobby;
}

EPFOnlineError PFOnline::ValidateLobbyForJoin(
    const FPFLobbySummary& Lobby,
    const FString& ExpectedProtocolVersion)
{
    if (!Lobby.LobbyId.IsValid())
    {
        return EPFOnlineError::LobbyNotFound;
    }
    if (Lobby.ProtocolVersion != ExpectedProtocolVersion)
    {
        return EPFOnlineError::IncompatibleBuild;
    }
    if (Lobby.MaxMembers <= 0 || Lobby.CurrentMembers >= Lobby.MaxMembers)
    {
        return EPFOnlineError::LobbyFull;
    }
    if (Lobby.MatchState != EPFLobbyMatchState::Waiting)
    {
        return EPFOnlineError::MatchAlreadyStarted;
    }
    if (!Lobby.bJoinable)
    {
        return EPFOnlineError::LobbyNotJoinable;
    }
    return EPFOnlineError::None;
}

bool PFOnline::ShouldRequestConnection(
    const EPFLobbyMatchState PreviousState,
    const EPFLobbyMatchState CurrentState,
    const bool bIsLobbyOwner)
{
    return !bIsLobbyOwner
        && PreviousState != EPFLobbyMatchState::InGame
        && CurrentState == EPFLobbyMatchState::InGame;
}
