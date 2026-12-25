using UnrealBuildTool;

public class Hoamat : ModuleRules
{
	public Hoamat(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "HoamatWorld", "HoamatVehicles", "HoamatCharacter", "HoamatPlayer" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ChaosVehicles" });
	}
}
