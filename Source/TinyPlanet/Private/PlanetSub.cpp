#include "PlanetSub.h"
#include "PlanetWorld.h"
#include "PlanetBoat.h"
#include "SmoothMesh.h"
#include "ProceduralMeshComponent.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetSubDetail
{
	using namespace SmoothMesh;

	constexpr float MaxForward = 800.f;    // cm/s (~29 km/h)
	constexpr float MaxBoost = 1150.f;     // ~41 km/h (Shift)
	constexpr float MaxReverse = 300.f;
	constexpr float Accel = 420.f, BoostAccel = 620.f, Drag = 240.f, ReverseThrust = 700.f;
	constexpr float TurnRate = 42.f;       // deg/s at full rudder
	constexpr float DiveRate = 230.f;      // cm/s up / down at full Space / Ctrl
	constexpr float NoseX = 125.f;         // front of the glass bubble

	enum EM : uint8 { Yellow, Dark, Steel, Glass, Black, Porthole, Lens, Red, NumMats };
}

APlanetSub::APlanetSub()
{
	using namespace PlanetSubDetail;
	PrimaryActorTick.bCanEverTick = true;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->InitBoxExtent(FVector(HalfLength, HalfWidth, HalfHeight));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;

	Hull = CreateDefaultSubobject<USceneComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Box);

	PropPivot = CreateDefaultSubobject<USceneComponent>(TEXT("PropPivot"));
	PropPivot->SetupAttachment(Hull);
	PropPivot->SetRelativeLocation(FVector(-188.f, 0.f, 0.f));

	RudderPivot = CreateDefaultSubobject<USceneComponent>(TEXT("RudderPivot"));
	RudderPivot->SetupAttachment(Hull);
	RudderPivot->SetRelativeLocation(FVector(-160.f, 0.f, 0.f));

	for (int32 i = 0; i < 2; ++i)
	{
		USpotLightComponent* L = CreateDefaultSubobject<USpotLightComponent>(*FString::Printf(TEXT("Headlight%d"), i));
		L->SetupAttachment(Hull);
		L->SetRelativeLocation(FVector(96.f, i == 0 ? -50.f : 50.f, -46.f));
		L->SetRelativeRotation(FRotator(-12.f, i == 0 ? -6.f : 6.f, 0.f));
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetIntensity(1800.f);
		L->SetLightColor(FLinearColor(0.85f, 0.95f, 1.f));
		L->SetAttenuationRadius(3200.f);
		L->SetInnerConeAngle(10.f);
		L->SetOuterConeAngle(26.f);
		L->SetCastShadows(false);
		L->SetVisibility(false);
		Headlights.Add(L);
	}
	CabinLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("CabinLight"));
	CabinLight->SetupAttachment(Hull);
	CabinLight->SetRelativeLocation(FVector(60.f, 0.f, 40.f));
	CabinLight->SetIntensityUnits(ELightUnits::Lumens);
	CabinLight->SetIntensity(60.f);
	CabinLight->SetAttenuationRadius(200.f);
	CabinLight->SetLightColor(FLinearColor(1.f, 0.85f, 0.6f));
	CabinLight->SetCastShadows(false);
	CabinLight->SetVisibility(false);
}

USceneComponent* APlanetSub::GetSeatParent() const
{
	return Hull;
}

void APlanetSub::Init(APlanetWorld* InPlanet, const FVector& WaterPoint, const FVector& Forward)
{
	Planet = InPlanet;
	const FVector Center = InPlanet->GetPlanetCenter();
	const FVector Up = (WaterPoint - Center).GetSafeNormal();
	Heading = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	SetActorLocationAndRotation(Center + Up * (InPlanet->GetRadius() + SurfaceZ), FRotationMatrix::MakeFromXZ(Heading, Up).ToQuat(),
		false, nullptr, ETeleportType::TeleportPhysics);
	Clock = FMath::FRand() * 10.f;
	BuildMeshes();
	RememberStart();
}

