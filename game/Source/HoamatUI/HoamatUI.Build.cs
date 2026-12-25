using UnrealBuildTool;

public class HoamatUI : ModuleRules
{
	public HoamatUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "HoamatSave", "HoamatVehicles" });
		// only for the test of the volume sliders; HoamatTogether connects them
		PrivateDependencyModuleNames.Add("HoamatSound");
		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "ChaosVehicles", "Json", "MoviePlayer", "RenderCore", "RHI", "Slate", "SlateCore" });
	}
}
