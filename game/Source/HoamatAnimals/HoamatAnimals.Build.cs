using UnrealBuildTool;

public class HoamatAnimals : ModuleRules
{
	public HoamatAnimals(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// the files share short names in their anonymous namespaces
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Json" });
		PrivateDependencyModuleNames.AddRange(new string[] { "RHI" });
	}
}
