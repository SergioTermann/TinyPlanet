#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PlanetWorld.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UPostProcessComponent;
class UMaterialParameterCollection;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;
class UPointLightComponent;
class APlanetCar;
class APlanetBoat;
class APlanetPlane;
class APlanetBike;
class APlanetBalloon;
class APlanetSub;
class APlanetVehicle;
class APlanetSkyDeck;
class APlanetRocketStation;
class APlanetRocket;

/**
 * A small procedural planet in the spirit of Dyson Sphere Program:
 * noise terrain with ocean, low-poly trees, bushes, rocks, ore veins and crystals,
 * wind-swept grass around the player, a physically based atmosphere, a rotating sun,
 * a star field and a gas giant in the sky.
 *
 * All generated geometry lives in transient components, so nothing heavy is saved
 * into the map: it is rebuilt when the level loads in the editor and at BeginPlay.
 */
UCLASS()
class TINYPLANET_API APlanetWorld : public AActor
{
	GENERATED_BODY()

public:
	APlanetWorld();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostRegisterAllComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Rebuild terrain, ocean and props. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Planet")
	void Generate();

	/** World-space surface point (terrain, not ocean) along a direction from the planet center. */
	UFUNCTION(BlueprintPure, Category = "Planet")
	FVector GetSurfacePoint(const FVector& Direction) const;
	/** Online visit: the owner changed the planet; load their edits again and show them. */
	void GodReloadLive();
	/** What was said for the newest wish (empty if none). */
	FString GodLastSaid() const;
	/** 0 at night .. 1 by day at the player (drives the fake bounce light on leaves and the explorer). */
	float GetDayFactor() const { return DayFactor; }
	float DayFactor = 1.f;
	/** Phones draw one directional light: the moonlight has it at night, the sun by day (see UpdateMoonLight). */
	bool bMobileFillLight = false;
	/** Night: the moonlight casts (soft) shadows. */
	bool bMoonNight = false;
	void UpdateMoonLight(float Day);
	void UpdateMobileLight(float Day);
	/** Where the moon is, in SunPivot space (roughly opposite the sun: a full moon at night). */
	static FVector MoonDir();

	/** A land position near the north pole, good for spawning the player. */
	UFUNCTION(BlueprintPure, Category = "Planet")
	FVector FindSpawnDirection() const;

	/** World-space spot on the path in front of the house steps, and the house origin. */
	FVector GetHomeDoorstep() const;
	FVector GetHomeLocation() const;
	/** Where the player starts: on the path in front of the villa, with the whole house in view. */
	FVector GetPlayerStart() const;
	/** Point the player looks at on spawn (between the house and the garage). */
	FVector GetHomeViewTarget() const;
	bool HasHome() const { return bHasHome; }
	FVector GetHomeForward() const { return HomeF; }
	/** The drivable car (spawned at play time; null in the editor). */
	APlanetCar* GetCar() const { return Car; }
	/** 0 by day, 1 at night (at the villa). */
	float GetNightAmount() const { return bSatellite ? GetNightAt(GetActorLocation() + FindSpawnDirection() * Radius) : NightAmount; }

