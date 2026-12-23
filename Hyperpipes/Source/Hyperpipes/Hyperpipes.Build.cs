using UnrealBuildTool;

public class Hyperpipes : ModuleRules
{
    public Hyperpipes(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        // Same list as Teleport Logistics: FactoryGame's public headers pull these in.
        PublicDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "FactoryGame", "SML",
            "InputCore", "Slate", "SlateCore", "UMG", "NetCore", "PhysicsCore",
            "DeveloperSettings", "GeometryCollectionEngine", "AnimGraphRuntime", "AssetRegistry",
            "NavigationSystem", "AIModule", "GameplayTasks", "RenderCore", "CinematicCamera",
            "Foliage", "GameplayTags", "EnhancedInput"
        });
        // scripts/self-test.sh: the in-game checks (Private/SelfTest.inl) are compiled into test builds only.
        bool SelfTest = System.Environment.GetEnvironmentVariable("HYPERPIPES_SELFTEST") == "1";
        PublicDefinitions.Add("HYPERPIPES_SELFTEST=" + (SelfTest ? "1" : "0"));
    }
}
