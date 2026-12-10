#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "PFOnlineProvider.h"
#include "PFOnlineSubsystem.h"
#include "PFOnlineSubsystemTestAccessor.h"

struct FPFOnlineTravelFakeState
{
    TArray<bool> JoinabilityChanges;
    TArray<EPFLobbyMatchState> MatchStateChanges;
};

class FPFOnlineTravelFakeProvider final : public IPFOnlineProvider
{
public:
    explicit FPFOnlineTravelFakeProvider(TSharedRef<FPFOnlineTravelFakeState> InState)
        : State(MoveTemp(InState))
    {
    }

    virtual bool IsAvailable() const override { return true; }
    virtual void Shutdown() override { }
    virtual bool IsLobbyOwner() const override { return true; }

    virtual bool SetLobbyJoinable(bool bJoinable, FPFOnOperationComplete Completion) override
    {
        State->JoinabilityChanges.Add(bJoinable);
        Completion(FPFOnlineResult::Success(EPFOnlineOperation::UpdateLobby));
        return true;
    }

    virtual bool SetMatchState(EPFLobbyMatchState MatchState, FPFOnOperationComplete Completion) override
    {
        State->MatchStateChanges.Add(MatchState);
        Completion(FPFOnlineResult::Success(EPFOnlineOperation::UpdateLobby));
        return true;
    }

private:
    TSharedRef<FPFOnlineTravelFakeState> State;
};

