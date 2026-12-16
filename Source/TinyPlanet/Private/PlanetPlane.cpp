#include "PlanetPlane.h"
#include "PlanetWorld.h"
#include "SmoothMesh.h"
#include "PlanetCar.h"
#include "ProceduralMeshComponent.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetPlaneDetail
{
	using namespace SmoothMesh;

	constexpr float MaxSpeed = 3200.f;      // cm/s (~115 km/h)
	constexpr float MaxBoost = 5200.f;      // ~187 km/h with Shift
	constexpr float MaxReverse = 300.f;     // taxiing backwards on the ground / water
	constexpr float Accel = 700.f, BoostAccel = 1150.f, Brake = 1800.f, Rolling = 220.f, AirBrake = 700.f;
	constexpr float TakeoffSpeed = 1500.f;  // Space lifts it off from here (54 km/h)
	constexpr float StallSpeed = 700.f;     // below this the wings stop holding it up
	constexpr float MinAirSpeed = 900.f;    // the engine never lets it get slower than this in the air
	constexpr float ClimbRate = 900.f, DiveRate = 1200.f;   // cm/s at full Space / Ctrl
	constexpr float AirTurn = 55.f, GroundTurn = 45.f;      // deg/s at full A/D
	constexpr float WaterDraft = 18.f;      // the floats sit this deep in the sea

	enum EM : uint8 { White, Blue, Yellow, Cowl, Belly, Glass, Steel, Black, Red, Green, Lamp, NumMats };
}

APlanetPlane::APlanetPlane()
{
	PrimaryActorTick.bCanEverTick = true;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->InitBoxExtent(FVector(HalfLength, HalfWidth, HalfHeight));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;

	// Airframe space: X forward, Z up, origin on the ground under the middle of the floats
	Airframe = CreateDefaultSubobject<USceneComponent>(TEXT("Airframe"));
	Airframe->SetupAttachment(Box);
	Airframe->SetRelativeLocation(FVector(0.f, 0.f, -RootZ));

	PropPivot = CreateDefaultSubobject<USceneComponent>(TEXT("PropPivot"));
	PropPivot->SetupAttachment(Airframe);
	PropPivot->SetRelativeLocation(FVector(274.f, 0.f, 150.f));

	LandingLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("LandingLight"));
	LandingLight->SetupAttachment(Airframe);
	LandingLight->SetRelativeLocation(FVector(95.f, -160.f, 228.f));
	LandingLight->SetRelativeRotation(FRotator(-9.f, 0.f, 0.f));
	LandingLight->SetIntensityUnits(ELightUnits::Lumens);
	LandingLight->SetIntensity(6000.f);
	LandingLight->SetAttenuationRadius(6000.f);
	LandingLight->SetOuterConeAngle(26.f);
	LandingLight->SetInnerConeAngle(12.f);
	LandingLight->SetLightColor(FLinearColor(1.f, 0.95f, 0.85f));
	LandingLight->SetCastShadows(false);
	LandingLight->SetVisibility(false);
}

USceneComponent* APlanetPlane::GetSeatParent() const
{
	return Airframe;
}

void APlanetPlane::Init(APlanetWorld* InPlanet, const FVector& GroundPoint, const FVector& Forward)
{
	Planet = InPlanet;
	const FVector Center = InPlanet->GetPlanetCenter();
	const FVector Up = (GroundPoint - Center).GetSafeNormal();
	const FVector Fwd = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	SetActorLocationAndRotation(GroundPoint + Up * RootZ, FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);
	BuildMeshes();
	OnPlaced();
	RememberStart();
}

void APlanetPlane::OnPlaced()
{
	const APlanetWorld* P = Planet.Get();
	if (!P) return;
	const FVector Loc = GetActorLocation();
	Heading = GetActorForwardVector();
	SmoothUp = (Loc - P->GetPlanetCenter()).GetSafeNormal();
	Altitude = FVector::Dist(Loc, P->GetPlanetCenter()) - P->GetRadius() - RootZ;
	const float Floor = FloorAt(Loc);
	bAirborne = Altitude > Floor + 60.f;
	if (!bAirborne) Altitude = Floor;
	VSpeed = Pitch = Bank = 0.f;
}

