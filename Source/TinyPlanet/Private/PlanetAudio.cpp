#include "PlanetAudio.h"
#include "PlanetUser.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/Package.h"

namespace
{
	TMap<FString, TObjectPtr<USoundBase>>& Cache()
	{
		static TMap<FString, TObjectPtr<USoundBase>> C;
		return C;
	}

	USoundBase* Find(const TCHAR* Name)
	{
		const FString Key(Name);
		if (TObjectPtr<USoundBase>* Hit = Cache().Find(Key)) return *Hit;
		const FString Path = FString::Printf(TEXT("/Game/Audio/S_%s.S_%s"), Name, Name);
		USoundBase* S = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (S) S->AddToRoot();   // a few small waves, kept for the whole run
		else UE_LOG(LogTemp, Warning, TEXT("Audio: no sound %s"), *Path);
		Cache().Add(Key, S);
		return S;
	}

	/** One shared falloff per range (rounded to whole metres). */
	USoundAttenuation* Falloff(float Range)
	{
		static TMap<int32, TObjectPtr<USoundAttenuation>> Made;
		const int32 Key = FMath::Max(1, FMath::RoundToInt(Range / 100.f));
		if (TObjectPtr<USoundAttenuation>* Hit = Made.Find(Key)) return *Hit;
		USoundAttenuation* A = NewObject<USoundAttenuation>(GetTransientPackage());
		A->AddToRoot();
		FSoundAttenuationSettings& S = A->Attenuation;
		S.bAttenuate = true;
		S.bSpatialize = true;
		S.AttenuationShape = EAttenuationShape::Sphere;
		S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		S.dBAttenuationAtMax = -50.f;
		S.AttenuationShapeExtents = FVector(FMath::Min(150.f, Key * 100.f * 0.1f), 0.f, 0.f);   // full volume this close
		S.FalloffDistance = Key * 100.f;
		S.NonSpatializedRadiusStart = 120.f;   // right next to you a sound is simply heard, not panned
		S.NonSpatializedRadiusEnd = 40.f;
		S.NonSpatializedRadiusMode = ENonSpatializedRadiusSpeakerMapMode::Direct2D;
		Made.Add(Key, A);
		return A;
	}

	TArray<PlanetAudio::FRecent>& Recent()
	{
		static TArray<PlanetAudio::FRecent> R;
		return R;
	}

	TArray<TWeakObjectPtr<UAudioComponent>>& Loops()
	{
		static TArray<TWeakObjectPtr<UAudioComponent>> L;
		return L;
	}

	void Note(const UObject* Context, const TCHAR* Name, const FVector& At, bool b2D, float Volume)
	{
		PlanetAudio::FRecent R;
		const UWorld* W = Context ? Context->GetWorld() : nullptr;
		R.Time = W ? W->GetTimeSeconds() : 0.0;
		R.Name = Name;
		R.At = At;
		R.b2D = b2D;
		R.Volume = Volume;
		TArray<PlanetAudio::FRecent>& L = Recent();
		if (L.Num() >= 64) L.RemoveAt(0);
		L.Add(MoveTemp(R));
	}

	bool bLoadedSettings = false;
	float MasterVolume = 0.8f;
	bool bMuted = false;

	void LoadSettings()
	{
		if (bLoadedSettings) return;
		bLoadedSettings = true;
		// Saved/Users/Device.json (the engine's settings file is never written on a phone)
		FString V;
		if (PlanetUser::GetDeviceSetting(TEXT("TinyPlanet.Sound"), TEXT("Volume"), V)) MasterVolume = FCString::Atof(*V);
		if (PlanetUser::GetDeviceSetting(TEXT("TinyPlanet.Sound"), TEXT("Muted"), V)) bMuted = V.ToBool();
		MasterVolume = FMath::Clamp(MasterVolume, 0.f, 1.f);
	}

	void SaveSettings()
	{
		PlanetUser::SetDeviceSetting(TEXT("TinyPlanet.Sound"), TEXT("Volume"), FString::SanitizeFloat(MasterVolume));
		PlanetUser::SetDeviceSetting(TEXT("TinyPlanet.Sound"), TEXT("Muted"), bMuted ? TEXT("True") : TEXT("False"));
	}
}

namespace PlanetAudio
{
	void Play(const UObject* Context, const TCHAR* Name, const FVector& At, float Volume, float Pitch, float Range)
	{
		Note(Context, Name, At, false, Volume);
		if (USoundBase* S = Find(Name))
		{
			UGameplayStatics::PlaySoundAtLocation(Context, S, At, Volume, Pitch, 0.f, Falloff(Range));
		}
	}

