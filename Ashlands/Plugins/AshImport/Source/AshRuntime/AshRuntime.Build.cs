// Runtime classes used by imported levels (actor behaviour). See docs/importer.md "Walking".
using UnrealBuildTool;

public class AshRuntime : ModuleRules
{
	public AshRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "AshFormats", "MoviePlayer", "MeshDescription", "StaticMeshDescription", "RenderCore", "RHI", "PhysicsCore", "Chaos" });
		PrivateDependencyModuleNames.AddRange(new string[] { "HTTPServer", "Json", "NNE" });  // the live link for tests (AshLink.cpp)
		PrivateDependencyModuleNames.Add("ImageCore");  // our own pictures, from files (AshPick.cpp)
		PrivateDependencyModuleNames.Add("AudioExtensions");  // USoundWave's interfaces
		PrivateDependencyModuleNames.Add("VorbisAudioDecoder");  // music in .ogg
		if (Target.Platform == UnrealTargetPlatform.Win64)  // pictures made larger beside the drawing of the game (AshEnhanceCard.cpp)
		{
			PrivateDependencyModuleNames.Add("Projects");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "DirectML", "DX12");
			PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Plugins/NNE/NNERuntimeORT/Source/ThirdParty/Onnxruntime/Internal"));
		}
		AddEngineThirdPartyPrivateStaticDependencies(Target, "dr_libs");  // MP3 voices (public domain decoder)
	}
}
