using UnrealBuildTool;

public class HoamatVehicles : ModuleRules
{
	public HoamatVehicles(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ChaosVehicles" });
		PrivateDependencyModuleNames.AddRange(new string[] { "PhysicsCore" });
	}
}
