#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "PFOnlineProvider.h"
#include "PFOnlineSubsystem.h"
#include "PFOnlineSubsystemTestAccessor.h"

struct FPFOnlineFakeState
{
    int32 FindCalls = 0;
    int32 JoinCalls = 0;
    int32 LeaveCalls = 0;
    int32 ShutdownCount = 0;
    int32 CancelFindCalls = 0;
    int32 JoinabilityUpdates = 0;
    int32 MatchStateUpdates = 0;
    bool bOwner = false;
    FPFOnFindLobbiesComplete PendingFind;
    FPFOnLobbyComplete PendingJoin;
    FPFOnOperationComplete PendingLeave;
    FPFOnOperationComplete PendingCancelFind;
    FPFOnLobbyComplete InviteAccepted;
    FPFOnInviteAdmission InviteAdmission;
};

class FPFOnlineFakeProvider final : public IPFOnlineProvider
{
public:
    explicit FPFOnlineFakeProvider(TSharedRef<FPFOnlineFakeState> InState)
        : State(MoveTemp(InState))
    {
    }

    virtual bool IsAvailable() const override { return bAvailable; }
    virtual bool IsLobbyOwner() const override { return State->bOwner; }
    virtual void Shutdown() override { ++State->ShutdownCount; }
    virtual void SetInviteAcceptedHandler(FPFOnLobbyComplete Handler) override
    {
        State->InviteAccepted = MoveTemp(Handler);
    }
    virtual void SetInviteAdmissionHandler(FPFOnInviteAdmission Handler) override
    {
        State->InviteAdmission = MoveTemp(Handler);
    }

    virtual bool FindLobbies(
        const FPFLobbySearchRequest& Request,
        FPFOnFindLobbiesComplete Completion) override
    {
        ++State->FindCalls;
        State->PendingFind = MoveTemp(Completion);
        return true;
    }

    virtual bool CancelFindLobbies(FPFOnOperationComplete Completion) override
    {
        ++State->CancelFindCalls;
        if (State->PendingCancelFind) return false;
        State->PendingCancelFind = MoveTemp(Completion);
        return true;
    }

    virtual bool SetLobbyJoinable(bool, FPFOnOperationComplete Completion) override
    {
        ++State->JoinabilityUpdates;
        Completion(FPFOnlineResult::Success(EPFOnlineOperation::UpdateLobby));
        return true;
    }

    virtual bool SetMatchState(EPFLobbyMatchState, FPFOnOperationComplete Completion) override
    {
        ++State->MatchStateUpdates;
        Completion(FPFOnlineResult::Success(EPFOnlineOperation::UpdateLobby));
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

static TSharedRef<FPFOnlineFakeState> InstallFakeProvider(UPFOnlineSubsystem& Subsystem)
{
    TSharedRef<FPFOnlineFakeState> State = MakeShared<FPFOnlineFakeState>();
    FPFOnlineSubsystemTestAccessor::InstallProvider(
        Subsystem, MakeShared<FPFOnlineFakeProvider>(State));
    return State;
}

static UPFOnlineSubsystem* CreateTestSubsystem();

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemOwnerUpdateGateTest,
    "PFOnline.Subsystem.RestrictsLobbyUpdatesToLegalOwnerTransitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemOwnerUpdateGateTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);
    FPFLobbySummary Lobby;
    Lobby.LobbyId.Value = TEXT("109775241012345678");
    Lobby.MatchState = EPFLobbyMatchState::InGame;
    Lobby.bJoinable = false;
    FPFOnlineSubsystemTestAccessor::SetCurrentLobby(*Subsystem, Lobby);

    TestEqual(TEXT("A member cannot mutate Lobby state"),
        Subsystem->SetMatchState(EPFLobbyMatchState::Waiting).Error,
        EPFOnlineError::InvalidRequest);

    Fake->bOwner = true;
    TestEqual(TEXT("The owner cannot reopen admission during InGame"),
        Subsystem->SetLobbyJoinable(true).Error,
        EPFOnlineError::InvalidRequest);
    TestEqual(TEXT("The owner cannot bypass ReturnToLobby"),
        Subsystem->SetMatchState(EPFLobbyMatchState::Waiting).Error,
        EPFOnlineError::InvalidRequest);
    TestEqual(TEXT("No provider update was attempted"), Fake->JoinabilityUpdates + Fake->MatchStateUpdates, 0);
    return true;
}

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
    InstallFakeProvider(*Subsystem);

