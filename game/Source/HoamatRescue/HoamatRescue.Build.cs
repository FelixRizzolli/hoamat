using UnrealBuildTool;

public class HoamatRescue : ModuleRules
{
	public HoamatRescue(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// the files share short names in their anonymous namespaces
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		// fires, water and hydrants
		PrivateDependencyModuleNames.AddRange(new string[] { "HoamatDestruction" });
	}
}
