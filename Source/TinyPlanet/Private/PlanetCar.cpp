#include "PlanetCar.h"
#include "PlanetWorld.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetMeshShapes.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace PlanetCarDetail
{
	constexpr float HalfLength = 218.f, HalfWidth = 92.f, HalfHeight = 62.f;
	constexpr float WheelBase = 270.f;     // front to rear axle
	constexpr float WheelRadius = 34.f;
	constexpr float MaxForward = 1700.f;   // cm/s (~61 km/h)
	constexpr float MaxBoost = 2600.f;     // ~94 km/h with Shift
	constexpr float MaxReverse = 600.f;
	constexpr float Accel = 900.f, BoostAccel = 1300.f, Brake = 2400.f, Coast = 350.f;
}

APlanetCar::APlanetCar()
{
	using namespace PlanetCarDetail;
	PrimaryActorTick.bCanEverTick = true;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->InitBoxExtent(FVector(HalfLength, HalfWidth, HalfHeight));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);   // don't pull the chase camera in
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Box);
	Body->SetRelativeLocation(FVector(0.f, 0.f, -RideHeight));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	for (int32 i = 0; i < 4; ++i)
	{
		USceneComponent* Pivot = CreateDefaultSubobject<USceneComponent>(*FString::Printf(TEXT("WheelPivot%d"), i));
		Pivot->SetupAttachment(Box);
		Pivot->SetRelativeLocation(WheelOffset(i) - FVector(0.f, 0.f, RideHeight));
		UStaticMeshComponent* W = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Wheel%d"), i));
		W->SetupAttachment(Pivot);
		W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WheelPivots.Add(Pivot);
		Wheels.Add(W);
	}

	SteeringWheel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SteeringWheel"));
	SteeringWheel->SetupAttachment(Box);
	SteeringWheel->SetRelativeLocation(FVector(14.f, -40.f, 101.f - RideHeight));
	SteeringWheel->SetRelativeRotation(FRotator(-24.f, 0.f, 0.f));
	SteeringWheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SteeringWheel->SetCastShadow(false);

	for (int32 i = 0; i < 2; ++i)
	{
		USpotLightComponent* L = CreateDefaultSubobject<USpotLightComponent>(*FString::Printf(TEXT("Headlight%d"), i));
		L->SetupAttachment(Box);
		L->SetRelativeLocation(FVector(214.f, i == 0 ? -66.f : 66.f, 67.f - RideHeight));
		L->SetRelativeRotation(FRotator(-7.f, 0.f, 0.f));
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetIntensity(5000.f);
		L->SetLightColor(FLinearColor(1.f, 0.93f, 0.8f));
		L->SetAttenuationRadius(3500.f);
		L->SetInnerConeAngle(14.f);
		L->SetOuterConeAngle(30.f);
		L->SetCastShadows(false);
		L->SetVisibility(false);
		Headlights.Add(L);
	}
}

FVector APlanetCar::WheelOffset(int32 Index)
{
	const float X = Index < 2 ? 135.f : -135.f;
	const float Y = (Index % 2 == 0) ? -85.f : 85.f;
	return FVector(X, Y, PlanetCarDetail::WheelRadius);
}

