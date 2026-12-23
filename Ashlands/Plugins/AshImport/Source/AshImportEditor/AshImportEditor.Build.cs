using UnrealBuildTool;

public class AshImportEditor : ModuleRules
{
	public AshImportEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"AssetRegistry",
			"AshRuntime",
			"AssetTools",
			"AnimationCore",
			"SkeletalMeshDescription",
			"SkeletalMeshUtilitiesCommon",
			"MeshDescription",
			"StaticMeshDescription",
			"MaterialEditor",
			"AshFormats",
		});
	}
}
