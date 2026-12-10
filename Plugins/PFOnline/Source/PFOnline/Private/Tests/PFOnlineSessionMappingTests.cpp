#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "OnlineSessionSettings.h"
#include "PFOnlineSessionMapping.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlinePublicSettingsTest,
    "PFOnline.SessionMapping.PublicLobbySettings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlinePublicSettingsTest::RunTest(const FString& Parameters)
{
    FPFLobbyCreateRequest Request;
    Request.DisplayName = TEXT("Public Test Lobby");
    Request.MaxMembers = 4;
    Request.Visibility = EPFLobbyVisibility::Public;
    Request.ProtocolVersion = TEXT("7");

    const FOnlineSessionSettings Settings = PFOnline::BuildLobbySettings(Request);

    TestEqual(TEXT("Public connection capacity is preserved"), Settings.NumPublicConnections, 4);
    TestTrue(TEXT("Public Lobby is advertised"), Settings.bShouldAdvertise);
    TestTrue(TEXT("Steam presence and Lobbies use the same path"), Settings.bUsesPresence);
    TestTrue(TEXT("Steam Lobby transport is requested"), Settings.bUseLobbiesIfAvailable);
    TestTrue(TEXT("Waiting Lobby remains joinable as members arrive"), Settings.bAllowJoinInProgress);
    TestTrue(TEXT("Public users may join through presence"), Settings.bAllowJoinViaPresence);
    TestFalse(TEXT("Public Lobby is not friends-only"), Settings.bAllowJoinViaPresenceFriendsOnly);

    FString StoredProtocol;
    Settings.Get(PFOnline::ProtocolVersionKey, StoredProtocol);
    TestEqual(TEXT("Protocol version is advertised"), StoredProtocol, FString(TEXT("7")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineMatchTransitionTest,
    "PFOnline.SessionMapping.DetectsRemoteMatchStart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineMatchTransitionTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("A member connects when the Lobby enters InGame"),
        PFOnline::ShouldRequestConnection(
            EPFLobbyMatchState::Starting, EPFLobbyMatchState::InGame, false));
    TestFalse(TEXT("The owner never client-travels to itself"),
        PFOnline::ShouldRequestConnection(
            EPFLobbyMatchState::Starting, EPFLobbyMatchState::InGame, true));
    TestFalse(TEXT("Repeated InGame observations do not retrigger travel"),
        PFOnline::ShouldRequestConnection(
            EPFLobbyMatchState::InGame, EPFLobbyMatchState::InGame, false));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineVisibilitySettingsTest,
    "PFOnline.SessionMapping.VisibilitySettings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineVisibilitySettingsTest::RunTest(const FString& Parameters)
{
    FPFLobbyCreateRequest Request;
    Request.Visibility = EPFLobbyVisibility::FriendsOnly;
    const FOnlineSessionSettings FriendsSettings = PFOnline::BuildLobbySettings(Request);
    TestTrue(TEXT("Friends-only Lobby is advertised to Steam friends"), FriendsSettings.bShouldAdvertise);
    TestTrue(TEXT("Friends-only presence flag is set"), FriendsSettings.bAllowJoinViaPresenceFriendsOnly);

    Request.Visibility = EPFLobbyVisibility::InviteOnly;
    const FOnlineSessionSettings InviteSettings = PFOnline::BuildLobbySettings(Request);
    TestTrue(TEXT("Invite-only Lobby remains a Steam Lobby"), InviteSettings.bShouldAdvertise);
    TestTrue(TEXT("Invite-only Lobby allows invites"), InviteSettings.bAllowInvites);
    TestFalse(TEXT("Invite-only Lobby rejects presence join"), InviteSettings.bAllowJoinViaPresence);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineLobbyValidationTest,
    "PFOnline.SessionMapping.ValidatesJoinability",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineLobbyValidationTest::RunTest(const FString& Parameters)
{
    FPFLobbySummary Lobby;
    Lobby.LobbyId.Value = TEXT("109775241012345678");
    Lobby.ProtocolVersion = TEXT("3");
    Lobby.MaxMembers = 4;
    Lobby.CurrentMembers = 2;
    Lobby.MatchState = EPFLobbyMatchState::Waiting;
    Lobby.bJoinable = true;

    TestEqual(TEXT("Compatible waiting Lobby is accepted"),
        PFOnline::ValidateLobbyForJoin(Lobby, TEXT("3")), EPFOnlineError::None);

    Lobby.ProtocolVersion = TEXT("4");
    TestEqual(TEXT("Protocol mismatch is rejected"),
        PFOnline::ValidateLobbyForJoin(Lobby, TEXT("3")), EPFOnlineError::IncompatibleBuild);

    Lobby.ProtocolVersion = TEXT("3");
    Lobby.CurrentMembers = 4;
    TestEqual(TEXT("Full Lobby is rejected"),
        PFOnline::ValidateLobbyForJoin(Lobby, TEXT("3")), EPFOnlineError::LobbyFull);

    Lobby.CurrentMembers = 2;
    Lobby.bJoinable = false;
    TestEqual(TEXT("Closed waiting Lobby is rejected"),
        PFOnline::ValidateLobbyForJoin(Lobby, TEXT("3")), EPFOnlineError::LobbyNotJoinable);

    Lobby.bJoinable = true;
    Lobby.MatchState = EPFLobbyMatchState::Starting;
    TestEqual(TEXT("Starting Lobby is rejected as an active match"),
        PFOnline::ValidateLobbyForJoin(Lobby, TEXT("3")), EPFOnlineError::MatchAlreadyStarted);

    Lobby.MatchState = EPFLobbyMatchState::InGame;
    TestEqual(TEXT("In-game Lobby is rejected as an active match"),
        PFOnline::ValidateLobbyForJoin(Lobby, TEXT("3")), EPFOnlineError::MatchAlreadyStarted);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineLobbyMappingTest,
    "PFOnline.SessionMapping.MapsNormalizedLobby",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineLobbyMappingTest::RunTest(const FString& Parameters)
{
    FOnlineSessionSettings Settings;
    Settings.NumPublicConnections = 4;
    Settings.Set(PFOnline::LobbyDisplayNameKey, FString(TEXT("Mapped Lobby")), EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(PFOnline::ProtocolVersionKey, FString(TEXT("12")), EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(PFOnline::MatchStateKey, static_cast<int32>(EPFLobbyMatchState::Waiting), EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(PFOnline::JoinableKey, true, EOnlineDataAdvertisementType::ViaOnlineService);
    Settings.Set(PFOnline::VisibilityKey, static_cast<int32>(EPFLobbyVisibility::Public), EOnlineDataAdvertisementType::ViaOnlineService);

    const FPFLobbySummary Lobby = PFOnline::MapLobby(
        TEXT("109775241012345678"), TEXT("76561198000000000"), TEXT("Owner"), 2, Settings);

    TestEqual(TEXT("Lobby ID maps"), Lobby.LobbyId.Value, FString(TEXT("109775241012345678")));
    TestEqual(TEXT("Owner ID maps"), Lobby.OwnerId.Value, FString(TEXT("76561198000000000")));
    TestEqual(TEXT("Display name maps"), Lobby.DisplayName, FString(TEXT("Mapped Lobby")));
    TestEqual(TEXT("Current members map"), Lobby.CurrentMembers, 2);
    TestEqual(TEXT("Maximum members map"), Lobby.MaxMembers, 4);
    TestTrue(TEXT("Joinability maps"), Lobby.bJoinable);
    return true;
}

#endif
