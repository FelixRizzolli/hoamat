using UnrealBuildTool;

public class HoamatSound : ModuleRules
{
	public HoamatSound(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "AudioMixer" });
		PrivateDependencyModuleNames.AddRange(new string[] { "AudioExtensions", "ChaosVehicles", "Json", "PhysicsCore", "SignalProcessing" });
	}
}
