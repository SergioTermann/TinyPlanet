// The explorer's sounds and the ambience around them (see PlanetAudio.h for how sounds are played).

#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

void APlanetCharacter::MakeAudioLoops()
{
	if (bAudioMadeLoops || !GetRootComponent()) return;
	bAudioMadeLoops = true;
	USceneComponent* R = GetRootComponent();
	JetLoop = PlanetAudio::MakeLoop(R, TEXT("Jetpack"), 3000.f);
	AirLoop = PlanetAudio::MakeLoop(R, TEXT("Wind"), 1000.f, true);
	WindLoop = PlanetAudio::MakeLoop(R, TEXT("Wind"), 1000.f, true);
	WavesLoop = PlanetAudio::MakeLoop(R, TEXT("Waves"), 1000.f, true);
	RumbleLoop = PlanetAudio::MakeLoop(R, TEXT("Underwater"), 1000.f, true);
	PlanetAudio::ApplySettings(this);
}

const TCHAR* APlanetCharacter::StepSound(float& OutVolume) const
{
	OutVolume = 0.5f;
	const UCharacterMovementComponent* M = GetCharacterMovement();
	const UPlanetMovementComponent* PM = GetPlanetMovement();
	const APlanetWorld* P = PM ? PM->GetPlanet() : nullptr;
	const FVector Feet = GetActorLocation() + M->GetGravityDirection() * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (!P) return TEXT("StepHard");
	if (P->GetWaterDepthAt(Feet) > 4.f) { OutVolume = 0.6f; return TEXT("StepWater"); }
	const UPrimitiveComponent* Floor = M->CurrentFloor.HitResult.GetComponent();
	const bool bTerrain = !Floor || P->IsTerrain(Floor);
	if (P->IsSatellite())
	{
		if (!bTerrain) return TEXT("StepHard");
		switch (P->SatKind)
		{
		case 1: OutVolume = 0.55f; return TEXT("StepSand");    // snow
		case 2: OutVolume = 0.45f; return TEXT("StepGrass");   // moss
		case 3: return TEXT("StepHard");                       // basalt
		case 5: OutVolume = 0.45f; return TEXT("StepGrass");   // blossom meadows
		case 6: OutVolume = 0.4f; return TEXT("StepGrass");    // soft icing
		case 7: OutVolume = 0.5f; return TEXT("StepSand");     // moon dust
		default: return TEXT("StepSand");                      // red sand, coral sand
		}
	}
	if (!bTerrain)
	{
		// floors, decks and stairs: wood indoors and on the terraces, stone and concrete elsewhere
		return P->GetIndoorSkyOcclusion(Feet) < 0.6f ? TEXT("StepWood") : TEXT("StepHard");
	}
	const float Height = P->GetGroundHeight(Feet);
	if (Height < 120.f) { OutVolume = 0.5f; return TEXT("StepSand"); }   // the beach
	OutVolume = 0.42f;
	return TEXT("StepGrass");
}

void APlanetCharacter::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();
	PlanetAudio::Play(this, TEXT("Jump"), GetActorLocation(), 0.45f, FMath::FRandRange(0.95f, 1.05f), 1500.f);
}

