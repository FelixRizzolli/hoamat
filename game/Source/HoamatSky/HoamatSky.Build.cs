using UnrealBuildTool;

public class HoamatSky : ModuleRules
{
	public HoamatSky(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json", "JsonUtilities", "Landscape", "RHI", "RenderCore" });

		// read as plain files, so they have to be copied into the packaged game
		RuntimeDependencies.Add("$(ProjectDir)/Content/Hoamat/Sky/Data/*.json", StagedFileType.UFS);
	}
}