void APlanetSub::OnPlaced()
{
	Heading = GetActorForwardVector();
	VSpeed = SteerAngle = Bank = Pitch = 0.f;
	if (const APlanetWorld* P = Planet.Get())
	{
		// put back on the surface
		const FVector Up = (GetActorLocation() - P->GetPlanetCenter()).GetSafeNormal();
		SetActorLocation(P->GetPlanetCenter() + Up * (P->GetRadius() + SurfaceZ), false, nullptr, ETeleportType::TeleportPhysics);
		Depth = 0.f;
	}
}

void APlanetSub::BuildMeshes()
{
	using namespace PlanetSubDetail;
	TArray<FB> HullB, PropB, RudderB;
	for (TArray<FB>* A : { &HullB, &PropB, &RudderB }) A->SetNum(NumMats);

	// ---- Body: a plump yellow cigar, closed by a bulkhead where the glass bubble starts ----
	Loft(HullB[Yellow], {
		KF(-176.f, 0.f, 0.f, 0.f, 0.f),
		KF(-172.f, 0.f, 9.f, 9.f, 9.f),
		KF(-150.f, 0.f, 24.f, 24.f, 24.f),
		KF(-105.f, 0.f, 46.f, 48.f, 48.f),
		KF(-50.f, 0.f, 60.f, 62.f, 64.f),
		KF(-5.f, 0.f, 63.f, 64.f, 67.f),
		KF(4.f, 0.f, 62.f, 63.f, 66.f),
		KF(7.f, 0.f, 40.f, 40.f, 42.f),
		KF(8.f, 0.f, 0.f, 0.f, 0.f) }, 28, 4);
	// a dark band around the waist and the bubble's collar
	Loft(HullB[Dark], { KF(-2.f, 0.f, 63.5f, 64.5f, 67.5f), KF(6.f, 0.f, 63.5f, 64.5f, 67.5f) }, 28, 1);
	// ---- The glass bubble (the pilot sits in it) and the chin under it ----
	{
		TArray<FSKey> Ks;
		for (int32 i = 0; i <= 8; ++i)
		{
			const float a = FMath::DegreesToRadians(90.f * i / 8.f);
			const float c = FMath::Cos(a);
			Ks.Add(KF(5.f + (NoseX - 5.f) * FMath::Sin(a), 4.f, 70.f * c, 64.f * c, 66.f * c));
		}
		Loft(HullB[Glass], Ks, 28, 2);
	}
	Ellipsoid(HullB[Yellow], FVector(52.f, 0.f, -50.f), FVector(74.f, 56.f, 27.f), FRotator::ZeroRotator, 24, 10);
	RoundBox(HullB[Dark], FVector(20.f, 0.f, -27.f), FVector(10.f, 16.f, 7.f), 3.f);   // the seat
	// ---- Lamps on the chin ----
	for (const float S : { -1.f, 1.f })
	{
		Capsule(HullB[Steel], FVector(78.f, S * 50.f, -46.f), FVector(96.f, S * 50.f, -46.f), 8.f, 8.5f, 14);
		Ellipsoid(HullB[Lens], FVector(97.f, S * 50.f, -46.f), FVector(1.5f, 7.f, 7.f), FRotator::ZeroRotator, 14, 6);
	}
	// ---- Conning tower with a hatch, a little mast and handrails ----
	Loft(HullB[Yellow], { KR(-48.f, 0.f, 50.f, 30.f), KR(-48.f, 0.f, 76.f, 28.f), KR(-48.f, 0.f, 82.f, 25.f), KR(-48.f, 0.f, 83.f, 0.f) }, 24, 2);
	Torus(HullB[Dark], FVector(-48.f, 0.f, 82.f), FVector::ForwardVector, FVector::RightVector, 22.f, 2.5f, 24, 6);
	Ellipsoid(HullB[Steel], FVector(-48.f, 0.f, 84.f), FVector(20.f, 20.f, 3.f), FRotator::ZeroRotator, 20, 6);
	Capsule(HullB[Steel], FVector(-62.f, 0.f, 80.f), FVector(-62.f, 0.f, 118.f), 1.6f, 1.2f, 8);
	Ellipsoid(HullB[Red], FVector(-62.f, 0.f, 120.f), FVector(2.6f, 2.6f, 2.6f), FRotator::ZeroRotator, 10, 5);
	for (const float S : { -1.f, 1.f })
	{
		TArray<FVector> Rail = { FVector(-120.f, S * 34.f, 52.f), FVector(-112.f, S * 36.f, 62.f), FVector(-80.f, S * 40.f, 66.f), FVector(-20.f, S * 42.f, 70.f), FVector(-8.f, S * 42.f, 62.f) };
		Tube(HullB[Steel], Rail, FillV(Rail.Num(), FVector(0.f, 0.f, 1.f)), Fill(Rail.Num(), 0.9f), Fill(Rail.Num(), 0.9f), 2.f, 6);
	}
	// ---- Portholes ----
	for (const float S : { -1.f, 1.f })
	{
		for (const float X : { -95.f, -60.f })
		{
			const float R = X < -80.f ? 54.f : 62.f;
			const FVector C(X, S * (R - 1.f), 8.f);
			Torus(HullB[Steel], C, FVector::ForwardVector, FVector::UpVector, 9.f, 1.8f, 20, 6);
			Ellipsoid(HullB[Porthole], C - FVector(0.f, S * 1.f, 0.f), FVector(8.f, 2.f, 8.f), FRotator::ZeroRotator, 14, 6);
		}
	}
	// ---- Side thruster pods ----
	for (const float S : { -1.f, 1.f })
	{
		Capsule(HullB[Dark], FVector(-90.f, S * 70.f, -28.f), FVector(-20.f, S * 70.f, -28.f), 13.f, 13.f, 16);
		Torus(HullB[Steel], FVector(-92.f, S * 70.f, -28.f), FVector::RightVector, FVector::UpVector, 11.f, 2.f, 20, 6);
		Capsule(HullB[Yellow], FVector(-55.f, S * 56.f, -26.f), FVector(-55.f, S * 70.f, -28.f), 5.f, 5.f, 8);
	}
	// ---- Tail: stabilisers and the ducted propeller ----
	for (const float S : { -1.f, 1.f })
	{
		RoundBox(HullB[Dark], FVector(-150.f, S * 40.f, 0.f), FVector(16.f, 26.f, 2.f), 1.5f, FRotator(0.f, S * 8.f, 0.f));
	}
	Torus(HullB[Dark], FVector(-188.f, 0.f, 0.f), FVector::RightVector, FVector::UpVector, 30.f, 3.5f, 32, 8);
	for (int32 k = 0; k < 4; ++k)
	{
		const FRotator Roll(0.f, 0.f, 45.f + 90.f * k);
		Capsule(HullB[Steel], FVector(-188.f, 0.f, 0.f) + Roll.RotateVector(FVector(0.f, 0.f, 8.f)), FVector(-188.f, 0.f, 0.f) + Roll.RotateVector(FVector(0.f, 0.f, 28.f)), 1.f, 1.f, 6);
	}
	Capsule(HullB[Steel], FVector(-176.f, 0.f, 0.f), FVector(-190.f, 0.f, 0.f), 5.f, 4.f, 12);
	// rudder (turns with the steering), top and bottom
	RoundBox(RudderB[Dark], FVector(-10.f, 0.f, 36.f), FVector(12.f, 1.5f, 13.f), 1.2f);
	RoundBox(RudderB[Dark], FVector(-10.f, 0.f, -36.f), FVector(12.f, 1.5f, 13.f), 1.2f);
	// propeller (spins around X)
	for (int32 b = 0; b < 4; ++b)
	{
		const FRotator Roll(0.f, 0.f, 90.f * b);
		const FQuat Q = Roll.Quaternion() * FRotator(0.f, 30.f, 0.f).Quaternion();
		Ellipsoid(PropB[Steel], Roll.RotateVector(FVector(0.f, 0.f, 15.f)), FVector(1.2f, 6.f, 12.f), Q.Rotator(), 12, 6);
	}

	TArray<UMaterialInterface*> Mats;
	Mats.SetNum(NumMats);
	Mats[Yellow]   = MakeMat(FLinearColor(0.85f, 0.55f, 0.03f), 0.35f, 0.f);
	Mats[Dark]     = MakeMat(FLinearColor(0.05f, 0.07f, 0.09f), 0.45f, 0.2f);
	Mats[Steel]    = MakeMat(FLinearColor(0.7f, 0.7f, 0.72f), 0.25f, 1.f);
	Mats[Glass]    = MakeMat(FLinearColor(0.35f, 0.6f, 0.65f), 0.05f, 0.f, FLinearColor::Black, 0.22f);
	Mats[Black]    = MakeMat(FLinearColor(0.02f, 0.02f, 0.022f), 0.4f, 0.f);
	Mats[Porthole] = MakeMat(FLinearColor(0.04f, 0.1f, 0.12f), 0.05f, 0.f, FLinearColor(0.f, 0.f, 0.f));
	Mats[Lens]     = MakeMat(FLinearColor(0.9f, 0.95f, 1.f), 0.1f, 0.f, FLinearColor(0.2f, 0.22f, 0.25f));
	Mats[Red]      = MakeMat(FLinearColor(0.6f, 0.02f, 0.02f), 0.2f, 0.f, FLinearColor(3.f, 0.1f, 0.05f));
	LampMID = Cast<UMaterialInstanceDynamic>(Mats[Lens]);
	const uint32 NoShadow = (1u << Glass) | (1u << Lens) | (1u << Red);
	AddMeshParts(HullB, Mats, Hull, NoShadow);
	AddMeshParts(PropB, Mats, PropPivot, NoShadow);
	AddMeshParts(RudderB, Mats, RudderPivot, NoShadow);
}