void APlanetCharacter::TickAudio(float DeltaSeconds, bool bGliding)
{
	MakeAudioLoops();
	if (AudioStartDelay > 0.f) AudioStartDelay -= DeltaSeconds;
	const UCharacterMovementComponent* M = GetCharacterMovement();
	const UPlanetMovementComponent* PM = GetPlanetMovement();
	const APlanetWorld* P = PM ? PM->GetPlanet() : nullptr;
	const FVector Loc = GetActorLocation();
	const FVector Up = -M->GetGravityDirection();
	const FVector Vel = M->Velocity;
	const float GroundSpeed = FVector::VectorPlaneProject(Vel, Up).Size();
	const bool bFlying = IsFlyingMode();
	const bool bRiding = DrivenCar || Seat.IsValid() || IsOnRocket();

	// ---- footsteps: one each time a foot comes down in the walk cycle (every half turn of WalkPhase)
	const int32 FootNow = FMath::FloorToInt(WalkPhase / PI);
	if (M->IsMovingOnGround() && !bRiding && !bSwimming && GroundSpeed > 40.f)
	{
		if (FootNow != int32(StepDistance))
		{
			float Vol = 0.5f;
			const TCHAR* Kind = StepSound(Vol);
			const int32 Count = FCString::Strcmp(Kind, TEXT("StepWater")) == 0 ? 2 : 4;
			const FVector Feet = Loc - Up * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			PlanetAudio::PlayVariant(this, Kind, Count, Feet, Vol * (bSprinting ? 1.15f : 1.f), 0.08f, 1500.f);
		}
	}
	StepDistance = float(FootNow);

	// ---- water: the splash going in, strokes while swimming
	if (bSwimming && !bAudioWasSwimming && AudioStartDelay <= 0.f)
	{
		const float Fall = FMath::Max(0.f, -FVector::DotProduct(Vel, Up));
		PlanetAudio::Play(this, Fall > 150.f ? TEXT("Splash") : TEXT("SplashSmall"), Loc, FMath::Clamp(0.5f + Fall / 1200.f, 0.5f, 1.f), 1.f, 3000.f);
	}
	else if (!bSwimming && bAudioWasSwimming && Vel.Dot(Up) > 200.f)
	{
		PlanetAudio::Play(this, TEXT("SplashSmall"), Loc, 0.6f, 1.1f, 2000.f);   // leaping out
	}
	bAudioWasSwimming = bSwimming;
	if (bSwimming && GroundSpeed > 60.f)
	{
		// one stroke per arm: at the start and the middle of the crawl cycle
		const float Prev = AudioSwimCycle, Now = SwimCycle;
		const bool bWrapped = Now < Prev;
		auto Crossed = [&](float Mark) { return bWrapped ? (Prev < Mark || Now >= Mark) : (Prev < Mark && Now >= Mark); };
		if (Crossed(0.05f) || Crossed(0.55f)) PlanetAudio::PlayVariant(this, TEXT("Swim"), 2, Loc, 0.4f, 0.1f, 1500.f);
	}
	AudioSwimCycle = SwimCycle;

	// ---- the jetpack, and the rush of air when moving fast through it
	const bool bJet = (bFlying || bJetting) && !bGliding && !bClimbing && !bRiding && !bSwimming;
	PlanetAudio::DriveLoop(JetLoop, bJet ? (bSprinting && bFlying ? 0.75f : 0.55f) : 0.f, bJetting ? 1.08f : 1.f, DeltaSeconds, bJet ? 6.f : 3.f);
	const bool bInAir = !bRiding && !bSwimming && !M->IsMovingOnGround();
	const float AirRush = bInAir ? FMath::GetMappedRangeValueClamped(FVector2D(700.f, 3000.f), FVector2D(0.f, 0.7f), Vel.Size()) : 0.f;
	PlanetAudio::DriveLoop(AirLoop, AirRush, 1.f + AirRush * 0.35f, DeltaSeconds, 2.f);

	// ---- the place: wind, waves, birds by day, quiet nights (much quieter indoors), lava rumble
	const bool bAmbient = P && !IsOnRocket();
	const float Night = bAmbient ? P->GetNightAt(Loc) : 0.f;
	const float Indoors = bAmbient ? 1.f - FMath::Clamp(P->GetIndoorSkyOcclusion(Loc), 0.f, 1.f) : 0.f;   // 0 outside .. ~0.8 inside
	const float Out = 1.f - 0.85f * Indoors;
	const float Alt = bAmbient ? FMath::Max(0.f, (float)((Loc - P->GetPlanetCenter()).Size() - P->GetRadius())) : 0.f;
	WavesTimer -= DeltaSeconds;
	if (bAmbient && WavesTimer <= 0.f)
	{
		// how much sea is around: sample the ground in two rings (about 12 m and 30 m out)
		WavesTimer = 0.5f;
		const FVector Dir = (Loc - P->GetPlanetCenter()).GetSafeNormal();
		const FVector T1 = FVector::CrossProduct(Dir, FMath::Abs(Dir.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector T2 = FVector::CrossProduct(Dir, T1);
		int32 Sea = 0, All = 0;
		const float SeaBelow = P->HasWadingWater() ? P->GetFlatLevel() - 10.f : -30.f;   // (shallow water: the bed just under its surface)
		for (const float Dist : { 1200.f, 3000.f })
		{
			for (int32 k = 0; k < 8; ++k)
			{
				const float A = k * PI / 4.f;
				const FVector S = Loc + (T1 * FMath::Cos(A) + T2 * FMath::Sin(A)) * Dist;
				Sea += P->GetGroundHeight(S) < SeaBelow ? (Dist < 2000.f ? 2 : 1) : 0;
				All += Dist < 2000.f ? 2 : 1;
			}
		}
		const bool bWaterWorld = !P->IsSatellite() || P->SatKind == 2 || P->HasWadingWater();   // ponds, the lagoon, the soda sea
		WavesNear = bWaterWorld ? FMath::Clamp(float(Sea) / All * 1.6f, 0.f, 1.f) : 0.f;
	}
	const float Height = FMath::Clamp(1.f - Alt / 8000.f, 0.f, 1.f);   // the sounds of the ground fade with height
	const float WindVol = bAmbient ? (0.16f + 0.18f * FMath::Clamp(Alt / 3000.f, 0.f, 1.f)) * Out * (P->IsSatellite() && P->SatKind == 1 ? 1.5f : P->IsSatellite() && P->SatKind == 7 ? 0.f : 1.f) : 0.f;   // no air on the moon
	PlanetAudio::DriveLoop(WindLoop, WindVol, 1.f, DeltaSeconds, 0.5f);
	PlanetAudio::DriveLoop(WavesLoop, bAmbient ? WavesNear * 0.55f * Out * Height * (bSwimming ? 0.6f : 1.f) : 0.f, 1.f, DeltaSeconds, 0.4f);
	const bool bLife = bAmbient && (!P->IsSatellite() || P->SatKind == 2 || P->SatKind == 5);
	PlanetAudio::DriveLoop(RumbleLoop, bAmbient && P->IsSatellite() && P->SatKind == 3 ? 0.5f * Height : 0.f, 0.8f, DeltaSeconds, 0.5f);
	if (bLife && Night < 0.35f && Indoors < 0.3f && Height > 0.5f)
	{
		BirdTimer -= DeltaSeconds;
		if (BirdTimer <= 0.f)
		{
			BirdTimer = FMath::FRandRange(3.f, 11.f);
			// a bird somewhere in the trees around, 10 to 25 m away and a little above
			const FVector Dir = (Loc - P->GetPlanetCenter()).GetSafeNormal();
			const FVector Side = FVector::CrossProduct(Dir, FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f))).GetSafeNormal();
			const FVector At = Loc + Side * FMath::FRandRange(1000.f, 2500.f) + Dir * FMath::FRandRange(300.f, 900.f);
			PlanetAudio::PlayVariant(this, TEXT("Bird"), 3, At, 0.35f, 0.12f, 4500.f);
		}
	}
}