	// ---------- Other planets (see PlanetSatellite.cpp) ----------
	/** One of the other planets a few km away, reached by rocket (red desert, ice, mushroom forest, lava). It has
	 *  no sun, sky, clock or look of its own: the home planet's sun lights it and the home planet's atmosphere moves
	 *  over to it while you are there. */
	UPROPERTY(EditAnywhere, Category = "Planet")
	bool bSatellite = false;
	/** Which kind of world a satellite is (index into the theme table in PlanetSatellite.cpp). */
	UPROPERTY(EditAnywhere, Category = "Planet")
	int32 SatKind = 0;
	bool IsSatellite() const { return bSatellite; }
	/** Every planet: the home planet first, then the others in the order they were made. */
	static TArray<APlanetWorld*> AllPlanets(const UObject* Context);
	/** A planet by (part of) its name, 赤砂星 / 冰霜星 …, or by number (1 = home). */
	static APlanetWorld* FindPlanetByName(const UObject* Context, const FString& Name);
	/** One line about what the planet is like (for the rocket's destination list). */
	FString GetPlanetBlurb() const;
	/** The colour of the dust the rocket kicks up here. */
	FLinearColor GetDustColor() const;
	/** Satellite only: the height (cm above its sea level) of its level lava sea / frozen lakes (0 = none). */
	float GetFlatLevel() const;
	/** How hard this planet pulls, home = 1 (银月星 about a third). */
	float GetGravityFactor() const;
	/** The flat sea is shallow water you wade through (珊瑚星's lagoon, 樱花星's ponds, 糖果星's soda), not a crust. */
	bool HasWadingWater() const;
	/** Its survey beacon has been raised (PlanetSatFeatures.cpp). */
	bool bSurveyed = false;
	/** The home planet (the one with the villa, the clock and the look). */
	static APlanetWorld* FindMain(const UObject* Context);
	/** The planet whose ground is nearest to a point: whose gravity applies there. */
	static APlanetWorld* FindNearest(const UObject* Context, const FVector& WorldPos);
	FString GetPlanetName() const;
	/** 0 by day .. 1 at night at any point on either planet (from the home planet's sun). */
	float GetNightAt(const FVector& WorldPos) const;
	const TArray<TObjectPtr<APlanetWorld>>& GetSatellites() const { return Satellites; }
	APlanetRocketStation* GetRocketStation() const { return RocketStation; }
	APlanetRocket* GetRocket() const;
	/** Satellite only: straight up at its rocket station (set by the home planet before it is built). */
	FVector SatSiteDir = FVector::ZeroVector;
	/** 冰霜星 only: the middle of the frozen pond dug out next to the pad (for skating; zero elsewhere). */
	FVector SatPondDir = FVector::ZeroVector;
	/** True where the ground is under the sea. */
	bool IsUnderwater(const FVector& WorldPos) const;

	// ---------- Look ----------
	/** The cartoon look (flat steps of light, ink lines, brighter colour) or the realistic one. Saved. */
	void SetToonStyle(bool bOn, bool bSave = true);
	bool IsToonStyle() const { return bToonStyle; }
	/** Fine-tunes the cartoon pass by parameter name (see M_Toon in setup_project.py). Not saved. */
	bool SetToonParam(FName Name, float Value);
	bool GetToonParam(FName Name, float& OutValue) const;
	/** Terrain height (cm) above sea level under a world position (negative = sea depth). */
	float GetGroundHeight(const FVector& WorldPos) const { return HeightAt((WorldPos - GetActorLocation()).GetSafeNormal()); }
	/** The boat moored at the dock (spawned at play time; null in the editor or if there is no dock). */
	APlanetBoat* GetBoat() const { return Boat; }
	/** The bush plane parked near the villa (spawned at play time; null in the editor). */
	APlanetPlane* GetPlane() const { return Plane; }
	/** The bike by the house, the hot-air balloon on its meadow, the little submarine at the dock (play time only). */
	APlanetBike* GetBike() const { return Bicycle; }
	APlanetBalloon* GetBalloon() const { return HotAirBalloon; }
	APlanetSub* GetSub() const { return Submarine; }
	/** Everything drivable on this planet (the ones that exist). */
	TArray<APlanetVehicle*> GetVehicles() const;
	APlanetSkyDeck* GetSkyDeck() const { return SkyDeck; }
	/** A spot on the dock next to the boat, and the direction facing the boat. */
	bool GetDockSpot(FVector& OutPos, FVector& OutFacing) const;
	FVector GetHomeRight() const { return HomeR; }

	// ---------- Waterways (see PlanetWaterways.cpp) ----------
	/** A channel dug through the land so every sea and lake joins up: its centre line, every 2 m. */
	struct FWaterway { TArray<FVector> Dirs; float Length = 0.f; };
	const TArray<FWaterway>& GetWaterways() const { return Waterways; }
	/** A route through water deep enough for the boat, from one place to another (or, with no ToDir, to the
	 *  farthest water it can reach): unit directions about 6 m apart. False when the start is not in such water. */
	bool FindBoatRoute(const FVector& FromDir, const FVector* ToDir, TArray<FVector>& OutDirs, bool& bOutReached) const;
	/** Bodies of water with room for the boat: every point deep enough within ClearR (cm) all round. Sizes in
	 *  lattice points (~2 m apart), largest first, with a point inside each. For checking the waterways. */
	void BoatWaterBodies(float ClearR, TArray<int32>& OutSizes, TArray<FVector>& OutInside) const;
	/** Distance (cm, along the surface) from this direction to the nearest waterway's centre line; huge when none is near. */
	float WaterwayDistance(const FVector& UnitDir) const;

