using UnrealBuildTool;

public class PFOnline : ModuleRules
{
    public PFOnline(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new[]
        {
            "Core",
            "CoreUObject",
            "Engine"
        });

        PrivateDependencyModuleNames.AddRange(new[]
        {
            "OnlineSubsystem",
            "OnlineSubsystemUtils",
            "OnlineSubsystemSteam",
            "Projects"
        });

        AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
    }
}
