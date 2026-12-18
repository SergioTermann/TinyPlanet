using UnrealBuildTool;

public class TinyPlanet : ModuleRules
{
	public TinyPlanet(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "ProceduralMeshComponent", "MeshDescription", "StaticMeshDescription", "SlateCore", "Slate", "PhysicsCore", "Json", "HTTP", "HTTPServer", "ApplicationCore", "RenderCore", "MoviePlayer"
		});
	}
}
