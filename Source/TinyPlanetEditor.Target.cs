using UnrealBuildTool;

public class TinyPlanetEditorTarget : TargetRules
{
	public TinyPlanetEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		bOverrideBuildEnvironment = true;
		ExtraModuleNames.Add("TinyPlanet");
	}
}