static UPFOnlineSubsystem* CreateTravelTestSubsystem(
    TSharedRef<FPFOnlineTravelFakeState>& OutState,
    bool bTravelSucceeds,
    TArray<FString>& OutTravelUrls)
{
    UGameInstance* GameInstance = NewObject<UGameInstance>();
    UPFOnlineSubsystem* Subsystem = NewObject<UPFOnlineSubsystem>(GameInstance);
    OutState = MakeShared<FPFOnlineTravelFakeState>();
    FPFOnlineSubsystemTestAccessor::InstallProvider(
        *Subsystem, MakeShared<FPFOnlineTravelFakeProvider>(OutState));

    FPFLobbySummary Lobby;
    Lobby.LobbyId.Value = TEXT("109775241012345678");
    Lobby.MatchState = EPFLobbyMatchState::Waiting;
    Lobby.bJoinable = true;
    FPFOnlineSubsystemTestAccessor::SetCurrentLobby(*Subsystem, Lobby);
    FPFOnlineSubsystemTestAccessor::SetTravelExecutor(
        *Subsystem,
        [&OutTravelUrls, bTravelSucceeds](const FString& Url, bool bServerTravel)
        {
            OutTravelUrls.Add(Url);
            return bTravelSucceeds;
        });
    return Subsystem;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineStartListenMatchTest,
    "PFOnline.Travel.StartsListenMatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineStartListenMatchTest::RunTest(const FString& Parameters)
{
    TSharedRef<FPFOnlineTravelFakeState> State = MakeShared<FPFOnlineTravelFakeState>();
    TArray<FString> TravelUrls;
    UPFOnlineSubsystem* Subsystem = CreateTravelTestSubsystem(State, true, TravelUrls);

    const FPFOnlineResult Result = Subsystem->StartListenMatch(TEXT("/Game/Maps/Match"), TEXT("Mode=Coop"));
    FPFOnlineSubsystemTestAccessor::CompletePendingHostTravel(*Subsystem);

    TestTrue(TEXT("Start request is accepted"), Result.bSuccess);
    TestEqual(TEXT("Lobby closes before travel"), State->JoinabilityChanges, TArray<bool>({ false }));
    TestEqual(TEXT("Lobby moves through Starting and InGame"), State->MatchStateChanges,
        TArray<EPFLobbyMatchState>({ EPFLobbyMatchState::Starting, EPFLobbyMatchState::InGame }));
    TestEqual(TEXT("Listen travel URL is built"), TravelUrls,
        TArray<FString>({ TEXT("/Game/Maps/Match?listen?Mode=Coop") }));
    TestEqual(TEXT("Current Lobby reaches InGame"),
        Subsystem->GetCurrentLobby().MatchState, EPFLobbyMatchState::InGame);
    TestEqual(TEXT("Lobby identity is preserved"),
        Subsystem->GetCurrentLobby().LobbyId.Value, FString(TEXT("109775241012345678")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineTravelFailureTest,
    "PFOnline.Travel.RestoresWaitingAfterTravelFailure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineTravelFailureTest::RunTest(const FString& Parameters)
{
    TSharedRef<FPFOnlineTravelFakeState> State = MakeShared<FPFOnlineTravelFakeState>();
    TArray<FString> TravelUrls;
    UPFOnlineSubsystem* Subsystem = CreateTravelTestSubsystem(State, false, TravelUrls);

    Subsystem->StartListenMatch(TEXT("/Game/Maps/Match"), FString());

    TestEqual(TEXT("Failure restores Waiting state"), State->MatchStateChanges,
        TArray<EPFLobbyMatchState>({ EPFLobbyMatchState::Starting, EPFLobbyMatchState::Waiting }));
    TestEqual(TEXT("Failure reopens the Lobby"), State->JoinabilityChanges,
        TArray<bool>({ false, true }));
    TestEqual(TEXT("Current Lobby returns to Waiting"),
        Subsystem->GetCurrentLobby().MatchState, EPFLobbyMatchState::Waiting);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineReturnToLobbyTest,
    "PFOnline.Travel.ReturnsToRetainedLobby",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineReturnToLobbyTest::RunTest(const FString& Parameters)
{
    TSharedRef<FPFOnlineTravelFakeState> State = MakeShared<FPFOnlineTravelFakeState>();
    TArray<FString> TravelUrls;
    UPFOnlineSubsystem* Subsystem = CreateTravelTestSubsystem(State, true, TravelUrls);
    Subsystem->StartListenMatch(TEXT("/Game/Maps/Match"), FString());
    FPFOnlineSubsystemTestAccessor::CompletePendingHostTravel(*Subsystem);
    State->JoinabilityChanges.Reset();
    State->MatchStateChanges.Reset();
    TravelUrls.Reset();

    const FPFOnlineResult Result = Subsystem->ReturnToLobby(TEXT("/Game/Maps/Lobby"));
    FPFOnlineSubsystemTestAccessor::CompletePendingHostTravel(*Subsystem);

    TestTrue(TEXT("Return request is accepted"), Result.bSuccess);
    TestEqual(TEXT("Lobby moves through Returning and Waiting"), State->MatchStateChanges,
        TArray<EPFLobbyMatchState>({ EPFLobbyMatchState::Returning, EPFLobbyMatchState::Waiting }));
    TestEqual(TEXT("Lobby reopens only after return"), State->JoinabilityChanges, TArray<bool>({ true }));
    TestEqual(TEXT("Return uses server travel without a new Lobby"), TravelUrls,
        TArray<FString>({ TEXT("/Game/Maps/Lobby?listen") }));
    TestEqual(TEXT("Lobby identity is retained"),
        Subsystem->GetCurrentLobby().LobbyId.Value, FString(TEXT("109775241012345678")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineTravelSourceStateTest,
    "PFOnline.Travel.RequiresLegalSourceState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineTravelSourceStateTest::RunTest(const FString& Parameters)
{
    TSharedRef<FPFOnlineTravelFakeState> State = MakeShared<FPFOnlineTravelFakeState>();
    TArray<FString> TravelUrls;
    UPFOnlineSubsystem* Subsystem = CreateTravelTestSubsystem(State, true, TravelUrls);
    FPFLobbySummary Lobby = Subsystem->GetCurrentLobby();
    Lobby.MatchState = EPFLobbyMatchState::InGame;
    FPFOnlineSubsystemTestAccessor::SetCurrentLobby(*Subsystem, Lobby);
    TestEqual(TEXT("A running match cannot be started again"),
        Subsystem->StartListenMatch(TEXT("/Game/Maps/Match"), {}).Error,
        EPFOnlineError::InvalidRequest);

    Lobby.MatchState = EPFLobbyMatchState::Waiting;
    FPFOnlineSubsystemTestAccessor::SetCurrentLobby(*Subsystem, Lobby);
    TestEqual(TEXT("Waiting cannot bypass match return"),
        Subsystem->ReturnToLobby(TEXT("/Game/Maps/Lobby")).Error,
        EPFOnlineError::InvalidRequest);
    return true;
}

#endif
