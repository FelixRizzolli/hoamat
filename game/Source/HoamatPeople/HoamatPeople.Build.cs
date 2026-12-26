using UnrealBuildTool;

public class HoamatPeople : ModuleRules
{
	public HoamatPeople(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// the files share short names in their anonymous namespaces
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json", "RenderCore" });
	}
}
