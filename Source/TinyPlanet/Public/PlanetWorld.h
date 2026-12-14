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
	/** 0 at night .. 1 by day at the player (drives the fake bounce light on leaves and the explorer). */
	float GetDayFactor() const { return DayFactor; }
	float DayFactor = 1.f;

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
	float GetNightAmount() const { return NightAmount; }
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
	/** A spot on the dock next to the boat, and the direction facing the boat. */
	bool GetDockSpot(FVector& OutPos, FVector& OutFacing) const;
	FVector GetHomeRight() const { return HomeR; }

	// ---------- Roads and bridges (see PlanetRoads.cpp) ----------
	/** One road: its centre line, sampled every metre. */
	struct FRoad
	{
		FString From, To;
		TArray<FVector> Dirs;     // unit directions from the planet centre
		TArray<float> Top;        // road surface above sea level (cm)
		TArray<float> Ground;     // lowest ground across the road there (cm)
		TArray<uint8> Deck;       // 1 where the road is carried above the ground (bridge, ramp)
	};
	/** A stretch of road carried above the ground: samples First..Last of a road. */
	struct FBridge { int32 Road = 0, First = 0, Last = 0; float Length = 0.f; bool bOverWater = false; };
	/** A place the roads know about: bConnect lays a road to it (ending in a paved circle), otherwise roads only keep clear of it. */
	struct FRoadStop { FVector Dir; FString Name; bool bConnect = true; };
	/** Lays roads from the villa's driveway to the dock and to every stop, bridging the sea where the land gives out. Play time only. */
	void BuildRoads(const TArray<FRoadStop>& Stops);
	const TArray<FRoad>& GetRoads() const { return Roads; }
	const TArray<FBridge>& GetBridges() const { return Bridges; }
	/** World position on a road's surface at one of its samples, and the direction the road runs there. */
	FVector GetRoadPoint(int32 Road, int32 Sample, FVector* OutForward = nullptr) const;
	/** Is this spot on (or within MarginCm of) the paving? OutTop = the surface above sea level there (cm), bOutDeck = carried above the ground. */
	bool FindRoad(const FVector& WorldPos, float MarginCm, float* OutTop = nullptr, bool* bOutDeck = nullptr) const;

	// ---------- Waterways (see PlanetWaterways.cpp) ----------
	/** A channel dug through the land so every sea and lake joins up: its centre line, every 2 m. */
	struct FWaterway { TArray<FVector> Dirs; float Length = 0.f; };
	const TArray<FWaterway>& GetWaterways() const { return Waterways; }
	/** Distance (cm, along the surface) from this direction to the nearest waterway's centre line; huge when none is near. */
	float WaterwayDistance(const FVector& UnitDir) const;
	/** Half the width of a waterway's navigable bed and of the whole cut, banks included (cm). */
	static constexpr float WaterwayBedHalf = 320.f, WaterwayCutHalf = 900.f;

	FVector GetPlanetCenter() const { return GetActorLocation(); }
	float GetRadius() const { return Radius; }
	float GetTimeOfDay() const { return TimeOfDay; }

	/** Hold to fast-forward the day/night cycle. */
	void SetTimeFastForward(bool bOn) { bFastForward = bOn; }

	// ---------- Villa interaction (see PlanetHomeProps.cpp) ----------
	/** Sky light factor for props at a position: ~0.2 inside the villa, 0.3 in the garage, 1 outside. */
	float GetIndoorSkyOcclusion(const FVector& WorldPos) const;
	/** How far below the sea or pool surface a point is (cm; negative = above the water). */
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
	int32 TreeCount = 950;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 BushCount = 600;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 RockCount = 260;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 OreVeinCount = 10;

	UPROPERTY(EditAnywhere, Category = "Planet|Props")
	int32 CrystalClusterCount = 6;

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
	UPROPERTY(Transient) TArray<TObjectPtr<UInstancedStaticMeshComponent>> RockISMs;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> IronOre;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> CopperOre;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Crystals;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Stars;
	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Grass;
	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> GrassShort;
	UPROPERTY(Transient) TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Flowers;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Pebbles;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> CloudPivot;
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Clouds;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> StarMID;

	// Home (see PlanetHome.cpp)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeMesh;
	/** Hedges, shrubs and garden trees of the villa (bark + leaf cards). */
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGreen;
	/** Leaf-card material with the painted sprig atlas, shared by trees and the villa garden. */
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FoliageMID;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGlass;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeGlow;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HomeWater;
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

	// Roads and bridges (see PlanetRoads.cpp)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> RoadMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> RoadGlow;
	/** What you walk and drive on: the paving, the bridge decks, parapets and piers. */
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> RoadCollision;
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> RoadLights;
	TArray<FRoad> Roads;
	// Waterways (see PlanetWaterways.cpp)
	TArray<FWaterway> Waterways;
	TArray<FVector> WaterSegA, WaterSegB;                  // centre-line segments, on the unit sphere
	TMap<FIntVector, TArray<int32>> WaterCells;           // segments that come near each cell
	/** Digs channels so every body of water deep enough for the boat joins the others. Runs before the terrain is built. */
	void PlanWaterways();
	float RawHeightAt(const FVector& UnitDir) const;      // the terrain before the channels are dug
	TArray<FBridge> Bridges;
	TArray<FVector> RoadPlazas;                           // paved circles around the towers (unit directions)
	TArray<FVector> RoadLamps;                            // lantern positions, relative to the planet centre
	TMap<FIntVector, TArray<FIntPoint>> RoadCells;        // (road, sample) by position, for FindRoad
	TSet<FIntVector> RoadNear;                            // cells with a road in them or next door (quick "no road here")
	bool RoadAtDir(const FVector& UnitDir, float MarginCm, float* OutTop = nullptr, bool* bOutDeck = nullptr) const;
	void AddRoadToCells(int32 Road);
	void BuildRoadMeshes();
	/** Takes away the trees, bushes, rocks and pebbles standing where a road now runs. */
	void ClearRoadside();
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
	float NormH(float H) const { return H / TerrainHeight * 2600.f; } // height in design units (26 m relief)
	float SlopeAt(const FVector& UnitDir) const;
	FLinearColor ColorAt(const FVector& UnitDir, float Height, float Slope) const;
	float GrassDensityAt(const FVector& UnitDir, float Height, float Slope) const;

	void EnsureGeneratedComponents();
	void BuildMeshLibrary();
	void BuildTerrain();
	void BuildOcean();
	void BuildGasGiant();
	void ScatterProps();
	void BuildStars();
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
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> RockMeshes;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> BushMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> OreMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CrystalMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassShortMesh;
	/** The cartoon look's grass: tufts of a few broad, pointed leaves in clean greens (see ApplyStyle). */
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassToonMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> GrassToonShortMesh;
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
	struct FToonGrade { float Saturation = 1.3f, Contrast = 1.0f, Exposure = 0.1f, Occlusion = 0.3f, Bloom = 0.85f, Vignette = 0.12f, Toe = 0.55f, Slope = 0.88f,
		Ambient = 1.2f, Sun = 1.f, NightExposure = -0.8f, NightAmbient = 0.8f; } ToonGrade;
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
public:
	/** World transforms of the villa and garage frames (X = front, Y = right, Z = up). */
	FTransform GetHouseXf() const;
	FTransform GetGarageXf() const;
};