	// ---------- Talking to the world (PlanetGodWorld.cpp) ----------
	/** One edit, already placed on the planet: place / remove / terrain. Dir = unit direction from the centre. */
	struct FGodEdit
	{
		int32 Batch = 0;
		FString Op, Kind, Color, Said;
		FVector Dir = FVector::UpVector;
		float RadiusCm = 0.f, HeightCm = 0.f, Size = 1.f;
		int32 Count = 1, Seed = 0;
	};
	/** Carries out an edit and keeps it (saved by GodSave). OutDone = what happened, in a few words. */
	bool GodApply(const FGodEdit& E, FString& OutDone);
	/** What is within RadiusCm of a spot (Dir from the centre), for the wish agent's look. */
	struct FGodCount { int32 Trees = 0, Bushes = 0, Rocks = 0, Flowers = 0, Made = 0, Lamps = 0; float Slope = 0.f; bool bNearHome = false, bNearDock = false; };
	FGodCount GodCount(const FVector& Dir, float RadiusCm) const;
	/** The number for the next batch (all the edits of one thing you said). */
	int32 GodNewBatch() const;
	/** Takes back the newest batch; returns how many edits went (0 = nothing to undo). */
	int32 GodUndo();
	void GodSave() const;
	const TArray<FGodEdit>& GetGodEdits() const { return GodEdits; }
	int32 GetGodLampCount() const { return GodLights.Num(); }
	/** The planet this run built (whoever logged in picks it: PlanetUser). */
	int32 GetSeed() const { return Seed; }
	/** How the last build came out (for picking the seeds names map to: PlanetUser.cpp). */
	struct FSeedStats
	{
		int32 Seed = 0;
		bool bHome = false, bDockPlanned = false, bDock = false;
		int32 WaterBits = 0;   // separate bits of water besides the sea (the boat can't reach them)
		float Land = 0.f, Steep20 = 0.f, Steep35 = 0.f;
	};
	const FSeedStats& GetSeedStats() const { return SeedStats; }
	/** Dev: builds the planet again for another seed (the rest of the level stays as it was) and reports. */
	FSeedStats SurveySeed(int32 InSeed);
	/** Waits for anything reading the ground on another thread (the minimap painter) before it changes. */
	void WaitForGroundReaders() const;
	/** Half the width of a waterway's navigable bed and of the whole cut, banks included (cm). */
	static constexpr float WaterwayBedHalf = 320.f;
	static constexpr float WaterwayCutHalf = 1400.f;   // wide, gentle banks (you can walk out of the water anywhere)
	static constexpr float WaterwayHillReach = 2600.f;  // where a channel cuts through a hill, the bank keeps rising this far out (a slope of 0.4)
	static constexpr float HillFrac = 0.42f;           // the rolling hills inland rise this share of TerrainHeight above the plain

	FVector GetPlanetCenter() const { return GetActorLocation(); }
	float GetRadius() const { return Radius; }
	float GetTimeOfDay() const { return TimeOfDay; }

	/** Hold to fast-forward the day/night cycle. */
	void SetTimeFastForward(bool bOn) { bFastForward = bOn; }

	// ---------- Villa interaction (see PlanetHomeProps.cpp) ----------
	/** Sky light factor for props at a position: ~0.2 inside the villa, 0.3 in the garage, 1 outside. */
	float GetIndoorSkyOcclusion(const FVector& WorldPos) const;
	/** How far below the sea surface a point is (cm; negative = above the water). */
	float GetWaterDepthAt(const FVector& WorldPos) const;