float APlanetPlane::FloorAt(const FVector& WorldPos, FVector* OutNormal) const
{
	const APlanetWorld* P = Planet.Get();
	if (!P) return 0.f;
	const FVector Center = P->GetPlanetCenter();
	const float R = P->GetRadius();
	const FVector Up = (WorldPos - Center).GetSafeNormal();
	float H = P->GetGroundHeight(WorldPos);
	FVector N = Up;

	// Whatever is under the floats (a roof, the dock, the garden wall) counts as ground; tree trunks don't
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetPlaneFloor), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	const FVector Start = Center + Up * (R + FMath::Max(Altitude, H) + 80.f);
	const FVector End = Center + Up * (R + FMath::Min(H, 0.f) - 300.f);
	for (int32 Try = 0; Try < 4; ++Try)
	{
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)) break;
		if (Cast<UInstancedStaticMeshComponent>(Hit.GetComponent()))
		{
			Params.AddIgnoredComponent(Hit.GetComponent());
			continue;
		}
		H = FVector::Dist(Hit.ImpactPoint, Center) - R;
		if ((Hit.ImpactNormal | Up) > 0.5f) N = Hit.ImpactNormal;
		break;
	}
	// The sea carries it on its floats
	if (H < -PlanetPlaneDetail::WaterDraft) { H = -PlanetPlaneDetail::WaterDraft; N = Up; }
	if (OutNormal) *OutNormal = N;
	return H;
}

FVector APlanetPlane::FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const
{
	const FQuat Q = GetActorQuat();
	const FVector Loc = GetActorLocation();
	const FVector Up = Q.GetUpVector();
	const FVector Side = Q.GetRightVector();
	// High up: step out beside the cabin and fall (the jetpack and the wings still work)
	if (bAirborne && Altitude - FloorAt(Loc) > 250.f)
	{
		return Loc - Side * (HalfWidth + CapsuleRadius + 60.f) - Up * 40.f;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetPlaneExit), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	const FVector Offsets[] = {
		{ 30.f, -(HalfWidth + CapsuleRadius + 30.f), 0.f }, { 30.f, HalfWidth + CapsuleRadius + 30.f, 0.f },
		{ -(HalfLength + CapsuleRadius + 40.f), 0.f, 0.f }, { HalfLength + CapsuleRadius + 70.f, 0.f, 0.f } };
	for (const FVector& O : Offsets)
	{
		const FVector Pt = Loc + Q.RotateVector(O) + Up * (CapsuleHalfHeight - RootZ + 15.f);
		if (!GetWorld()->OverlapAnyTestByChannel(Pt, Q, ECC_Pawn, FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight), Params)) return Pt;
	}
	return Loc + Up * (HalfHeight + CapsuleHalfHeight + 30.f);   // on top of the wing
}

