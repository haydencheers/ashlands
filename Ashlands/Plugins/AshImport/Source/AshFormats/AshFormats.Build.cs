// Compiles the engine-independent AshFormats library (repository Source/AshFormats) as an Unreal
// module. The real sources stay in one place; the wrappers in Private/ #include them, so the CMake
// build, its tests, and Unreal all use the same code.
using System.IO;
using UnrealBuildTool;

public class AshFormats : ModuleRules
{
	public AshFormats(ReadOnlyTargetRules Target) : base(Target)
	{
		string LibRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", "..", "..", "Source", "AshFormats"));
		PublicIncludePaths.Add(Path.Combine(LibRoot, "include"));
		PrivateIncludePaths.Add(Path.Combine(LibRoot, "src"));

		PublicDependencyModuleNames.Add("Core");
		// The library is plain C++20 with no Unreal headers: no PCH, no unity (each source has its own
		// anonymous-namespace helpers).
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		CppStandard = CppStandardVersion.Cpp20;
		PublicDefinitions.Add("ASH_FORMATS_IN_UNREAL=1");
		PrivateDefinitions.Add("_CRT_SECURE_NO_WARNINGS");  // the library uses fopen portably

		// Mods in Lua, where LuaJIT has been fetched (tools/build-luajit.sh); without it the game is the same but runs none.
		string Lua = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "ThirdParty", "LuaJIT"));
		string LuaLib = Target.Platform == UnrealTargetPlatform.Win64 ? Path.Combine(Lua, "Win64", "lua51.lib")
			: Path.Combine(Lua, Target.Platform == UnrealTargetPlatform.Mac ? "Mac" : "Linux", "libluajit.a");
		bool bLua = File.Exists(LuaLib);
		PrivateDefinitions.Add("ASH_WITH_LUA=" + (bLua ? "1" : "0"));
		ExternalDependencies.Add(LuaLib);  // looked for anew when it comes or goes
		if (bLua)
		{
			PrivateIncludePaths.Add(Path.Combine(Lua, "include"));
			PublicAdditionalLibraries.Add(LuaLib);
		}
	}
}