	/** "Down" for loose props: the villa / garage floors are flat planes, so inside them gravity follows the building's up axis, elsewhere it is radial. */
	FVector GetPropUp(const FVector& WorldPos) const;
	/** Light zones: 0 kitchen & hall, 1 living & dining, 2 upstairs, 3 garage. */
	void SetHomeLight(int32 Zone, bool bOn) { if (HomeLightOn.IsValidIndex(Zone)) HomeLightOn[Zone] = bOn; }
	bool IsHomeLightOn(int32 Zone) const { return HomeLightOn.IsValidIndex(Zone) && HomeLightOn[Zone]; }

	// ---------- World clock (see PlanetClock.h) ----------
	/** Follow a real city's clock and sun (INDEX_NONE = this computer's own clock). Saved between sessions. */
	void SetClockCity(int32 CityIndex);
	int32 GetClockCity() const { return ClockCity; }
	/** Name of the place the sky follows, e.g. "北京" or "本机时间 (≈纽约)". */
	FString GetClockPlaceName() const;
	/** Local date/time at that place (including a held time preview). */
	FDateTime GetClockLocalTime() const;
	float GetClockUtcOffset() const;
	/** Real sun elevation (degrees) at that place right now. */
	float GetClockSunElevation() const { return ClockSunElevation; }
	bool IsTimePreviewing() const { return FMath::Abs(PreviewOffsetSec) > 60.0; }

	// ---------- Parameters ----------
	/** Sea-level radius in cm (default 150 m). */
	UPROPERTY(EditAnywhere, Category = "Planet", meta = (ClampMin = "5000"))
	float Radius = 15000.f;

	/** Grid resolution per cube face. */
	UPROPERTY(EditAnywhere, Category = "Planet", meta = (ClampMin = "16", ClampMax = "256"))
	int32 Resolution = 224;

	/** Terrain amplitude in cm. */
	UPROPERTY(EditAnywhere, Category = "Planet")
	float TerrainHeight = 1000.f;

	UPROPERTY(EditAnywhere, Category = "Planet")
	int32 Seed = 1337;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 TreeCount = 760;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 BushCount = 600;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 PebbleCount = 3500;

	UPROPERTY(EditAnywhere, Category = "Planet|Sky")
	int32 CloudCount = 28;

	/** Degrees per second the cloud layer drifts around the planet. */
	UPROPERTY(EditAnywhere, Category = "Planet|Sky")
	float CloudDriftSpeed = 0.6f;

	/** Radius (cm) around the player that gets grass tufts. */
	UPROPERTY(EditAnywhere, Category = "Planet|Grass")
	float GrassRadius = 2600.f;

	/** Average distance between grass tufts (cm). */
	UPROPERTY(EditAnywhere, Category = "Planet|Grass")
	float GrassSpacing = 42.f;

	/** Follow the computer's local clock (noon = sun overhead at home). Holding T previews the day; on release it returns to real time. */
	UPROPERTY(EditAnywhere, Category = "Planet|Sky")
	bool bSyncRealTime = true;

	/** Seconds for one full day/night cycle when not synced to real time. 0 = sun is frozen. */
	UPROPERTY(EditAnywhere, Category = "Planet|Sky")
	float DayLengthSeconds = 1200.f;

	/** Time of day 0..1 (0.5 = noon at the spawn point). */
	UPROPERTY(EditAnywhere, Category = "Planet|Sky", meta = (ClampMin = "0", ClampMax = "1"))
	float TimeOfDay = 0.45f;

	// ---------- Persistent components (lights, sky) ----------
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<USceneComponent> SunPivot;
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<UDirectionalLightComponent> FillLight;
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<USkyAtmosphereComponent> Atmosphere;
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<USkyLightComponent> SkyLight;
	UPROPERTY(VisibleAnywhere, Category = "Components") TObjectPtr<UPostProcessComponent> PostProcess;

private:
	// ---------- Generated (transient) components ----------
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> TerrainMesh;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> OceanMesh;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> GasGiantMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> TreeISMs;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> TreeCollision;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Bushes;
	/** Night / space sky: section 0 = nebulae and the galactic band on a far shell, section 1 = star sprites (PlanetSpaceSky.cpp). */
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Stars;
	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Grass;
	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> GrassShort;
	/** Golden summer-dry grass (most of the open land); Grass / GrassShort are the green kind. */
	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> GrassDry;
	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> GrassDryShort;
	UPROPERTY(Transient) TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Flowers;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Pebbles;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> CloudPivot;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Clouds;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> StarMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> NebulaMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> MoonMID;
	/** Phones only: the dome the sky is painted on (the mobile renderer draws the SkyAtmosphere only on an IsSky material). */
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> SkyDome;