    TestEqual(TEXT("An available provider makes the service ready"),
        Subsystem->GetServiceState(), EPFOnlineServiceState::Ready);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemCancelSearchTest,
    "PFOnline.Subsystem.CancelsSearchAndIgnoresLateResult",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemCancelSearchTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);
    TestTrue(TEXT("Search starts"), Subsystem->FindLobbies(FPFLobbySearchRequest()).bSuccess);
    FPFOnFindLobbiesComplete LateCompletion = Fake->PendingFind;

    const FPFOnlineResult CancelResult = Subsystem->CancelFindLobbies();
    const FPFOnlineResult DuplicateCancel = Subsystem->CancelFindLobbies();
    const FPFOnlineResult SearchWhileDraining = Subsystem->FindLobbies(FPFLobbySearchRequest());
    LateCompletion(FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies), {});
    TestEqual(TEXT("A replacement search waits for cancellation to drain"),
        SearchWhileDraining.Error, EPFOnlineError::OperationAlreadyActive);
    Fake->PendingCancelFind(FPFOnlineResult::Success(EPFOnlineOperation::FindLobbies));
    const FPFOnlineResult NextSearch = Subsystem->FindLobbies(FPFLobbySearchRequest());

    TestTrue(TEXT("Cancellation succeeds"), CancelResult.bSuccess);
    TestEqual(TEXT("Duplicate cancellation is rejected"),
        DuplicateCancel.Error, EPFOnlineError::InvalidRequest);
    TestEqual(TEXT("Provider cancellation runs once"), Fake->CancelFindCalls, 1);
    TestTrue(TEXT("A new search may start immediately"), NextSearch.bSuccess);
    TestEqual(TEXT("The replacement search remains active"),
        FPFOnlineSubsystemTestAccessor::GetActiveOperation(*Subsystem),
        EPFOnlineOperation::FindLobbies);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemRejectedInviteDoesNotUnlockJoinTest,
    "PFOnline.Subsystem.RejectedInviteDoesNotUnlockExplicitJoin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemRejectedInviteDoesNotUnlockJoinTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);
    FPFLobbyId LobbyId;
    FPFLobbyId::TryParseSteamLobbyId(TEXT("109775241012345678"), LobbyId);

    TestTrue(TEXT("Explicit join starts"), Subsystem->JoinLobby(LobbyId).bSuccess);
    Fake->InviteAccepted(
        FPFOnlineResult::Failure(
            EPFOnlineOperation::JoinLobby, EPFOnlineError::OperationAlreadyActive), {});

    TestEqual(TEXT("Rejected invite cannot release the explicit join gate"),
        FPFOnlineSubsystemTestAccessor::GetActiveOperation(*Subsystem),
        EPFOnlineOperation::JoinLobby);
    TestEqual(TEXT("Leave remains blocked while explicit join is pending"),
        Subsystem->LeaveLobby().Error, EPFOnlineError::OperationAlreadyActive);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSubsystemDuplicateSearchTest,
    "PFOnline.Subsystem.RejectsDuplicateSearch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSubsystemDuplicateSearchTest::RunTest(const FString& Parameters)
{
    UPFOnlineSubsystem* Subsystem = CreateTestSubsystem();
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);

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
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);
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
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);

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
    const TSharedRef<FPFOnlineFakeState> Fake = InstallFakeProvider(*Subsystem);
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
