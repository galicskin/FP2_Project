#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PFOnlineTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineValidSteamLobbyIdTest,
    "PFOnline.Types.ValidSteamLobbyId",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineValidSteamLobbyIdTest::RunTest(const FString& Parameters)
{
    FPFLobbyId LobbyId;

    TestTrue(TEXT("A nonzero uint64 decimal Steam Lobby ID parses"),
        FPFLobbyId::TryParseSteamLobbyId(TEXT("109775241012345678"), LobbyId));
    TestEqual(TEXT("Parsed value is preserved exactly"), LobbyId.Value, FString(TEXT("109775241012345678")));

    FPFLobbyId CanonicalLobbyId;
    TestTrue(TEXT("Leading zero input remains valid"),
        FPFLobbyId::TryParseSteamLobbyId(TEXT("000109775241012345678"), CanonicalLobbyId));
    TestEqual(TEXT("Parsed value is stored canonically"),
        CanonicalLobbyId.Value, FString(TEXT("109775241012345678")));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineInvalidSteamLobbyIdTest,
    "PFOnline.Types.InvalidSteamLobbyId",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineInvalidSteamLobbyIdTest::RunTest(const FString& Parameters)
{
    const TArray<FString> InvalidValues =
    {
        TEXT(""),
        TEXT("not-a-lobby"),
        TEXT("0"),
        TEXT("18446744073709551616")
    };

    for (const FString& InvalidValue : InvalidValues)
    {
        FPFLobbyId LobbyId;
        TestFalse(*FString::Printf(TEXT("'%s' is rejected"), *InvalidValue),
            FPFLobbyId::TryParseSteamLobbyId(InvalidValue, LobbyId));
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineDefaultResultTest,
    "PFOnline.Types.DefaultResult",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineDefaultResultTest::RunTest(const FString& Parameters)
{
    const FPFOnlineResult Result;

    TestFalse(TEXT("A default result is not successful"), Result.bSuccess);
    TestEqual(TEXT("A default result reports unknown provider failure"),
        Result.Error, EPFOnlineError::UnknownProviderFailure);

    return true;
}

#endif