	// Home (see PlanetHome.cpp)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeMesh;
	/** Hedges, shrubs and garden trees of the villa (bark + leaf cards). */
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGreen;
	/** Leaf-card material with the painted sprig atlas, shared by trees and the villa garden. */
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FoliageMID;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGlass;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGlow;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GarageMesh;      // garage, driveway and car
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GarageGlass;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GarageGlow;
	/** Indoor surfaces: sky light damped (no GI) and lit by the fill lights on lighting channel 1. */
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeInterior;
	/** Static copy of the car shown in the editor; hidden once the drivable car spawns at play. */
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> ParkedCar;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> ParkedWheels;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CarBodyMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CarWheelMesh;
	UPROPERTY(Transient) TObjectPtr<APlanetCar> Car;
	void SpawnCar();

	// Dock and boat (see PlanetDock.cpp). The dock runs from the shore out to sea along the
	// great circle from the house in direction DockT; S = distance along it, L = sideways offset (cm).
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> DockMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> DockGlow;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> DockCollision;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> DockLight;
	UPROPERTY(Transient) TObjectPtr<APlanetBoat> Boat;
	UPROPERTY(Transient) TObjectPtr<APlanetPlane> Plane;
	void SpawnPlane();   // PlanetPlane.cpp
	UPROPERTY(Transient) TObjectPtr<APlanetBike> Bicycle;
	UPROPERTY(Transient) TObjectPtr<APlanetBalloon> HotAirBalloon;
	UPROPERTY(Transient) TObjectPtr<APlanetSub> Submarine;
	void SpawnBike();      // PlanetBike.cpp
	void SpawnBalloon();   // PlanetBalloon.cpp
	void SpawnSub();       // PlanetSub.cpp
	UPROPERTY(Transient) TObjectPtr<APlanetSkyDeck> SkyDeck;
	void SpawnSkyDeck();   // PlanetSkyDeck.cpp
	void SpawnInfoScreen();   // PlanetInfoScreen.cpp: Beijing time and weather by the front door

	// Other planets (PlanetSatellite.cpp)
	UPROPERTY(Transient) TArray<TObjectPtr<APlanetWorld>> Satellites;
	UPROPERTY(Transient) TObjectPtr<APlanetRocketStation> RocketStation;
	UPROPERTY(Transient) TObjectPtr<APlanetRocket> Rocket;
	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> SatRocks;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SatDecor;     // crystals and arches (looks; collision on the solid parts)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SatGlow;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> SatShell;   // a lava sea / frozen lakes filling the low ground
	TWeakObjectPtr<APlanetWorld> SkyOn;      // which planet the atmosphere is wrapped round now
	void SpawnSatellite();
	void SpawnRocketStations();
	void SpawnSatelliteFeatures();     // PlanetSatFeatures.cpp: beacons, samples, dust devils, ice, bouncy mushrooms, vents
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> SatFeatures;
	void GenerateSatellite();
	void ScatterSatellite();
	void UpdateSkyForViewer();
	float SatHeightAt(const FVector& UnitDir) const;
	FLinearColor SatColorAt(const FVector& UnitDir, float H, float Slope) const;
	void TuneAtmosphere(const APlanetWorld* For);
	/** The planet the viewer (camera) is nearest to: this one or one of the others. */
	const APlanetWorld* ViewerPlanet() const;
	float SatSiteH = 0.f;
	TArray<FVector4> SatCraters;   // direction (xyz) and radius in cm (w); depth is a fifth of the radius
	bool bHasDock = false;
	FVector DockT = FVector::ZeroVector;
	float DockS0 = 0.f, DockS1 = 0.f, BoatS = 0.f, BoatLat = 0.f;
	void CreateDockComponents();
	void FindDockSite();
	void BuildDock();
	void SpawnBoat();
	FVector DockDir(float S, float L) const;
	void DockCoords(const FVector& UnitDir, float& S, float& L) const;
	/** On (or within MeterMargin of) the dock or the boat's mooring. */
	bool IsNearDock(const FVector& UnitDir, float MeterMargin) const;
	float DockDeckTop(float S) const;

