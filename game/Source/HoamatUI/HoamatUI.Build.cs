using UnrealBuildTool;

public class HoamatUI : ModuleRules
{
	public HoamatUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "HoamatSave", "HoamatVehicles" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "ChaosVehicles", "Json", "MoviePlayer", "RenderCore", "RHI", "Slate", "SlateCore" });
	}
}
