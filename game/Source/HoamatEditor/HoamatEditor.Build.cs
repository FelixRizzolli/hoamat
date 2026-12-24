using UnrealBuildTool;

public class HoamatEditor : ModuleRules
{
	public HoamatEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UnrealEd", "HoamatWorld", "HoamatCharacter" });
		PrivateDependencyModuleNames.AddRange(new string[] {
			"AssetRegistry", "Json", "MeshDescription", "StaticMeshDescription", "SkeletalMeshDescription", "GeometryCore",
			"MetaHumanCharacter", "MetaHumanCharacterEditor", "ImageCore", "StaticMeshDescription", "MetaHumanCoreTechLib", "RigLogicModule", "HairStrandsCore" });
	}
}