	// Waterways (see PlanetWaterways.cpp)
	TArray<FWaterway> Waterways;
	TArray<FVector> WaterSegA, WaterSegB;                  // centre-line segments, on the unit sphere
	TMap<FIntVector, TArray<int32>> WaterCells;           // segments that come near each cell
	/** Digs channels so every body of water deep enough for the boat joins the others. Runs before the terrain is built. */
	void PlanWaterways();
	/** Fills every bit of water too small for the lattice PlanWaterways works on (puddles in little dips), up to the ground around it. */
	void FillPuddles();
	/** Water on a latitude/longitude grid (NX by NY cells): each wet cell's piece of water (or INDEX_NONE), and each piece's size in cells. */
	void ScanWater(int32 NX, int32 NY, TArray<int32>& OutPiece, TArray<int32>& OutSize) const;
	static FVector LatLonCellDir(int32 X, int32 Y, int32 NX, int32 NY);
	float RawHeightAt(const FVector& UnitDir) const;      // the terrain before the channels are dug (pits already filled)
	float NoiseHeightAt(const FVector& UnitDir, float PlateauFrac = -1.f) const;    // the bare noise terrain, pits and all (PlateauFrac: land level as a share of TerrainHeight)
	static constexpr float SitePlateauFrac = 0.45f;   // the land level the villa's site was chosen on; the search keeps using it, so lowering the land doesn't move the house
	// Small hollows that dipped under the sea (ponds and puddles away from the villa) are filled up to the
	// land around them: lattice points inside them, the height each is raised to, and a grid to find them.
	TArray<FVector> PitDirs;
	TArray<float> PitTarget;
	TMap<FIntVector, TArray<int32>> PitCells;
	float PitSpacing = 0.f;
	int32 NumPitsFilled = 0;
	float FillPit(const FVector& UnitDir, float H) const;
	/** FindSpawnDirection, fixed before the pits are filled so filling cannot move the start (and the villa). */
	bool bSpawnCached = false;
	FVector SpawnCache = FVector::UpVector;
	float NightAmount = 0.f;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GarageInterior;
	/** Inward-facing window glass (does not glow at night, unlike the outside faces). */
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGlassIn;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GarageGlassIn;
	/** Soft unshadowed lights that only affect the interior meshes (lighting channel 1). */
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> FillLights;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> HomeCollision;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> HomePath;
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> HomeLights;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> PorchLight;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HomeGlassMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HomeGlowMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HomeGlassInMID;

	float HeightAt(const FVector& UnitDir) const;           // cm above sea level
	/** The sea floor is drawn this many times deeper than the terrain noise makes it (the coastline stays put).
	 *  Off while the villa, the dock and the waterways are planned, so those stay where they always were. */
	static constexpr float SeaDeepen = 2.5f;
	bool bDeepSea = false;

