using System.IO;
using UnrealBuildTool;

/** Connects the modules of the game with each other, so that they need not know one another. */
public class HoamatTogether : ModuleRules
{
	public HoamatTogether(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// several files use the same names for things of their own
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "EnhancedInput", "InputCore", "Json", "RenderCore", "Slate", "SlateCore", "HoamatVehicles" });

		// a module that is not there is left out, with everything that belongs to it
		foreach (string Name in new string[] { "Sound", "Tasks", "Save", "Player", "Sky", "Traffic", "People", "UI", "Destruction", "Animals", "Fields" })
		{
			bool bThere = File.Exists(Path.Combine(ModuleDirectory, "..", "Hoamat" + Name, "Hoamat" + Name + ".Build.cs"));
			PrivateDefinitions.Add("WITH_HOAMAT_" + Name.ToUpperInvariant() + "=" + (bThere ? "1" : "0"));
			if (bThere)
			{
				PrivateDependencyModuleNames.Add("Hoamat" + Name);
			}
		}
		// the vehicles with their own solver, damage and telemetry
		bool bDriving = File.Exists(Path.Combine(ModuleDirectory, "..", "HoamatVehicles", "Public", "HoamatVehicleTypes.h"));
		PrivateDefinitions.Add("WITH_HOAMAT_DRIVING=" + (bDriving ? "1" : "0"));
	}
}
