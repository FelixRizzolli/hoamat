using UnrealBuildTool;

public class HoamatEditorTarget : TargetRules
{
	public HoamatEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new string[] { "Hoamat", "HoamatEditor" });
	}
}