	// Talking to the world (PlanetGodWorld.cpp): ground bumps on top of HeightAt, and what was placed
	struct FGodBump { FVector Dir = FVector::UpVector; float RadiusCm = 0.f, HeightCm = 0.f, CosReach = 1.f; };
	TArray<FGodBump> GodBumps;
	TArray<FGodEdit> GodEdits;
	TArray<FVector4> GodProtected;   // xyz = direction, w = radius (cm): buildings the ground must not move under
	bool bGodDefer = false;          // replaying: rebuild the ground once at the end
	bool bGodReplaying = false;      // replaying: don't record the edits again
	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> GodISMs;
	TMap<FString, int32> GodISMIndex;                                      // key -> GodISMs
	TMap<UInstancedStaticMeshComponent*, FString> GodISMKinds;  // and back
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> GodLights;
	float GodBumpAt(const FVector& UnitDir) const;
	float GodMask(const FVector& UnitDir) const;
	void GodCollectProtected();
	TArray<UInstancedStaticMeshComponent*> GodGroundISMs() const;
	UInstancedStaticMeshComponent* GodISM(const FString& Key, UStaticMesh* Mesh, UMaterialInterface* Mat, bool bCollide);
	bool GodPlace(const FGodEdit& E, FString& OutDone);
	bool GodRemove(const FGodEdit& E, FString& OutDone);
	bool GodTerrain(const FGodEdit& E, FString& OutDone);
	void GodRebuildGround();
	void GodClearMade();
	void GodReplay(bool bRescatter);
	void GodLoadAndReplay();
	float NormH(float H) const { return H / TerrainHeight * 2600.f; } // height in design units (26 m relief)
	/** Height of the open land above sea level (cm): low, so the coasts and banks stay gentle. */
	float LandPlateau() const { return 0.25f * TerrainHeight; }
	/** Inland rolling hills (0..1): low, round, golden ones like California's coast ranges. */
	float HillAt(const FVector& UnitDir, float Continent) const;
	float SlopeAt(const FVector& UnitDir) const;
	FLinearColor ColorAt(const FVector& UnitDir, float Height, float Slope) const;
	float GrassDensityAt(const FVector& UnitDir, float Height, float Slope) const;
	/** 0 = green (lawn, creek side, damp low ground) to 1 = golden summer-dry grass. */
	float DrynessAt(const FVector& UnitDir, float Height) const;

	void EnsureGeneratedComponents();
	void BuildMeshLibrary();
	void BuildTerrain();
	void BuildOcean();
	void BuildGasGiant();
	void ScatterProps();
	void BuildStars();
	void BuildSkyDome();
#if !UE_BUILD_SHIPPING
	void TickAutoShot();
#endif
	/** 0 = day sky (hidden) … 1 = full night / deep space. */
	void SetSkyGlow(float Glow);
	void UpdateSun();
	void UpdateGrass(bool bForce);
	void BuildClouds();
	void UpdateStarBrightness();
	void UpdateExposure();

	void CreateHomeComponents();
	void FindHomeSite(const FVector& SpawnDir);
	void BuildHome();
	void UpdateHomeLights();
	/** Local house-frame coordinates (cm) of a surface direction; false if far from the house. */
	bool HomeLocal(const FVector& UnitDir, float& X, float& Y) const;
	/** Footprint of house, porch, garden and path (no grass there). */
	bool IsHomeGround(const FVector& UnitDir) const;
	/** Within MeterRadius of the house (no trees, rocks, pebbles). */
	bool IsNearHome(const FVector& UnitDir, float MeterRadius) const;
	/** Within HalfWidthM of the stepping-stone path. */
	bool IsOnHomePath(const FVector& UnitDir, float HalfWidthM) const;

	static void BuildCubeSphere(int32 N, TFunctionRef<FVector(const FVector&)> PositionFn,
		TArray<FVector>& OutVerts, TArray<int32>& OutTris, TArray<FVector>& OutDirs);

	UMaterialInterface* LoadMat(const TCHAR* Path, const TCHAR* Fallback) const;
	UMaterialInstanceDynamic* MakeLitMID(UMaterialInterface* Base, const FLinearColor& Color, float Roughness, float Metallic, const FLinearColor& Emissive);

	/** Places an instance whose mesh origin is at its base (Z up). */
	void PlaceOnSurface(UInstancedStaticMeshComponent* ISM, const FVector& Dir, float Yaw, const FVector& Scale, float Sink, const FVector& Tilt = FVector::ZeroVector);

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> TreeMeshes;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> BushMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassShortMesh;
	/** The cartoon look's grass: tufts of a few broad, pointed leaves in clean greens (see ApplyStyle). */
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassToonMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassToonShortMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassDryMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassDryShortMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassToonDryMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassToonDryShortMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> FlowerMeshes;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> PebbleMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CloudMesh;

	FVector HomeDir = FVector::UpVector;
	FVector HomeF = FVector::ForwardVector;
	FVector HomeR = FVector::RightVector;
	FVector HomeOrigin = FVector::ZeroVector;  // relative to the planet center
	FVector2D HomePathA = FVector2D::ZeroVector;   // stepping-stone path, house-local cm
	FVector2D HomePathB = FVector2D::ZeroVector;
	bool bHasHome = false;

