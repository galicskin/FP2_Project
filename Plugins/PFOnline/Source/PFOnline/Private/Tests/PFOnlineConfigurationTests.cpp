#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Interfaces/IPluginManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FPFOnlineSteamSocketsConfigurationTest,
    "PFOnline.Configuration.UsesSteamSocketsRelayDriver",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPFOnlineSteamSocketsConfigurationTest::RunTest(const FString& Parameters)
{
    const TSharedPtr<IPlugin> SteamSockets = IPluginManager::Get().FindPlugin(TEXT("SteamSockets"));
    TestTrue(TEXT("SteamSockets plugin exists"), SteamSockets.IsValid());
    TestTrue(TEXT("SteamSockets plugin is enabled"), SteamSockets.IsValid() && SteamSockets->IsEnabled());

    bool bUseSteamNetworking = false;
    GConfig->GetBool(TEXT("OnlineSubsystemSteam"), TEXT("bUseSteamNetworking"), bUseSteamNetworking, GEngineIni);
    TestTrue(TEXT("Steam networking relay transport is enabled"), bUseSteamNetworking);
    bool bAllowP2PPacketRelay = false;
    GConfig->GetBool(
        TEXT("OnlineSubsystemSteam"), TEXT("bAllowP2PPacketRelay"),
        bAllowP2PPacketRelay, GEngineIni);
    TestTrue(TEXT("Steam P2P packet relay is allowed"), bAllowP2PPacketRelay);
    return true;
}

#endif