void APlanetCar::Init(APlanetWorld* InPlanet, UStaticMesh* BodyMesh, UStaticMesh* WheelMesh, const FTransform& GroundTransform)
{
	Planet = InPlanet;
	Body->SetStaticMesh(BodyMesh);
	for (UStaticMeshComponent* W : Wheels) W->SetStaticMesh(WheelMesh);

	// Steering wheel, in its own plane (YZ, facing -X towards the driver): leather rim, three spokes, horn pad with a badge
	{
		using namespace PlanetShapes;
		FLowPolyMeshBuilder M;
		const FLinearColor Leather = B::VC(30, 30, 33), Spoke = B::VC(70, 72, 78), Badge = B::VC(200, 200, 206);
		Tube(M, Arc(FVector::ZeroVector, 18.f, FVector::YAxisVector, FVector::ZAxisVector, 0.f, 360.f, 36), 1.7f, 8, Leather);
		for (const float A : { 0.f, 180.f, 270.f })
		{
			const FVector D = FVector(0.f, FMath::Cos(FMath::DegreesToRadians(A)), FMath::Sin(FMath::DegreesToRadians(A)));
			Tube(M, { D * 4.f + FVector(1.f, 0.f, 0.f), D * 17.f }, 1.1f, 6, Spoke);
		}
		Sphere(M, FVector(-0.5f, 0.f, 0.f), FVector(2.6f, 6.5f, 5.2f), 6, 14, Leather);
		Sphere(M, FVector(-2.6f, 0.f, 0.3f), FVector(0.5f, 1.8f, 1.2f), 4, 10, Badge);
		Tube(M, { FVector(2.f, 0.f, 0.f), FVector(22.f, 0.f, 0.f) }, 2.4f, 8, Spoke);   // column into the dash
		UMaterialInterface* Mat = BodyMesh ? BodyMesh->GetMaterial(0) : nullptr;
		SteeringWheel->SetStaticMesh(M.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("SM_SteeringWheel")), Mat, false));
	}
	const FQuat Q = GroundTransform.GetRotation();
	SetActorLocationAndRotation(GroundTransform.GetLocation() + Q.GetUpVector() * RideHeight, Q, false, nullptr, ETeleportType::TeleportPhysics);
	SmoothUp = Q.GetUpVector();
	RememberStart();
}

bool APlanetCar::TraceGround(const FVector& From, const FVector& Up, FHitResult& Hit) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetCarGround), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	return GetWorld()->LineTraceSingleByChannel(Hit, From + Up * 60.f, From - Up * 450.f, ECC_Visibility, Params);
}

FVector APlanetCar::FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const
{
	const FQuat Q = GetActorQuat();
	const FVector Up = Q.GetUpVector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetCarExit), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	// Driver's door (left), passenger side, behind, in front
	const FVector Offsets[] = { { -20.f, -165.f, 0.f }, { -20.f, 165.f, 0.f }, { -330.f, 0.f, 0.f }, { 330.f, 0.f, 0.f } };
	for (const FVector& O : Offsets)
	{
		const FVector P = GetActorLocation() + Q.RotateVector(O) + Up * (CapsuleHalfHeight - RideHeight + 15.f);
		if (!GetWorld()->OverlapAnyTestByChannel(P, Q, ECC_Pawn, FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight), Params))
		{
			return P;
		}
	}
	return GetActorLocation() + Up * (PlanetCarDetail::HalfHeight + CapsuleHalfHeight + 20.f);   // on the roof
}

