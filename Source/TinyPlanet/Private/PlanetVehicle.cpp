#include "PlanetVehicle.h"
#include "PlanetAudio.h"
#include "LowPolyMeshBuilder.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

void APlanetVehicle::TickEngineSound(float DeltaSeconds, const TCHAR* Name, float TopSpeed, float Volume)
{
	if (!EngineLoop && Driver) EngineLoop = PlanetAudio::MakeLoop(GetRootComponent(), Name, 4500.f);
	if (!EngineLoop) return;
	// idle when someone is in it; louder and higher with speed and when the pedal is down
	const float Rev = FMath::Clamp(FMath::Abs(Speed) / FMath::Max(TopSpeed, 1.f), 0.f, 1.3f);
	const float Pedal = FMath::Abs(Throttle);
	const float V = Driver ? Volume * (0.45f + 0.35f * Rev + 0.2f * Pedal) : 0.f;
	const float Pitch = 0.75f + 0.9f * Rev + 0.12f * Pedal + (bBoost ? 0.08f : 0.f);
	PlanetAudio::DriveLoop(EngineLoop, V, Pitch, DeltaSeconds, Driver ? 2.5f : 0.8f);
}

FString APlanetVehicle::GetStatusLine(bool bSprinting) const
{
	return FString::Printf(TEXT("%s%s · 速度 %.0f km/h"), GetEnterVerb(), bSprinting ? TEXT(" +加速") : TEXT(""), GetSpeedKmh());
}

const TCHAR* APlanetVehicle::GetHelpLine(bool bTouch) const
{
	return bTouch ? TEXT("摇杆 油门·刹车 / 倒车、左右转向 · 加速 · 手刹")
	              : TEXT("W/S 油门·刹车 / 倒车 · A/D 转向 · Shift 加速 · 空格 手刹 · E 下车");
}

UMaterialInstanceDynamic* APlanetVehicle::MakeMat(const FLinearColor& Color, float Roughness, float Metallic, const FLinearColor& Emissive, float Opacity)
{
	auto Load = [](const TCHAR* Path) { return LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet); };
	static const TCHAR* LitPath = TEXT("/Game/Materials/M_Lit.M_Lit");
	UMaterialInterface* Base = Opacity < 1.f ? Load(TEXT("/Game/Materials/M_Glass.M_Glass")) : nullptr;
	if (!Base) Base = Load(LitPath);
	if (!Base) Base = Load(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Base, this);
	D->SetVectorParameterValue(TEXT("Color"), Color);
	D->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	D->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	D->SetVectorParameterValue(TEXT("Emissive"), Emissive);
	if (Opacity < 1.f) D->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	return D;
}

void APlanetVehicle::AddMeshParts(const TArray<FLowPolyMeshBuilder>& Builders, const TArray<UMaterialInterface*>& Mats, USceneComponent* Parent, uint32 NoShadow)
{
	for (int32 m = 0; m < Builders.Num(); ++m)
	{
		if (Builders[m].Tris.Num() == 0) continue;
		UStaticMesh* Mesh = Builders[m].Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), *FString::Printf(TEXT("%sMesh"), GetNoun())), nullptr, false);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		if (Mats.IsValidIndex(m)) C->SetMaterial(0, Mats[m]);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow((NoShadow & (1u << m)) == 0);
		C->SetupAttachment(Parent);
		C->RegisterComponent();
		MeshParts.Add(C);
	}
}

bool APlanetVehicle::TraceDown(const FVector& Pos, const FVector& Up, float Above, float Below, FHitResult& Hit) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetVehicleGround), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	return GetWorld()->LineTraceSingleByChannel(Hit, Pos + Up * Above, Pos - Up * Below, ECC_Visibility, Params);
}

// ------------------------------------------------------------------------------------------

#include "PlanetWorld.h"
#include "PlanetCar.h"
#include "PlanetBoat.h"
#include "PlanetPlane.h"
#include "PlanetBike.h"
#include "PlanetBalloon.h"
#include "PlanetSub.h"

TArray<APlanetVehicle*> APlanetWorld::GetVehicles() const
{
	TArray<APlanetVehicle*> Out;
	for (APlanetVehicle* V : { static_cast<APlanetVehicle*>(Car.Get()), static_cast<APlanetVehicle*>(Boat.Get()), static_cast<APlanetVehicle*>(Plane.Get()),
		static_cast<APlanetVehicle*>(Bicycle.Get()), static_cast<APlanetVehicle*>(HotAirBalloon.Get()), static_cast<APlanetVehicle*>(Submarine.Get()) })
	{
		if (V && !V->ActorHasTag(TEXT("LiveTaken"))) Out.Add(V);   // someone online is using it right now
	}
	return Out;
}