	FVector LastGrassCenter = FVector(BIG_NUMBER);
	bool bGeneratedThisSession = false;
	FSeedStats SeedStats;
	bool bSurveying = false;
	bool bHasGenerated = false;
	bool bFastForward = false;
	/** Sun-orbit angle that puts the sun straight over the home at noon (when not following a real clock). */
	float SunPhase = 0.f;
	int32 ClockCity = INDEX_NONE;
	double PreviewOffsetSec = 0.0;
	FDateTime ClockUtc;
	float ClockSunElevation = 0.f;
	bool bClockLoaded = false;
	void LoadClockCity();

	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ToonMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialParameterCollection> StyleParams;
	bool bToonStyle = true;
	bool bStyleLoaded = false;
	/** Grading of the cartoon look (the realistic one has its own fixed values). */
	struct FToonGrade { float Saturation = 1.3f, Contrast = 1.0f, Exposure = 0.1f, Occlusion = 0.22f, Bloom = 0.85f, Vignette = 0.08f, Toe = 0.55f, Slope = 0.88f,
		Ambient = 0.55f, Sun = 3.5f, NightExposure = -0.65f, NightAmbient = 0.22f; } ToonGrade;
	float* FindToonGrade(FName Name);
	/** Loads the saved look and the cartoon pass, then applies it. */
	void SetupStyle();
	void ApplyStyle();
	/** The part of the look that follows the time of day (Day: 0 night .. 1 day). */
	void ApplyStyleLight(float Day);
	void GetClockLatLon(float& OutLat, float& OutLon) const;
	/** Advances the real-time clock (and any preview) and puts the sun where it really is at that place. */
	void UpdateClock(float DeltaSeconds);
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CloudMID;

	// Villa interaction
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> ZoneGlow;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> ZoneGlowMID;
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> HomeInteractables;
	TArray<bool> HomeLightOn = { true, true, true, true };
	TArray<float> HomeLightLevel = { 1.f, 1.f, 1.f, 1.f };
	/** Spawns the doors, switches, appliances, seats, boards and loose props of the villa (play only). */
	void SpawnHomeInteractables();
	/** The everyday things around the villa (PlanetHomeItems.cpp), spawned at the end of SpawnHomeInteractables. */
	void SpawnEverydayItems(UMaterialInterface* VertexMat);
public:
	// ---------- Rooms (PlanetHomeItems.cpp) ----------
	/** Which room a point is in: an index into the room table (kitchen, hall, ... garage, beach, yard, outdoors). */
	int32 RoomAt(const FVector& WorldPos) const;
	static int32 NumRooms();
	static FString RoomKey(int32 Index);
	static FString RoomName(int32 Index);
	/** The villa light zone that lights the room (0 kitchen & hall, 1 living & dining, 2 upstairs, 3 garage; -1 none). */
	static int32 RoomLightZone(int32 Index);
	/** A room by its key ("kitchen") or Chinese name ("厨房"); INDEX_NONE if unknown. */
	static int32 FindRoom(const FString& KeyOrName);
	/** World transforms of the villa and garage frames (X = front, Y = right, Z = up). */
	FTransform GetHouseXf() const;
	FTransform GetGarageXf() const;

	// ---------- For the minimap (safe to call from a worker thread once the world is built) ----------
	float MapHeightAt(const FVector& UnitDir) const { return HeightAt(UnitDir); }
	FLinearColor MapGroundColor(const FVector& UnitDir, float Height, float Slope) const { return ColorAt(UnitDir, Height, Slope); }
	/** Every tree standing: XYZ = world position of its base, W = canopy radius (cm). Game thread. */
	void GetTreeSpots(TArray<FVector4>& Out) const;
	/** Is this the ground itself (the terrain mesh), not a building, rock or tree on it? */
	bool IsTerrain(const UPrimitiveComponent* Comp) const;
	/** The gravel path across the yard, in the house frame (cm). */
	void GetHomePath(FVector2D& OutA, FVector2D& OutB) const { OutA = HomePathA; OutB = HomePathB; }
	/** The dock's deck: unit directions of its two ends and its half width (cm). False when there is no dock. */
	bool GetDockDeck(FVector& OutDir0, FVector& OutDir1, float& OutHalfWidth) const;
};
