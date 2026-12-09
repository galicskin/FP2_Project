#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "PFOnlineProvider.h"
#include "PFOnlineSubsystem.h"

struct FPFOnlineFakeState
{
    int32 FindCalls = 0;
    int32 JoinCalls = 0;
    int32 LeaveCalls = 0;
    int32 ShutdownCount = 0;
    FPFOnFindLobbiesComplete PendingFind;
    FPFOnLobbyComplete PendingJoin;
    FPFOnOperationComplete PendingLeave;
};

class FPFOnlineFakeProvider final : public IPFOnlineProvider
{
public:
    explicit FPFOnlineFakeProvider(TSharedRef<FPFOnlineFakeState> InState)
        : State(MoveTemp(InState))
    {
    }

    virtual bool IsAvailable() const override { return bAvailable; }
    virtual void Shutdown() override { ++State->ShutdownCount; }

    virtual bool FindLobbies(
        const FPFLobbySearchRequest& Request,
        FPFOnFindLobbiesComplete Completion) override
    {
        ++State->FindCalls;
        State->PendingFind = MoveTemp(Completion);
        return true;
    }

    virtual bool JoinLobby(
        const FPFLobbyId& LobbyId,
        FPFOnLobbyComplete Completion) override
    {
        ++State->JoinCalls;
        State->PendingJoin = MoveTemp(Completion);
        return true;
    }

    virtual bool LeaveLobby(FPFOnOperationComplete Completion) override
    {
        ++State->LeaveCalls;
        State->PendingLeave = MoveTemp(Completion);
        return true;
    }

    bool bAvailable = true;

private:
    TSharedRef<FPFOnlineFakeState> State;
};

class FPFOnlineSubsystemTestAccessor
{
public:
    static TSharedRef<FPFOnlineFakeState> InstallFake(UPFOnlineSubsystem& Subsystem)
    {
        TSharedRef<FPFOnlineFakeState> State = MakeShared<FPFOnlineFakeState>();
        TSharedPtr<FPFOnlineFakeProvider> Fake = MakeShared<FPFOnlineFakeProvider>(State);
        Subsystem.InstallProvider(MoveTemp(Fake));
        return State;
    }

    static void Deinitialize(UPFOnlineSubsystem& Subsystem)
    {
        Subsystem.ResetProvider();
    }
};

static UPFOnlineSubsystem* CreateTestSubsystem()
{
    UGameInstance* GameInstance = NewObject<UGameInstance>();
    return NewObject<UPFOnlineSubsystem>(GameInstance);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemInitializationTest,
    "PFOnline.Subsystem.InitializationState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemInitializationTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    FPFOnlineSubsystemTestAccessor::InstallFake(*Subsystem);

    TestEqual(TEXT("An available provider makes the service ready"),
        Subsystem->GetServiceState(), EPFOnlineServiceState::Ready);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemDuplicateSearchTest,
    "PFOnline.Subsystem.RejectsDuplicateSearch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemDuplicateSearchTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = FPFOnlineSubsystemTestAccessor::InstallFake(*Subsystem);

    const FPFOnlineResult First = Subsystem->FindLobbies(FPFLobbySearchRequest());
    const FPFOnlineResult Second = Subsystem->FindLobbies(FPFLobbySearchRequest());

    TestTrue(TEXT("The first search is accepted"), First.bSuccess);
    TestEqual(TEXT("The second search is rejected as active"),
        Second.Error, EPFOnlineError::OperationAlreadyActive);
    TestEqual(TEXT("Only one provider search starts"), Fake->FindCalls, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemJoinDuringLeaveTest,
    "PFOnline.Subsystem.RejectsJoinDuringLeave",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemJoinDuringLeaveTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = FPFOnlineSubsystemTestAccessor::InstallFake(*Subsystem);
    FPFLobbyId LobbyId;
    FPFLobbyId::TryParseSteamLobbyId(TEXT("109775241012345678"), LobbyId);

    TestTrue(TEXT("Leave starts"), Subsystem->LeaveLobby().bSuccess);
    const FPFOnlineResult JoinResult = Subsystem->JoinLobby(LobbyId);

    TestEqual(TEXT("Join is rejected while leave is active"),
        JoinResult.Error, EPFOnlineError::OperationAlreadyActive);
    TestEqual(TEXT("Provider join is not called"), Fake->JoinCalls, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemInvalidIdTest,
    "PFOnline.Subsystem.RejectsInvalidLobbyId",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemInvalidIdTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = FPFOnlineSubsystemTestAccessor::InstallFake(*Subsystem);

    const FPFOnlineResult Result = Subsystem->JoinLobbyById(TEXT("invalid"));

    TestEqual(TEXT("Invalid text is rejected"), Result.Error, EPFOnlineError::InvalidRequest);
    TestEqual(TEXT("Provider join is not called"), Fake->JoinCalls, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemDeinitializeTest,
    "PFOnline.Subsystem.IgnoresCompletionAfterDeinitialize",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemDeinitializeTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = FPFOnlineSubsystemTestAccessor::InstallFake(*Subsystem);
    Subsystem->FindLobbies(FPFLobbySearchRequest());
    FPFOnFindLobbiesComplete LateCompletion = Fake->PendingFind;

    FPFOnlineSubsystemTestAccessor::Deinitialize(*Subsystem);
    LateCompletion(FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies), {});

    TestEqual(TEXT("Provider shuts down exactly once"), Fake->ShutdownCount, 1);
    TestEqual(TEXT("Subsystem remains unavailable after a late completion"),
        Subsystem->GetServiceState(), EPFOnlineServiceState::Unavailable);
    return true;
}

#endif
