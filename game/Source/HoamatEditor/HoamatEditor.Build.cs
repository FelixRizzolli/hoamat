using UnrealBuildTool;

public class HoamatEditor : ModuleRules
{
	public HoamatEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UnrealEd", "HoamatWorld" });
	}
}
