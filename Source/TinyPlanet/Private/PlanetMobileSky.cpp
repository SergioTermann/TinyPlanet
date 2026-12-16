#include "PlanetMobileSky.h"

#include "Components/SkyLightComponent.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	TAutoConsoleVariable<int32> CVarMobileSky(TEXT("tp.MobileSky"), -1,
		TEXT("Painted sky for the sky light: -1 = on phones only (default), 0 = never, 1 = always (to compare on a desktop)."));
	TAutoConsoleVariable<float> CVarMobileSkyScale(TEXT("tp.MobileSkyScale"), 1.f,
		TEXT("Brightness of the painted sky."));
	TAutoConsoleVariable<float> CVarMobileSkyNight(TEXT("tp.MobileSkyNight"), 0.3f,
		TEXT("The painted sky's brightness at night, as a fraction of the day's."));

	constexpr int32 CubeSize = 16;   // the sky light only keeps its low-frequency part anyway
	TStrongObjectPtr<UTextureCube> GCube;
	FVector GUp = FVector::ZeroVector;
	bool GActive = false;

	// Radiance of the painted sky for a sun of 10 lux, by the cosine of the angle above the horizon
	FLinearColor SkyColor(float H)
	{
		const FLinearColor Zenith(0.30f, 0.45f, 0.78f), Horizon(0.72f, 0.77f, 0.86f), Ground(0.20f, 0.24f, 0.16f);
		if (H >= 0.f) return FMath::Lerp(Horizon, Zenith, FMath::Sqrt(H));
		return FMath::Lerp(Horizon, Ground, FMath::SmoothStep(0.f, 0.2f, -H));
	}

	void Paint(UTextureCube* Cube, const FVector& Up)
	{
		FTexture2DMipMap& Mip = Cube->GetPlatformData()->Mips[0];
		FFloat16Color* Out = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (int32 Face = 0; Face < 6; ++Face)
		{
			for (int32 Y = 0; Y < CubeSize; ++Y)
			{
				for (int32 X = 0; X < CubeSize; ++X)
				{
					const float U = (X + 0.5f) / CubeSize * 2.f - 1.f, V = (Y + 0.5f) / CubeSize * 2.f - 1.f;
					// the faces' directions as the engine's shaders read them (GetCubemapVector)
					const FVector D = Face == 0 ? FVector(1, -V, -U) : Face == 1 ? FVector(-1, -V, U)
						: Face == 2 ? FVector(U, 1, V) : Face == 3 ? FVector(U, -1, -V)
						: Face == 4 ? FVector(U, -V, 1) : FVector(-U, -V, -1);
					*Out++ = FFloat16Color(SkyColor((float)FVector::DotProduct(D.GetSafeNormal(), Up)));
				}
			}
		}
		Mip.BulkData.Unlock();
		Cube->UpdateResource();
	}
}

void PlanetMobileSky::Update(USkyLightComponent* SkyLight, const FVector& Up)
{
	const UWorld* World = SkyLight ? SkyLight->GetWorld() : nullptr;
	if (!World) return;
	const int32 Mode = CVarMobileSky.GetValueOnGameThread();
	const bool bWanted = Mode > 0 || (Mode < 0 && World->GetFeatureLevel() < ERHIFeatureLevel::SM5);
	if (!bWanted)
	{
		if (GActive)
		{
			GActive = false;
			SkyLight->SourceType = ESkyLightSourceType::SLS_CapturedScene;
			SkyLight->SetRealTimeCapture(true);
			SkyLight->RecaptureSky();
		}
		return;
	}
	if (!GCube)
	{
		GCube.Reset(UTextureCube::CreateTransient(CubeSize, CubeSize, PF_FloatRGBA, TEXT("PaintedSky")));
		GUp = FVector::ZeroVector;
	}
	if (!GActive)
	{
		GActive = true;
		GUp = FVector::ZeroVector;
		SkyLight->SetRealTimeCapture(false);
		SkyLight->SourceType = ESkyLightSourceType::SLS_SpecifiedCubemap;
		SkyLight->SetCubemap(GCube.Get());
	}
	// redraw once "up" has turned by a few degrees (walking round the small planet turns it quickly)
	if (FVector::DotProduct(GUp, Up) < 0.996f)
	{
		GUp = Up;
		Paint(GCube.Get(), Up);
		SkyLight->RecaptureSky();
	}
}

float PlanetMobileSky::IntensityScale(float SunLux, float Day)
{
	if (!GActive) return 1.f;
	return CVarMobileSkyScale.GetValueOnGameThread() * SunLux / 10.f * FMath::Lerp(CVarMobileSkyNight.GetValueOnGameThread(), 1.f, Day);
}
