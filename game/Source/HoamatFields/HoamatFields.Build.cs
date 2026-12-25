using UnrealBuildTool;

public class HoamatFields : ModuleRules
{
	public HoamatFields(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// every file by itself: they use the same short names for their own helpers
		bUseUnity = false;

		// engine only; the neighbours come in through HoamatFieldsGame.h
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json", "Landscape", "RenderCore", "RHI" });
	}
}