float APlanetSub::LowestR(const FVector& WorldPos) const
{
	const APlanetWorld* P = Planet.Get();
	if (!P) return 0.f;
	return P->GetRadius() + P->GetGroundHeight(WorldPos) + FloorGap + HalfHeight;
}

FVector APlanetSub::FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const
{
	const APlanetWorld* P = Planet.Get();
	const FVector Loc = GetActorLocation();
	const FQuat Q = GetActorQuat();
	const FVector Center = P ? P->GetPlanetCenter() : Loc - Q.GetUpVector() * 15000.f;
	const float SeaR = P ? P->GetRadius() : 15000.f;
	const FVector Up = (Loc - Center).GetSafeNormal();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetSubExit), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	const FCollisionShape Cap = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);

	if (Depth < 40.f)
	{
		// Surfaced: step onto the dock or the shore if there is one close by
		const FVector F = Q.GetForwardVector(), R = Q.GetRightVector();
		const FVector Dirs[] = { R, -R, F, -F, (R + F).GetSafeNormal(), (R - F).GetSafeNormal(), (-R + F).GetSafeNormal(), (-R - F).GetSafeNormal() };
		for (const float Dist : { 150.f, 220.f, 320.f, 450.f, 600.f })
		{
			for (const FVector& D : Dirs)
			{
				const float Along = FMath::Abs(FVector::DotProduct(D, F));
				const FVector C = Loc + D * (Dist + Along * (HalfLength - HalfWidth));
				const FVector CUp = (C - Center).GetSafeNormal();
				FHitResult Hit;
				if (GetWorld()->LineTraceSingleByChannel(Hit, C + CUp * 400.f, C - CUp * 500.f, ECC_Visibility, Params)
					&& (Hit.ImpactPoint - Center).Size() > SeaR + 20.f && FVector::DotProduct(Hit.ImpactNormal, CUp) > 0.7f)
				{
					const FVector Spot = Hit.ImpactPoint + CUp * (CapsuleHalfHeight + 5.f);
					if (!GetWorld()->OverlapAnyTestByChannel(Spot, FQuat::Identity, ECC_Pawn, Cap, Params)) return Spot;
				}
			}
		}
		// open water: climb out of the hatch onto the deck
		return Loc + Up * (HalfHeight + CapsuleHalfHeight + 18.f) - Q.GetForwardVector() * 48.f;
	}
	// Under water: let go and float up to the surface above it
	const float TopR = (Loc - Center).Size() + HalfHeight + CapsuleHalfHeight + 20.f;
	return Center + Up * FMath::Max(SeaR + 30.f, TopR);
}

