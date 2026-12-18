#include "Modules/ModuleManager.h"
#include "PlanetLoading.h"

// The game module: on start it sets the loading screen up for the first level load
class FTinyPlanetModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		PlanetLoading::ShowForNextLoad();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FTinyPlanetModule, TinyPlanet, "TinyPlanet");
