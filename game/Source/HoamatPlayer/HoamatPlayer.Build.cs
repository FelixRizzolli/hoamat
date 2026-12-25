using UnrealBuildTool;

public class HoamatPlayer : ModuleRules
{
	public HoamatPlayer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" });
		PrivateDependencyModuleNames.AddRange(new string[] { "AnimationCore", "Json", "JsonUtilities", "PhysicsCore" });
	}
}