FString APlanetSub::GetStatusLine(bool bSprinting) const
{
	const APlanetWorld* P = Planet.Get();
	const float Below = P ? FMath::Max(-P->GetGroundHeight(GetActorLocation()) - (Depth - SurfaceZ) - HalfHeight, 0.f) : 0.f;
	return FString::Printf(TEXT("%s%s · 速度 %.0f km/h · 深度 %.1f m · 离海底 %.1f m"), Depth < 5.f ? TEXT("潜水艇（浮在水面）") : TEXT("潜航中"),
		bSprinting ? TEXT(" +全速") : TEXT(""), GetSpeedKmh(), Depth * 0.01f, Below * 0.01f);
}

void APlanetSub::Tick(float DeltaSeconds)
{
	using namespace PlanetSubDetail;
	Super::Tick(DeltaSeconds);
	TickEngineSound(DeltaSeconds, TEXT("BoatMotor"), MaxBoost * 1.6f, Depth > 30.f ? 0.25f : 0.4f);
	APlanetWorld* P = Planet.Get();
	if (!P) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	Clock += Dt;
	const FVector Center = P->GetPlanetCenter();
	const float SurfR = P->GetRadius() + SurfaceZ;
	FVector Loc = GetActorLocation();
	FVector Up = (Loc - Center).GetSafeNormal();
	if (Heading.IsZero()) Heading = GetActorForwardVector();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();

	// ---- Throttle ----
	const float In = Driver ? Throttle : 0.f;
	const float MaxFwd = bBoost ? MaxBoost : MaxForward;
	if (!Driver)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Drag);
	}
	else if (In * Speed < -1.f)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, ReverseThrust);
	}
	else if (FMath::Abs(In) > 0.05f)
	{
		Speed += In * (bBoost ? BoostAccel : Accel) * Dt;
		if (Speed < -MaxReverse) Speed = -MaxReverse;
		if (Speed > MaxFwd) Speed = FMath::FInterpConstantTo(Speed, MaxFwd, Dt, ReverseThrust);
	}
	else
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Drag);
	}

	// ---- Steering: rudder plus the side thrusters, so it turns even when slow ----
	const float St = Driver ? Steer : 0.f;
	SteerAngle = FMath::FInterpTo(SteerAngle, St * 30.f, Dt, 5.f);
	float Way = FMath::Clamp(Speed / 400.f, -0.7f, 1.f);
	if (Driver && FMath::Abs(Way) < 0.45f) Way = FMath::Abs(Throttle) > 0.05f ? 0.45f * FMath::Sign(Throttle) : 0.45f;
	const float YawRate = TurnRate * (SteerAngle / 30.f) * Way;
	Heading = FQuat(Up, FMath::DegreesToRadians(YawRate) * Dt).RotateVector(Heading);

	// ---- Dive and rise (left alone, it drifts back up to the surface) ----
	const float L = Driver ? Lift : 0.f;
	VSpeed = FMath::FInterpTo(VSpeed, Driver ? L * DiveRate : 60.f, Dt, 1.6f);
	float R = (Loc - Center).Size() + VSpeed * Dt;

	// ---- Move: never into water too shallow to float in; rises over a sea floor coming up ----
	const FVector Delta = Heading * Speed * Dt;
	FVector Dir = Up;
	if (!Delta.IsNearlyZero(0.01f))
	{
		const FVector Lead = Heading * FMath::Sign(Speed);
		const FVector Side = FVector::CrossProduct(Up, Heading);
		const FVector Target = Loc + Delta;
		const bool bShallow = LowestR(Target + Lead * (HalfLength + 25.f)) > SurfR
			|| LowestR(Target + Lead * HalfLength * 0.5f + Side * HalfWidth) > SurfR
			|| LowestR(Target + Lead * HalfLength * 0.5f - Side * HalfWidth) > SurfR;
		if (bShallow) Speed = -Speed * 0.25f;   // touched the sand: back off
		else Dir = (Target - Center).GetSafeNormal();
	}
	const FVector At = Center + Dir * R;
	const FVector Nose = At + Heading * FMath::Sign(Speed == 0.f ? 1.f : Speed) * (HalfLength + 25.f);
	const float Low = FMath::Max(LowestR(At), FMath::Min(LowestR(Nose), SurfR));
	if (R < Low) { R = Low; VSpeed = FMath::Max(VSpeed, 0.f); }
	if (R > SurfR) { R = SurfR; VSpeed = FMath::Min(VSpeed, 0.f); }
	{
		const FVector NewLoc = Center + Dir * R;
		FHitResult Hit;
		SetActorLocation(NewLoc, true, &Hit);
		if (Hit.bBlockingHit)
		{
			const FVector N = Hit.ImpactNormal;
			if ((N | Up) > 0.6f || (N | Up) < -0.6f)
			{
				SetActorLocation(NewLoc, false);   // the sea floor under it / the surface: the depth limits handle those
			}
			else if (Hit.bStartPenetrating)
			{
				SetActorLocation(Loc + Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
				Speed *= 0.5f;
			}
			else
			{
				const FVector HN = FVector::VectorPlaneProject(N, Up).GetSafeNormal();
				Speed = -(Heading | HN) > 0.7f ? -Speed * 0.2f : Speed * 0.6f;
				FHitResult Hit2;
				SetActorLocation(GetActorLocation() + FVector::VectorPlaneProject((NewLoc - Loc) * (1.f - Hit.Time), HN), true, &Hit2);
			}
		}
	}
	Loc = GetActorLocation();
	Up = (Loc - Center).GetSafeNormal();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();
	SetActorRotation(FRotationMatrix::MakeFromXZ(Heading, Up).ToQuat(), ETeleportType::TeleportPhysics);
	Depth = FMath::Max(SurfR - (Loc - Center).Size(), 0.f);

	// ---- Nose up / down with the climb, bank into turns, bob at the surface ----
	const float SpeedN = FMath::Clamp(Speed / MaxForward, -0.5f, 1.4f);
	Pitch = FMath::FInterpTo(Pitch, FMath::Clamp(VSpeed / DiveRate, -1.f, 1.f) * 11.f, Dt, 2.f);
	Bank = FMath::FInterpTo(Bank, (SteerAngle / 30.f) * 6.f * FMath::Clamp(SpeedN, 0.f, 1.f), Dt, 2.5f);
	const float Surf = 1.f - FMath::Clamp(Depth / 60.f, 0.f, 1.f);
	const float Bob = (2.f * FMath::Sin(Clock * 1.3f) + 0.8f * FMath::Sin(Clock * 2.1f + 1.f)) * Surf;
	Hull->SetRelativeLocationAndRotation(FVector(0.f, 0.f, Bob), FRotator(Pitch + 1.2f * FMath::Sin(Clock * 1.0f) * Surf, 0.f, Bank + 1.5f * FMath::Sin(Clock * 0.8f) * Surf));

	// ---- Rudder and propeller ----
	RudderPivot->SetRelativeRotation(FRotator(0.f, -SteerAngle, 0.f));
	const float Rps = Driver ? (2.f + 14.f * FMath::Abs(In)) : 0.f;
	PropSpin = FMath::Fmod(PropSpin + Rps * 360.f * Dt * (In < 0.f ? -1.f : 1.f), 360.f);
	PropPivot->SetRelativeRotation(FRotator(0.f, 0.f, PropSpin));

	// ---- Lights: in the deep and at night ----
	const float Night = P->GetNightAmount();
	const float Gloom = FMath::Max(Night, FMath::Clamp((Depth - 60.f) / 300.f, 0.f, 1.f));
	const bool bOn = Driver && Gloom > 0.2f;
	for (USpotLightComponent* H : Headlights)
	{
		H->SetVisibility(bOn);
		if (bOn) H->SetIntensity(1800.f * Gloom);
	}
	CabinLight->SetVisibility(Driver && Gloom > 0.2f);
	if (LampMID) LampMID->SetVectorParameterValue(TEXT("Emissive"), bOn ? FLinearColor(5.f, 5.5f, 6.f) : FLinearColor(0.2f, 0.22f, 0.25f));
}