void APlanetCar::Tick(float DeltaSeconds)
{
	using namespace PlanetCarDetail;
	Super::Tick(DeltaSeconds);
	APlanetWorld* P = Planet.Get();
	if (!P) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	const FVector Center = P->GetPlanetCenter();
	if (SmoothUp.IsZero()) SmoothUp = GetActorUpVector();

	// ---- Speed ----
	const float In = Driver ? Throttle : 0.f;
	const float MaxFwd = bBoost ? MaxBoost : MaxForward;
	if (bHandbrake || !Driver)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Driver ? Brake * 1.2f : Brake * 0.5f);
	}
	else if (In * Speed < -1.f)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Brake);                // pressing against the motion: brake
	}
	else if (FMath::Abs(In) > 0.05f)
	{
		Speed += In * (bBoost ? BoostAccel : Accel) * Dt;
		if (Speed < -MaxReverse) Speed = -MaxReverse;
		if (Speed > MaxFwd) Speed = FMath::FInterpConstantTo(Speed, MaxFwd, Dt, Brake);
	}
	else
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Coast);
	}

	// ---- Steering (bicycle model, less lock at speed) ----
	const float St = Driver ? Steer : 0.f;
	const float MaxSteer = FMath::Lerp(32.f, 10.f, FMath::Clamp(FMath::Abs(Speed) / MaxBoost, 0.f, 1.f));
	SteerAngle = FMath::FInterpTo(SteerAngle, St * MaxSteer, Dt, 7.f);
	const float YawRate = Speed * FMath::Tan(FMath::DegreesToRadians(SteerAngle)) / WheelBase;
	FVector Fwd = FVector::VectorPlaneProject(GetActorForwardVector(), SmoothUp).GetSafeNormal();
	Fwd = FQuat(SmoothUp, YawRate * Dt).RotateVector(Fwd);

	// ---- Move, colliding with the world ----
	const FVector Start = GetActorLocation();
	const FVector Delta = Fwd * Speed * Dt;
	if (!Delta.IsNearlyZero(0.01f))
	{
		const FVector Target = Start + Delta;
		const FVector Nose = Target + Fwd * FMath::Sign(Speed) * HalfLength;
		// A bridge carries the car over the water, as long as it is up on the deck and not on the beach underneath
		float RoadTop = 0.f;
		const bool bOnRoad = P->FindRoad(Nose, 40.f, &RoadTop) && (Start - Center).Size() - P->GetRadius() - RideHeight > RoadTop - 120.f;
		if (P->IsUnderwater(Nose) && !bOnRoad)
		{
			Speed = -Speed * 0.2f;   // shoreline: no driving into the sea (roll back a little)
		}
		else
		{
			FHitResult Hit;
			SetActorLocation(Target, true, &Hit);
			if (Hit.bBlockingHit)
			{
				const bool bFloorLike = (Hit.ImpactNormal | SmoothUp) > 0.6f;
				if (bFloorLike)
				{
					SetActorLocation(Target, false);   // a kerb or slab edge: ride up onto it
				}
				else if (Hit.bStartPenetrating)
				{
					SetActorLocation(Start + Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
					Speed *= 0.5f;
				}
				else
				{
					// Bump: lose speed, slide along the obstacle (head-on bounces back a little)
					const float HeadOn = -(Fwd | FVector::VectorPlaneProject(Hit.Normal, SmoothUp).GetSafeNormal());
					Speed = HeadOn > 0.75f ? -Speed * 0.15f : Speed * 0.6f;
					const FVector Slide = FVector::VectorPlaneProject(Delta * (1.f - Hit.Time), Hit.Normal);
					FHitResult Hit2;
					SetActorLocation(GetActorLocation() + Slide, true, &Hit2);
				}
			}
		}
	}

	// ---- Follow the ground ----
	FVector Loc = GetActorLocation();
	const FVector Radial = (Loc - Center).GetSafeNormal();
	FVector GroundPoint = P->GetSurfacePoint(Radial);
	FVector GroundUp = Radial;
	FHitResult G;
	if (TraceGround(Loc, Radial, G))
	{
		GroundPoint = G.ImpactPoint;
		if ((G.ImpactNormal | Radial) > 0.5f) GroundUp = G.ImpactNormal;
	}
	SmoothUp = FMath::VInterpTo(SmoothUp, (GroundUp * 0.7f + Radial * 0.3f).GetSafeNormal(), Dt, 8.f).GetSafeNormal();
	const float HeightErr = ((GroundPoint + Radial * RideHeight) - Loc) | Radial;
	Loc += Radial * HeightErr * FMath::Clamp(Dt * 14.f, 0.f, 1.f);

	Fwd = FVector::VectorPlaneProject(Fwd, SmoothUp).GetSafeNormal();
	SetActorLocationAndRotation(Loc, FRotationMatrix::MakeFromXZ(Fwd, SmoothUp).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);

	// ---- Headlights: on while someone drives, after dusk ----
	const float Night = P->GetNightAmount();
	for (USpotLightComponent* L : Headlights)
	{
		const bool bOn = Driver && Night > 0.25f;
		L->SetVisibility(bOn);
		if (bOn) L->SetIntensity(5000.f * Night);
	}

	// ---- Wheels ----
	WheelSpin = FMath::Fmod(WheelSpin + FMath::RadiansToDegrees(Speed * Dt / WheelRadius), 360.f);
	if (SteeringWheel) SteeringWheel->SetRelativeRotation(FRotator(-24.f, 0.f, SteerAngle * 8.5f));
	for (int32 i = 0; i < 4; ++i)
	{
		WheelPivots[i]->SetRelativeRotation(FRotator(0.f, i < 2 ? SteerAngle : 0.f, 0.f));
		Wheels[i]->SetRelativeRotation(FRotator(-WheelSpin, 0.f, 0.f));
	}
}