	void Play2D(const UObject* Context, const TCHAR* Name, float Volume, float Pitch)
	{
		Note(Context, Name, FVector::ZeroVector, true, Volume);
		if (USoundBase* S = Find(Name))
		{
			UGameplayStatics::PlaySound2D(Context, S, Volume, Pitch);
		}
	}

	void PlayVariant(const UObject* Context, const TCHAR* Base, int32 Count, const FVector& At, float Volume, float PitchJitter, float Range)
	{
		const FString Name = FString::Printf(TEXT("%s%d"), Base, FMath::RandRange(1, FMath::Max(1, Count)));
		Play(Context, *Name, At, Volume, 1.f + FMath::FRandRange(-PitchJitter, PitchJitter), Range);
	}

	UAudioComponent* MakeLoop(USceneComponent* Parent, const TCHAR* Name, float Range, bool b2D)
	{
		if (!Parent) return nullptr;
		USoundBase* S = Find(Name);
		UAudioComponent* C = NewObject<UAudioComponent>(Parent->GetOwner(), NAME_None);
		C->SetupAttachment(Parent);
		C->bAutoActivate = false;
		C->bAutoDestroy = false;
		C->bAllowSpatialization = !b2D;
		C->bIsUISound = false;
		if (!b2D)
		{
			C->bOverrideAttenuation = false;
			C->AttenuationSettings = Falloff(Range);
		}
		C->SetSound(S);
		C->SetVolumeMultiplier(0.f);
		C->ComponentTags.Add(FName(Name));
		C->RegisterComponent();
		Loops().Add(C);
		return C;
	}

	void SetLoopSound(UAudioComponent* Loop, const TCHAR* Name)
	{
		if (!Loop || (Loop->ComponentTags.Num() && Loop->ComponentTags[0] == FName(Name))) return;
		const bool bWas = Loop->IsActive();
		Loop->SetSound(Find(Name));
		Loop->ComponentTags.Reset();
		Loop->ComponentTags.Add(FName(Name));
		if (bWas) Loop->Play();
	}

	void DriveLoop(UAudioComponent* Loop, float Volume, float Pitch, float DeltaSeconds, float Rate)
	{
		if (!Loop) return;
		const float Now = Loop->VolumeMultiplier;
		const float V = FMath::FInterpConstantTo(Now, FMath::Max(Volume, 0.f), DeltaSeconds, Rate);
		Loop->SetVolumeMultiplier(V);
		Loop->SetPitchMultiplier(FMath::Clamp(Pitch, 0.25f, 3.f));
		if (V > 0.001f && !Loop->IsActive()) Loop->Play();
		else if (V <= 0.001f && Loop->IsActive()) Loop->Stop();
	}

	float GetVolume(const UObject* Context)
	{
		LoadSettings();
		return MasterVolume;
	}

	bool IsMuted(const UObject* Context)
	{
		LoadSettings();
		return bMuted;
	}

	void ApplySettings(const UObject* Context)
	{
		LoadSettings();
		const UWorld* W = Context ? Context->GetWorld() : nullptr;
		if (FAudioDevice* D = W ? W->GetAudioDeviceRaw() : nullptr)
		{
			D->SetTransientPrimaryVolume(bMuted ? 0.f : MasterVolume);
		}
	}

	void SetVolume(const UObject* Context, float Volume, bool bSave)
	{
		LoadSettings();
		MasterVolume = FMath::Clamp(Volume, 0.f, 1.f);
		if (MasterVolume > 0.f) bMuted = false;
		ApplySettings(Context);
		if (bSave) SaveSettings();
	}

	void SetMuted(const UObject* Context, bool bInMuted, bool bSave)
	{
		LoadSettings();
		bMuted = bInMuted;
		ApplySettings(Context);
		if (bSave) SaveSettings();
	}

	bool HasDevice(const UObject* Context)
	{
		const UWorld* W = Context ? Context->GetWorld() : nullptr;
		return W && W->GetAudioDeviceRaw() != nullptr;
	}

	const TArray<FRecent>& GetRecent()
	{
		return Recent();
	}

	void GetActiveLoops(TArray<TPair<FString, float>>& Out)
	{
		Out.Reset();
		TArray<TWeakObjectPtr<UAudioComponent>>& L = Loops();
		for (int32 i = L.Num() - 1; i >= 0; --i)
		{
			UAudioComponent* C = L[i].Get();
			if (!C) { L.RemoveAtSwap(i); continue; }
			if (C->VolumeMultiplier > 0.001f)
			{
				Out.Add(TPair<FString, float>(C->ComponentTags.Num() ? C->ComponentTags[0].ToString() : FString(), C->VolumeMultiplier));
			}
		}
	}
}