// ------------------------------------------------------------------------------------------

void APlanetWorld::SpawnSub()
{
	UWorld* W = GetWorld();
	if (!W || !W->IsGameWorld() || !bHasDock || Submarine) return;
	const FVector Center = GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetSubSpot), false, this);
	Params.AddIgnoredComponent(TerrainMesh.Get());
	if (Boat) Params.AddIgnoredActor(Boat.Get());
	const FCollisionShape Shape = FCollisionShape::MakeBox(FVector(APlanetSub::HalfLength + 30.f, APlanetSub::HalfWidth + 30.f, APlanetSub::HalfHeight));
	const float Need = APlanetSub::MinDepth + 25.f;

	auto TryAt = [&](float S, float L) -> bool
	{
		const FVector Up = DockDir(S, L);
		const float A = S / Radius;
		const FVector Fwd = FVector::VectorPlaneProject((DockT * FMath::Cos(A) - HomeDir * FMath::Sin(A)).GetSafeNormal(), Up).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(Up, Fwd);
		for (const float dS : { -1.f, -0.5f, 0.f, 0.5f, 1.f })
		{
			for (const float dL : { -1.f, 0.f, 1.f })
			{
				const FVector D = (Up * Radius + Fwd * dS * (APlanetSub::HalfLength + 30.f) + Side * dL * (APlanetSub::HalfWidth + 20.f)).GetSafeNormal();
				if (-HeightAt(D) < Need) return false;
			}
		}
		const FVector Spot = Center + Up * (Radius + APlanetSub::SurfaceZ);
		const FQuat Q = FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat();
		if (W->OverlapAnyTestByChannel(Spot, Q, ECC_Visibility, Shape, Params)) return false;

		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SP.ObjectFlags |= RF_Transient;
		Submarine = W->SpawnActor<APlanetSub>(APlanetSub::StaticClass(), FTransform(Q, Spot), SP);
		if (Submarine)
		{
			Submarine->Init(this, Center + Up * Radius, Fwd);
			UE_LOG(LogTemp, Log, TEXT("TinyPlanet: submarine moored at dock S %.0f L %.0f (boat at S %.0f L %.0f)"), S, L, BoatS, BoatLat);
		}
		return true;
	};
	// Across the dock from the boat, as close to the shore as the water allows; then further out
	for (const float LMul : { -1.f, -1.6f, -2.4f })
	{
		for (float S = BoatS - 200.f; S <= BoatS + 2500.f; S += 100.f)
		{
			if (TryAt(S, BoatLat * LMul)) return;
		}
	}
	for (float S = DockS1 + 500.f; S <= DockS1 + 4000.f; S += 150.f)
	{
		if (TryAt(S, 0.f)) return;
	}
	UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no water deep enough for the submarine by the dock"));
}
