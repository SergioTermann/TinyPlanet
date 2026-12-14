using UnrealBuildTool;

public class TinyPlanetTarget : TargetRules
{
	public TinyPlanetTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("TinyPlanet");
	}
}
