using UnrealBuildTool;

public class HoamatCharacter : ModuleRules
{
	public HoamatCharacter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// the files keep their helpers in anonymous namespaces, with the same names in several files
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "AnimGraphRuntime", "RigLogicModule", "HairStrandsCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "Json", "RenderCore", "RHI" });
	}
}