void APlanetPlane::Tick(float DeltaSeconds)
{
	using namespace PlanetPlaneDetail;
	Super::Tick(DeltaSeconds);
	TickEngineSound(DeltaSeconds, TEXT("PlaneEngine"), MaxSpeed, 0.6f);
	APlanetWorld* P = Planet.Get();
	if (!P) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	Clock += Dt;
	const FVector Center = P->GetPlanetCenter();
	const float R = P->GetRadius();
	FVector Loc = GetActorLocation();
	FVector Up = (Loc - Center).GetSafeNormal();
	if (Heading.IsZero()) Heading = GetActorForwardVector();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();
	if (SmoothUp.IsZero()) SmoothUp = Up;

	const bool bPiloted = Driver != nullptr;
	const float In = bPiloted ? Throttle : 0.f;
	const float LiftIn = bPiloted ? Lift : 0.f;
	const float St = bPiloted ? Steer : 0.f;
	const float MaxFwd = bBoost ? MaxBoost : MaxSpeed;

	// ---- Speed: on the ground it rolls to a stop; in the air the engine holds whatever speed you set ----
	if (!bAirborne)
	{
		if (In * Speed < -1.f) Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Brake);
		else if (In > 0.05f) Speed += In * (bBoost ? BoostAccel : Accel) * Dt;
		else if (In < -0.05f) Speed = FMath::Max(Speed + In * 400.f * Dt, -MaxReverse);
		else Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Rolling);
		if (Speed > MaxFwd) Speed = FMath::FInterpConstantTo(Speed, MaxFwd, Dt, Brake);
	}
	else
	{
		if (In > 0.05f) Speed += In * (bBoost ? BoostAccel : Accel) * Dt;
		else if (In < -0.05f) Speed = FMath::FInterpConstantTo(Speed, MinAirSpeed, Dt, AirBrake * -In);
		else if (!bPiloted) Speed = FMath::FInterpConstantTo(Speed, MinAirSpeed, Dt, 150.f);
		// Climbing costs speed, diving gains it
		Speed -= VSpeed * 0.25f * Dt;
		if (Speed > MaxFwd) Speed = FMath::FInterpConstantTo(Speed, MaxFwd, Dt, 900.f);
		Speed = FMath::Max(Speed, MinAirSpeed);
	}

	// ---- Climb and descend ----
	const float Wing = FMath::Clamp((Speed - StallSpeed) / (TakeoffSpeed - StallSpeed), 0.f, 1.f);
	if (bAirborne)
	{
		float TargetVS = LiftIn > 0.f ? LiftIn * ClimbRate * Wing : LiftIn * DiveRate;
		TargetVS -= (1.f - Wing) * 700.f;                     // too slow: it sinks
		if (!bPiloted) TargetVS = FMath::Min(TargetVS, -250.f);   // nobody at the controls: it glides down
		VSpeed = FMath::FInterpTo(VSpeed, TargetVS, Dt, 2.5f);
		Altitude += VSpeed * Dt;
		if (Altitude > Ceiling) { Altitude = Ceiling; VSpeed = FMath::Min(VSpeed, 0.f); }
	}
	else
	{
		VSpeed = 0.f;
		if (LiftIn > 0.1f && Speed >= TakeoffSpeed)
		{
			bAirborne = true;
			VSpeed = 250.f;
		}
	}

	// ---- Turn: bank in the air, steer the floats' water rudders / nose wheel on the ground ----
	const float YawRate = bAirborne ? AirTurn * St : GroundTurn * St * FMath::Clamp(FMath::Abs(Speed) / 400.f, 0.f, 1.f) * FMath::Sign(Speed);
	Heading = FQuat(Up, FMath::DegreesToRadians(YawRate) * Dt).RotateVector(Heading);

	// ---- Along a great circle at this height, bumping into what is in the way ----
	const FVector Delta = Heading * Speed * Dt;
	if (!Delta.IsNearlyZero(0.01f))
	{
		const float Dist = FVector::Dist(Loc, Center);
		const FVector Target = Center + (Loc + Delta - Center).GetSafeNormal() * Dist;
		FHitResult Hit;
		SetActorLocation(Target, true, &Hit);
		if (Hit.bBlockingHit)
		{
			if ((Hit.ImpactNormal | Up) > 0.6f)
			{
				SetActorLocation(Target, false);   // a ledge under the floats: ride up onto it
			}
			else if (Hit.bStartPenetrating)
			{
				SetActorLocation(Loc + Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
				Speed *= 0.5f;
			}
			else
			{
				const FVector HN = FVector::VectorPlaneProject(Hit.Normal, Up).GetSafeNormal();
				const float HeadOn = -(Heading | HN) * FMath::Sign(Speed);
				Speed = HeadOn > 0.75f ? -Speed * 0.15f : Speed * 0.6f;
				FHitResult Hit2;
				SetActorLocation(GetActorLocation() + FVector::VectorPlaneProject(Delta * (1.f - Hit.Time), HN), true, &Hit2);
			}
		}
	}

	// ---- Height: touch down, follow the ground, or run off a crest into the air ----
	Loc = GetActorLocation();
	Up = (Loc - Center).GetSafeNormal();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();
	FVector GroundN = Up;
	float Floor = FloorAt(Loc, &GroundN);
	// the floats' bows and sterns must clear rising ground too
	for (const float Along : { 230.f, -230.f })
	{
		Floor = FMath::Max(Floor, FloorAt(Loc + Heading * Along));
	}
	if (bAirborne)
	{
		if (Altitude <= Floor)
		{
			if (VSpeed < -700.f) Speed *= 0.7f;   // hard landing
			Altitude = Floor;
			VSpeed = 0.f;
			bAirborne = false;
		}
	}
	else if (Floor < Altitude - 90.f && Speed > TakeoffSpeed * 0.8f)
	{
		bAirborne = true;   // off the edge at speed: it flies on
		VSpeed = 0.f;
	}
	else
	{
		Altitude = Floor > Altitude ? Floor : FMath::FInterpTo(Altitude, Floor, Dt, 10.f);
	}
	SmoothUp = FMath::VInterpTo(SmoothUp, bAirborne ? Up : (GroundN * 0.6f + Up * 0.4f).GetSafeNormal(), Dt, 6.f).GetSafeNormal();
	const FVector Fwd = FVector::VectorPlaneProject(Heading, SmoothUp).GetSafeNormal();
	SetActorLocationAndRotation(Center + Up * (R + Altitude + RootZ), FRotationMatrix::MakeFromXZ(Fwd, SmoothUp).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);

	// ---- Attitude: nose follows the climb, wings bank into turns ----
	const float PitchT = bAirborne ? FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(VSpeed, FMath::Max(Speed, 300.f))), -25.f, 25.f)
		: (LiftIn > 0.f && Speed > TakeoffSpeed * 0.7f ? 5.f : 0.f);
	Pitch = FMath::FInterpTo(Pitch, PitchT, Dt, 3.f);
	Bank = FMath::FInterpTo(Bank, bAirborne ? St * 32.f : 0.f, Dt, 2.5f);
	Airframe->SetRelativeRotation(FRotator(Pitch, 0.f, Bank));

	// ---- Propeller ----
	const float RpmT = bPiloted ? 10.f + 26.f * FMath::Clamp(Speed / MaxSpeed, 0.f, 1.4f) + 8.f * FMath::Max(In, 0.f) : (bAirborne ? 6.f : 0.f);
	Rpm = FMath::FInterpTo(Rpm, RpmT, Dt, 1.5f);
	PropSpin = FMath::Fmod(PropSpin + Rpm * 360.f * Dt, 360.f);
	PropPivot->SetRelativeRotation(FRotator(0.f, 0.f, PropSpin));
	if (PropDisc && DiscMID)
	{
		const float Blur = FMath::Clamp((Rpm - 8.f) / 20.f, 0.f, 1.f);
		PropDisc->SetVisibility(Blur > 0.f);
		DiscMID->SetScalarParameterValue(TEXT("Opacity"), 0.13f * Blur);
	}

	// ---- Lights: strobe while the engine runs, landing light after dusk ----
	if (Strobe) Strobe->SetVisibility((bPiloted || bAirborne) && FMath::Fmod(Clock, 1.3f) < 0.08f);
	const float Night = P->GetNightAmount();
	const bool bLight = bPiloted && Night > 0.25f;
	LandingLight->SetVisibility(bLight);
	if (bLight) LandingLight->SetIntensity(6000.f * Night);
}

