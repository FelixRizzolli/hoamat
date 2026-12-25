using UnrealBuildTool;

public class HoamatSave : ModuleRules
{
	public HoamatSave(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Json" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "EngineSettings", "ImageWrapper", "JsonUtilities", "RenderCore", "Renderer", "RHI", "Slate", "SlateCore" });
	}
}
