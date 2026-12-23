using System.IO;
using UnrealBuildTool;

public class AcClientNative : ModuleRules
{
	public AcClientNative(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bWarningsAsErrors = true;
		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new[] { "AcClientCore", "Json", "Sockets" });
		PrivateIncludePathModuleNames.Add("MattekarSettingsBootstrap"); // AcTestScratch.h, header-only
		PrivateIncludePaths.Add(Path.GetFullPath(
			Path.Combine(ModuleDirectory, "..", "..", "..", "..", "..", "shared", "include")));
	}
}
