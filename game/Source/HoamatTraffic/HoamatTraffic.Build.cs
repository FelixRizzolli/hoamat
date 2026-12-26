using UnrealBuildTool;

public class HoamatTraffic : ModuleRules
{
	public HoamatTraffic(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;		// the simulation keeps its helpers in unnamed namespaces

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json", "RHI" });
	}
}