void APlanetPlane::BuildMeshes()
{
	using namespace PlanetPlaneDetail;

	TArray<FB> AirB, PropB, DiscB, StrobeB;
	AirB.SetNum(NumMats);
	PropB.SetNum(NumMats);
	DiscB.SetNum(1);
	StrobeB.SetNum(1);

	// A loft along X whose quads each pick a material (by where they are on the ring and along the body)
	auto PaintedLoft = [&](const TArray<FSKey>& Keys, int32 NU, TFunctionRef<EM(float X, float CosUp, float SinSide)> Paint)
	{
		const TArray<FSKey> Rows = Sample(Keys, 4);
		TArray<FVector> G;
		for (const FSKey& k : Rows)
		{
			for (int32 u = 0; u < NU; ++u) G.Add(RingPoint(k, 2.f * PI * u / NU));
		}
		SurfacePick([&](int32 u, int32 v) -> FB&
		{
			const float A = 2.f * PI * (u + 0.5f) / NU;
			const float X = 0.5f * (Rows[v].C.X + Rows[FMath::Min(v + 1, Rows.Num() - 1)].C.X);
			return AirB[Paint(X, FMath::Cos(A), FMath::Sin(A))];
		}, G, NU, Rows.Num());
	};
	// Section across X: F = up, S = side
	auto KX = [](float X, float Y, float Z, float RUp, float RDown, float RS, float N = 2.5f)
	{
		FSKey k = K(X, Y, Z, RUp, RDown, RS, N);
		k.F = FVector(0, 0, 1);
		k.S = FVector(0, 1, 0);
		return k;
	};

	// ---------------- Fuselage: white, blue cheat line with a yellow pinstripe, dark windows, blue cowling ----------------
	{
		const TArray<FSKey> Body = {
			KX(-345.f, 0, 178.f, 0.f, 0.f, 0.f),
			KX(-336.f, 0, 178.f, 7.f, 7.f, 5.f),
			KX(-260.f, 0, 172.f, 20.f, 18.f, 16.f),
			KX(-150.f, 0, 163.f, 40.f, 36.f, 34.f),
			KX(-40.f, 0, 158.f, 60.f, 50.f, 50.f),
			KX(60.f, 0, 158.f, 64.f, 52.f, 54.f),
			KX(150.f, 0, 154.f, 55.f, 48.f, 50.f),
			KX(215.f, 0, 150.f, 42.f, 40.f, 42.f),
			KX(255.f, 0, 150.f, 30.f, 30.f, 32.f),
			KX(268.f, 0, 150.f, 18.f, 18.f, 20.f),
			KX(272.f, 0, 150.f, 0.f, 0.f, 0.f),
		};
		PaintedLoft(Body, 32, [](float X, float Cu, float Sn) -> EM
		{
			if (X > 205.f) return Cowl;
			const bool bCabin = X > -25.f && X < 128.f && Cu > 0.22f && Cu < 0.82f && !(X > 38.f && X < 50.f);
			const bool bScreen = X > 108.f && X < 142.f && Cu > 0.22f;
			if (bCabin || bScreen) return Glass;
			if (Cu > -0.28f && Cu < 0.0f && X < 200.f) return Blue;
			if (Cu >= 0.0f && Cu < 0.07f && X < 200.f) return Yellow;
			if (Cu < -0.62f) return Belly;
			return White;
		});
		// Exhaust stub and a little step under the door
		Capsule(AirB[Steel], FVector(200.f, 34.f, 118.f), FVector(222.f, 40.f, 104.f), 3.2f, 2.6f, 10);
		RoundBox(AirB[Black], FVector(30.f, -60.f, 96.f), FVector(10.f, 8.f, 1.5f), 1.f);
	}

	// ---------------- High wing on top of the cabin, yellow tips, nav lights, struts ----------------
	{
		RoundBox(AirB[White], FVector(48.f, 0.f, 236.f), FVector(48.f, HalfSpan, 7.f), 6.f, FRotator::ZeroRotator, 4.f, 24);
		RoundBox(AirB[White], FVector(52.f, 0.f, 226.f), FVector(50.f, 44.f, 7.f), 5.f);   // root fairing
		for (const float S : { 1.f, -1.f })
		{
			RoundBox(AirB[Yellow], FVector(48.f, S * (HalfSpan - 16.f), 236.f), FVector(49.f, 18.f, 7.6f), 6.f);
			RoundBox(AirB[Blue], FVector(10.f, S * (HalfSpan - 150.f), 236.f), FVector(10.f, 110.f, 7.3f), 3.f);   // ailerons
			Ellipsoid(AirB[S > 0.f ? Green : Red], FVector(62.f, S * (HalfSpan + 3.f), 236.f), FVector(6.f, 3.f, 3.f), FRotator::ZeroRotator, 12, 6);
			Capsule(AirB[Steel], FVector(68.f, S * 46.f, 120.f), FVector(62.f, S * 255.f, 230.f), 3.f, 3.f, 10);
			Capsule(AirB[Steel], FVector(18.f, S * 46.f, 122.f), FVector(28.f, S * 250.f, 230.f), 3.f, 3.f, 10);
		}
		// Landing light in the left wing's leading edge
		Ellipsoid(AirB[Lamp], FVector(95.f, -160.f, 233.f), FVector(2.f, 10.f, 4.f), FRotator::ZeroRotator, 12, 6);
	}

	// ---------------- Tail ----------------
	{
		RoundBox(AirB[White], FVector(-300.f, 0.f, 182.f), FVector(34.f, 160.f, 4.5f), 4.f);
		for (const float S : { 1.f, -1.f }) RoundBox(AirB[Yellow], FVector(-300.f, S * 150.f, 182.f), FVector(35.f, 12.f, 5.f), 4.f);
		const FRotator Sweep(24.f, 0.f, 0.f);
		const FVector FinC(-300.f, 0.f, 236.f);
		RoundBox(AirB[White], FinC, FVector(42.f, 4.5f, 62.f), 4.f, Sweep);
		RoundBox(AirB[Blue], FinC + Sweep.RotateVector(FVector(-30.f, 0.f, 0.f)), FVector(14.f, 5.f, 60.f), 3.f, Sweep);   // rudder
		RoundBox(AirB[Yellow], FinC + Sweep.RotateVector(FVector(0.f, 0.f, 56.f)), FVector(43.f, 5.2f, 8.f), 3.f, Sweep);
		Ellipsoid(AirB[Lamp], FVector(-352.f, 0.f, 178.f), FVector(3.f, 2.5f, 2.5f), FRotator::ZeroRotator, 10, 5);   // tail light
		Ellipsoid(StrobeB[0], FinC + Sweep.RotateVector(FVector(0.f, 0.f, 66.f)), FVector(5.f, 4.f, 4.f), FRotator::ZeroRotator, 12, 6);
	}

	// ---------------- Floats with retractable wheels, and their struts ----------------
	for (const float S : { 1.f, -1.f })
	{
		const float Y = S * 105.f;
		const TArray<FSKey> Float = {
			KX(-250.f, Y, 30.f, 0.f, 0.f, 0.f, 2.6f),
			KX(-240.f, Y, 30.f, 14.f, 12.f, 12.f, 2.6f),
			KX(-150.f, Y, 33.f, 24.f, 26.f, 24.f, 2.6f),
			KX(0.f, Y, 34.f, 27.f, 30.f, 26.f, 2.6f),
			KX(140.f, Y, 34.f, 26.f, 30.f, 25.f, 2.6f),
			KX(210.f, Y, 40.f, 20.f, 18.f, 18.f, 2.6f),
			KX(245.f, Y, 52.f, 10.f, 8.f, 9.f, 2.6f),
			KX(255.f, Y, 56.f, 0.f, 0.f, 0.f, 2.6f),
		};
		PaintedLoft(Float, 20, [](float X, float Cu, float Sn) -> EM { return Cu < -0.35f ? Belly : Cu < -0.05f ? Blue : White; });
		for (const float X : { 95.f, -125.f })
		{
			Ellipsoid(AirB[Black], FVector(X, Y, 12.f), FVector(12.f, 5.f, 12.f), FRotator::ZeroRotator, 14, 6);
			Ellipsoid(AirB[Steel], FVector(X, Y + S * 5.f, 12.f), FVector(5.f, 1.f, 5.f), FRotator::ZeroRotator, 10, 4);
		}
		Capsule(AirB[Steel], FVector(95.f, Y, 58.f), FVector(90.f, S * 38.f, 112.f), 3.2f, 3.2f, 10);
		Capsule(AirB[Steel], FVector(-60.f, Y, 60.f), FVector(-40.f, S * 38.f, 114.f), 3.2f, 3.2f, 10);
		Capsule(AirB[Steel], FVector(95.f, Y, 58.f), FVector(-40.f, S * 38.f, 114.f), 2.2f, 2.2f, 8);
	}
	Capsule(AirB[Steel], FVector(95.f, -105.f, 56.f), FVector(95.f, 105.f, 56.f), 2.4f, 2.4f, 8);       // spreader bars
	Capsule(AirB[Steel], FVector(-60.f, -105.f, 58.f), FVector(-60.f, 105.f, 58.f), 2.4f, 2.4f, 8);

	// ---------------- Propeller (PropPivot space, spins around X) ----------------
	Ellipsoid(PropB[Yellow], FVector(8.f, 0.f, 0.f), FVector(22.f, 15.f, 15.f), FRotator::ZeroRotator, 16, 8);
	for (const float S : { 1.f, -1.f })
	{
		RoundBox(PropB[Black], FVector(0.f, 0.f, S * 52.f), FVector(2.5f, 7.f, 46.f), 2.f, FRotator(0.f, S * 14.f, 0.f));
		RoundBox(PropB[Yellow], FVector(0.f, 0.f, S * 96.f), FVector(2.7f, 7.4f, 5.f), 2.f, FRotator(0.f, S * 14.f, 0.f));
	}
	Ellipsoid(DiscB[0], FVector::ZeroVector, FVector(0.6f, 100.f, 100.f), FRotator::ZeroRotator, 32, 4);

	// ---------------- Materials and components ----------------
	auto Load = [](const TCHAR* Path) { return LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet); };
	UMaterialInterface* Lit = Load(TEXT("/Game/Materials/M_Lit.M_Lit"));
	if (!Lit) Lit = Load(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* GlassBase = Load(TEXT("/Game/Materials/M_Glass.M_Glass"));
	if (!GlassBase) GlassBase = Lit;
	auto MID = [&](UMaterialInterface* Base, const FLinearColor& C, float Rough, float Metal, const FLinearColor& Em = FLinearColor::Black)
	{
		UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Base, this);
		D->SetVectorParameterValue(TEXT("Color"), C);
		D->SetScalarParameterValue(TEXT("Roughness"), Rough);
		D->SetScalarParameterValue(TEXT("Metallic"), Metal);
		D->SetVectorParameterValue(TEXT("Emissive"), Em);
		return D;
	};
	UMaterialInterface* Mats[NumMats] = {};
	Mats[White]  = MID(Lit, FLinearColor(0.82f, 0.82f, 0.80f), 0.3f, 0.f);
	Mats[Blue]   = MID(Lit, FLinearColor(0.015f, 0.07f, 0.32f), 0.3f, 0.f);
	Mats[Yellow] = MID(Lit, FLinearColor(0.92f, 0.55f, 0.02f), 0.35f, 0.f);
	Mats[Cowl]   = MID(Lit, FLinearColor(0.02f, 0.06f, 0.24f), 0.25f, 0.2f);
	Mats[Belly]  = MID(Lit, FLinearColor(0.45f, 0.47f, 0.5f), 0.45f, 0.f);
	Mats[Glass]  = MID(Lit, FLinearColor(0.012f, 0.02f, 0.03f), 0.06f, 0.4f);   // tinted windows (opaque: from the cockpit you see straight out)
	Mats[Steel]  = MID(Lit, FLinearColor(0.62f, 0.63f, 0.65f), 0.3f, 1.f);
	Mats[Black]  = MID(Lit, FLinearColor(0.02f, 0.021f, 0.024f), 0.5f, 0.f);
	Mats[Red]    = MID(Lit, FLinearColor(0.5f, 0.02f, 0.02f), 0.2f, 0.f, FLinearColor(6.f, 0.2f, 0.1f));
	Mats[Green]  = MID(Lit, FLinearColor(0.02f, 0.5f, 0.1f), 0.2f, 0.f, FLinearColor(0.2f, 5.f, 0.8f));
	Mats[Lamp]   = MID(Lit, FLinearColor(0.9f, 0.9f, 0.85f), 0.2f, 0.f, FLinearColor(3.f, 2.8f, 2.4f));

	auto AddMesh = [&](FB& B, UMaterialInterface* Mat, USceneComponent* Parent, bool bShadow) -> UStaticMeshComponent*
	{
		if (B.Tris.Num() == 0) return nullptr;
		UStaticMesh* Mesh = B.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("PlaneMesh")), nullptr, false);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetMaterial(0, Mat);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(bShadow);
		C->SetupAttachment(Parent);
		C->RegisterComponent();
		Parts.Add(C);
		return C;
	};
	for (int32 m = 0; m < NumMats; ++m) AddMesh(AirB[m], Mats[m], Airframe, m != Red && m != Green && m != Lamp);
	for (int32 m = 0; m < NumMats; ++m) AddMesh(PropB[m], Mats[m], PropPivot, true);
	Strobe = AddMesh(StrobeB[0], MID(Lit, FLinearColor::White, 0.2f, 0.f, FLinearColor(30.f, 30.f, 32.f)), Airframe, false);
	if (Strobe) Strobe->SetVisibility(false);

	DiscMID = UMaterialInstanceDynamic::Create(GlassBase, this);
	DiscMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.05f, 0.05f, 0.06f));
	DiscMID->SetScalarParameterValue(TEXT("Roughness"), 0.6f);
	DiscMID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
	PropDisc = AddMesh(DiscB[0], DiscMID, PropPivot, false);
	if (PropDisc) PropDisc->SetVisibility(false);
}

