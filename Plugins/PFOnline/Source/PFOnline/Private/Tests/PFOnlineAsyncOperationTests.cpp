#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PFOnlineAsyncOperation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineTakeCompletionOnceTest,
    "PFOnline.AsyncOperation.ConsumesCompletionExactlyOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineTakeCompletionOnceTest::RunTest(const FString& Parameters)
{
    int32 Calls = 0;
    TFunction<void()> Completion = [&Calls]() { ++Calls; };

    TFunction<void()> First = PFOnline::TakeCompletion(Completion);
    TFunction<void()> Second = PFOnline::TakeCompletion(Completion);
    if (First) First();
    if (Second) Second();

    TestEqual(TEXT("Only the first consumer receives the completion"), Calls, 1);
    TestFalse(TEXT("The stored completion is empty after consumption"), !!Completion);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineInviteAdmissionTest,
    "PFOnline.AsyncOperation.RejectsInviteOverlap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineInviteAdmissionTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("An idle provider accepts an invite"),
        PFOnline::CanAcceptInvite(false, false, false));
    TestFalse(TEXT("A create or join operation blocks an invite"),
        PFOnline::CanAcceptInvite(true, false, false));
    TestFalse(TEXT("A search operation blocks an invite"),
        PFOnline::CanAcceptInvite(false, true, false));
    TestFalse(TEXT("An update or leave operation blocks an invite"),
        PFOnline::CanAcceptInvite(false, false, true));
    return true;
}

#endif