// ------------------------------------------------------------------------------------------
// Parking spot: open, level ground near the villa with a clear strip ahead to take off along
// ------------------------------------------------------------------------------------------

void APlanetWorld::SpawnPlane()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome || Plane) return;
	const FVector Center = GetActorLocation();
	const FVector Home = HomeDir.GetSafeNormal();
	const FVector T1 = FVector::VectorPlaneProject(HomeF, Home).GetSafeNormal();
	const FVector T2 = FVector::CrossProduct(Home, T1);
	auto Walk = [&](const FVector& From, const FVector& Dir, float Dist)
	{
		const FVector Axis = FVector::CrossProduct(From, Dir).GetSafeNormal();
		return FQuat(Axis, Dist / Radius).RotateVector(From).GetSafeNormal();
	};
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetPlaneSpot), false, this);
	Params.AddIgnoredComponent(TerrainMesh.Get());
	if (Car) Params.AddIgnoredActor(Car.Get());   // the car will move; don't let it decide

	FVector BestDir = FVector::ZeroVector, BestFwd = FVector::ZeroVector;
	float BestScore = BIG_NUMBER;
	for (float Ring = 3500.f; Ring <= 14000.f && BestScore == BIG_NUMBER; Ring += 700.f)
	{
		for (int32 a = 0; a < 32; ++a)
		{
			const float Ang = 2.f * PI * a / 32.f;
			const FVector Out = T1 * FMath::Cos(Ang) + T2 * FMath::Sin(Ang);
			const FVector Dir = Walk(Home, Out, Ring);
			const float H0 = HeightAt(Dir);
			if (H0 < 40.f) continue;
			for (int32 h = 0; h < 12; ++h)
			{
				// Heading: the tangent at Dir, turned h * 30 degrees from "away from home"
				const FVector Away = FVector::VectorPlaneProject(Dir - Home, Dir).GetSafeNormal();
				const FVector Fwd = FQuat(Dir, 2.f * PI * h / 12.f).RotateVector(Away);
				// The strip: from behind the tail to 45 m ahead, on dry, gentle land
				bool bOk = true;
				float MaxH = -BIG_NUMBER, MinH = BIG_NUMBER, Rough = 0.f, Prev = H0;
				for (float S = -600.f; S <= 4500.f && bOk; S += 300.f)
				{
					const float H = HeightAt(Walk(Dir, Fwd, S));
					bOk = H > 30.f && FMath::Abs(H - Prev) < 70.f;
					MaxH = FMath::Max(MaxH, H);
					MinH = FMath::Min(MinH, H);
					Rough += FMath::Abs(H - Prev);
					Prev = H;
				}
				if (!bOk || MaxH - MinH > 260.f) continue;
				// Prefer taking off away from the villa (h = 0), then across it
				const float Score = Ring / 100.f + Rough * 0.05f + (MaxH - MinH) * 0.02f + FMath::Min(h, 12 - h) * 4.f;
				if (Score >= BestScore) continue;
				// Nothing in the way (low walls and hedges too): sweep a slab the width of the wings,
				// from 25 cm to 3.6 m above the strip (the terrain itself is ignored)
				const FVector Side = FVector::CrossProduct(Dir, Fwd);
				for (float S = -600.f; S < 4500.f && bOk; S += 400.f)
				{
					const FVector D0 = Walk(Dir, Fwd, S), D1 = Walk(Dir, Fwd, S + 400.f);
					const float Hs = FMath::Min(HeightAt(D0), HeightAt(D1));
					const FVector A = Center + D0 * (Radius + Hs + 192.f), B = Center + D1 * (Radius + Hs + 192.f);
					const FQuat Q = FRotationMatrix::MakeFromXY(B - A, Side).ToQuat();
					bOk = !World->SweepTestByChannel(A, B, Q, ECC_Visibility, FCollisionShape::MakeBox(FVector(20.f, APlanetPlane::HalfSpan + 40.f, 167.f)), Params);
				}
				if (!bOk) continue;
				BestScore = Score;
				BestDir = Dir;
				BestFwd = Fwd;
			}
		}
	}
	if (BestDir.IsZero())
	{
		UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no clear spot for the plane"));
		return;
	}

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags |= RF_Transient;
	const FVector Ground = Center + BestDir * (Radius + HeightAt(BestDir));
	Plane = World->SpawnActor<APlanetPlane>(APlanetPlane::StaticClass(), FTransform(Ground), SP);
	if (Plane)
	{
		Plane->Init(this, Ground, BestFwd);
		const FVector Away = FVector::VectorPlaneProject(BestDir - Home, BestDir).GetSafeNormal();
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: plane parked %.0f m from the villa at lat %.2f lon %.2f, nose %.0f deg off 'away from the house'"),
			FVector::Dist(Ground, GetHomeLocation()) / 100.f, FMath::RadiansToDegrees(FMath::Asin(BestDir.Z)), FMath::RadiansToDegrees(FMath::Atan2(BestDir.Y, BestDir.X)),
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Away | BestFwd, -1.f, 1.f))));
	}
}
