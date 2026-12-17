#include "PlanetBike.h"
#include "PlanetWorld.h"
#include "PlanetCar.h"
#include "SmoothMesh.h"
#include "ProceduralMeshComponent.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetBikeDetail
{
	using namespace SmoothMesh;

	constexpr float MaxForward = 650.f;    // cm/s (~23 km/h)
	constexpr float MaxBoost = 950.f;      // ~34 km/h standing on the pedals (Shift)
	constexpr float MaxReverse = 130.f;    // walking it backwards
	constexpr float Accel = 260.f, BoostAccel = 420.f, Brake = 950.f, Coast = 85.f;
	constexpr float AxleX = 53.f;          // front / rear axle from the bottom bracket
	constexpr float BBZ = 28.f;            // bottom bracket height
	constexpr float CrankLen = 17.f;
	constexpr float ForkX = 50.f;          // steering axis (vertical) from the bottom bracket
	constexpr float StandLean = -9.f;      // parked: leaning left onto the stand

	enum EM : uint8 { Paint, Cream, Tire, Steel, Leather, Wicker, WickerDark, Black, Lens, Reflector, NumMats };

	/** A spoked wheel in the XZ plane around the origin (axle along Y). */
	void Wheel(TArray<FB>& Bs, float Hub)
	{
		const FVector X = FVector::ForwardVector, Z = FVector::UpVector;
		Torus(Bs[Tire], FVector::ZeroVector, X, Z, 30.5f, 2.7f, 48, 10);
		Torus(Bs[Steel], FVector::ZeroVector, X, Z, 27.6f, 1.3f, 48, 6);
		Capsule(Bs[Steel], FVector(0.f, -Hub, 0.f), FVector(0.f, Hub, 0.f), 2.2f, 2.2f, 10);
		for (int32 s = 0; s < 18; ++s)
		{
			const float a = 2.f * PI * s / 18.f;
			const float Side = (s % 2 == 0) ? Hub * 0.8f : -Hub * 0.8f;
			const FVector Rim = X * 27.f * FMath::Cos(a) + Z * 27.f * FMath::Sin(a);
			Capsule(Bs[Steel], FVector(0.f, Side, 0.f), Rim, 0.32f, 0.32f, 4);
		}
		// reflector clipped to two spokes
		RoundBox(Bs[Reflector], FVector(0.f, 0.f, 17.f), FVector(1.2f, 0.6f, 3.2f), 0.5f);
	}
}

APlanetBike::APlanetBike()
{
	using namespace PlanetBikeDetail;
	PrimaryActorTick.bCanEverTick = true;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->InitBoxExtent(FVector(HalfLength, HalfWidth, HalfHeight));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;

	Frame = CreateDefaultSubobject<USceneComponent>(TEXT("Frame"));
	Frame->SetupAttachment(Box);
	Frame->SetRelativeLocation(FVector(0.f, 0.f, -RideHeight));

	Fork = CreateDefaultSubobject<USceneComponent>(TEXT("Fork"));
	Fork->SetupAttachment(Frame);
	Fork->SetRelativeLocation(FVector(ForkX, 0.f, 0.f));

	FrontWheel = CreateDefaultSubobject<USceneComponent>(TEXT("FrontWheel"));
	FrontWheel->SetupAttachment(Fork);
	FrontWheel->SetRelativeLocation(FVector(AxleX - ForkX, 0.f, WheelRadius));

	RearWheel = CreateDefaultSubobject<USceneComponent>(TEXT("RearWheel"));
	RearWheel->SetupAttachment(Frame);
	RearWheel->SetRelativeLocation(FVector(-AxleX, 0.f, WheelRadius));

	Crank = CreateDefaultSubobject<USceneComponent>(TEXT("Crank"));
	Crank->SetupAttachment(Frame);
	Crank->SetRelativeLocation(FVector(0.f, 0.f, BBZ));

	Stand = CreateDefaultSubobject<USceneComponent>(TEXT("Stand"));
	Stand->SetupAttachment(Frame);
	Stand->SetRelativeLocation(FVector(-14.f, -6.f, BBZ - 2.f));

	Lamp = CreateDefaultSubobject<USpotLightComponent>(TEXT("Lamp"));
	Lamp->SetupAttachment(Fork);
	Lamp->SetRelativeLocation(FVector(12.f, 0.f, 70.f));
	Lamp->SetRelativeRotation(FRotator(-6.f, 0.f, 0.f));
	Lamp->SetIntensityUnits(ELightUnits::Lumens);
	Lamp->SetIntensity(800.f);
	Lamp->SetLightColor(FLinearColor(1.f, 0.92f, 0.78f));
	Lamp->SetAttenuationRadius(2200.f);
	Lamp->SetInnerConeAngle(12.f);
	Lamp->SetOuterConeAngle(28.f);
	Lamp->SetCastShadows(false);
	Lamp->SetVisibility(false);
}

USceneComponent* APlanetBike::GetSeatParent() const
{
	return Frame;
}

void APlanetBike::Init(APlanetWorld* InPlanet, const FVector& GroundPoint, const FVector& Forward)
{
	Planet = InPlanet;
	const FVector Up = (GroundPoint - InPlanet->GetPlanetCenter()).GetSafeNormal();
	const FVector Fwd = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	SetActorLocationAndRotation(GroundPoint + Up * RideHeight, FRotationMatrix::MakeFromXZ(Fwd, Up).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);
	SmoothUp = Up;
	BuildMeshes();
	RememberStart();
}

void APlanetBike::BuildMeshes()
{
	using namespace PlanetBikeDetail;
	TArray<FB> FrameB, ForkB, FrontB, RearB, CrankB, StandB;
	for (TArray<FB>* A : { &FrameB, &ForkB, &FrontB, &RearB, &CrankB, &StandB }) A->SetNum(NumMats);

	const FVector BB(0.f, 0.f, BBZ);
	const FVector RearAxle(-AxleX, 0.f, WheelRadius);
	const FVector SeatTop(-15.f, 0.f, 80.f);
	const FVector HeadLo(ForkX - 10.f, 0.f, 60.f), HeadHi(ForkX - 7.f, 0.f, 84.f);

	// ---- Frame: a step-through town bike ----
	Capsule(FrameB[Paint], BB, SeatTop, 1.9f, 1.7f, 12);                                  // seat tube
	// curved down tube from the head tube, swooping low to the bottom bracket
	{
		TArray<FVector> Pts;
		for (int32 i = 0; i <= 10; ++i)
		{
			const float t = i / 10.f;
			const FVector P = FMath::Lerp(HeadLo + FVector(0.f, 0.f, 4.f), BB + FVector(4.f, 0.f, 3.f), t);
			Pts.Add(P - FVector(0.f, 0.f, 14.f * FMath::Sin(t * PI)));
		}
		Tube(FrameB[Paint], Pts, FillV(Pts.Num(), FVector(0.f, 1.f, 0.f)), Fill(Pts.Num(), 2.1f), Fill(Pts.Num(), 2.1f), 2.f, 10);
	}
	Capsule(FrameB[Paint], HeadLo, HeadHi, 2.4f, 2.4f, 12);                               // head tube
	Capsule(FrameB[Paint], HeadLo + FVector(-2.f, 0.f, 12.f), SeatTop + FVector(2.f, 0.f, -26.f), 1.5f, 1.5f, 10);   // low top tube
	for (const float S : { -1.f, 1.f })
	{
		Capsule(FrameB[Paint], BB + FVector(-2.f, S * 3.f, 0.f), RearAxle + FVector(0.f, S * 6.f, 0.f), 1.2f, 1.0f, 8);    // chain stays
		Capsule(FrameB[Paint], SeatTop + FVector(-1.f, S * 2.f, -6.f), RearAxle + FVector(0.f, S * 6.f, 0.f), 1.1f, 1.0f, 8);   // seat stays
	}
	Capsule(FrameB[Steel], SeatTop, SeatTop + FVector(-1.f, 0.f, 7.f), 1.3f, 1.3f, 8);   // seat post
	// sprung leather saddle
	Ellipsoid(FrameB[Leather], FVector(-18.f, 0.f, 88.5f), FVector(9.f, 9.5f, 3.6f), FRotator::ZeroRotator, 18, 8);
	Ellipsoid(FrameB[Leather], FVector(-8.f, 0.f, 89.f), FVector(9.f, 4.2f, 2.8f), FRotator(-4.f, 0.f, 0.f), 14, 6);
	for (const float S : { -1.f, 1.f })
	{
		TArray<FVector> Coil;
		for (int32 i = 0; i <= 24; ++i)
		{
			const float a = i * 0.9f;
			Coil.Add(FVector(-22.f + 1.4f * FMath::Cos(a), S * 5.f + 1.4f * FMath::Sin(a), 81.f + i * 0.25f));
		}
		Tube(FrameB[Steel], Coil, FillV(Coil.Num(), FVector(0.f, 0.f, 1.f)), Fill(Coil.Num(), 0.35f), Fill(Coil.Num(), 0.35f), 2.f, 5);
		Capsule(FrameB[Steel], FVector(-22.f, S * 5.f, 81.f), SeatTop + FVector(0.f, 0.f, 6.f), 0.5f, 0.5f, 5);
	}
	// rear fender and rack with a red reflector
	Torus(FrameB[Cream], RearAxle, FVector::ForwardVector, FVector::UpVector, 36.5f, 3.2f, 28, 8, 15.f, 165.f);
	for (const float S : { -1.f, 1.f })
	{
		Capsule(FrameB[Steel], FVector(-28.f, S * 9.f, 70.f), FVector(-82.f, S * 9.f, 70.f), 0.8f, 0.8f, 6);
		Capsule(FrameB[Steel], FVector(-78.f, S * 9.f, 70.f), RearAxle + FVector(-1.f, S * 7.f, 0.f), 0.7f, 0.7f, 6);
		Capsule(FrameB[Steel], FVector(-30.f, S * 9.f, 70.f), SeatTop + FVector(-1.f, S * 2.f, -8.f), 0.6f, 0.6f, 6);
	}
	for (int32 i = 0; i < 4; ++i) Capsule(FrameB[Steel], FVector(-36.f - i * 13.f, -9.f, 70.f), FVector(-36.f - i * 13.f, 9.f, 70.f), 0.6f, 0.6f, 6);
	RoundBox(FrameB[Reflector], FVector(-86.f, 0.f, 62.f), FVector(0.8f, 5.f, 2.2f), 0.6f);
	// chain guard on the right, and the chainring
	RoundBox(FrameB[Cream], FVector(-24.f, 7.5f, BBZ + 2.f), FVector(34.f, 0.8f, 5.f), 0.7f, FRotator(-3.f, 0.f, 0.f));
	Torus(FrameB[Steel], BB + FVector(0.f, 5.5f, 0.f), FVector::ForwardVector, FVector::UpVector, 9.f, 0.9f, 28, 6);
	Capsule(FrameB[Steel], BB + FVector(0.f, -6.f, 0.f), BB + FVector(0.f, 6.f, 0.f), 2.4f, 2.4f, 10);   // bottom bracket shell
	// decal band on the seat tube
	Capsule(FrameB[Cream], FMath::Lerp(BB, SeatTop, 0.55f), FMath::Lerp(BB, SeatTop, 0.68f), 2.05f, 1.95f, 12);

	// ---- Fork, handlebars, basket and lamp (turn with the steering; Fork space, axis at the origin) ----
	const FVector FrontAxle(AxleX - ForkX, 0.f, WheelRadius);
	for (const float S : { -1.f, 1.f })
	{
		Capsule(ForkB[Paint], FVector(-8.f, S * 3.f, 62.f), FrontAxle + FVector(0.f, S * 6.f, 0.f), 1.5f, 1.0f, 8);   // fork blades
	}
	Torus(ForkB[Cream], FrontAxle, FVector::ForwardVector, FVector::UpVector, 36.5f, 3.2f, 28, 8, 20.f, 150.f);   // front fender
	Capsule(ForkB[Steel], FVector(-7.f, 0.f, 84.f), FVector(-6.f, 0.f, 102.f), 1.4f, 1.4f, 8);   // stem
	{
		// swept-back cruiser bar
		TArray<FVector> Bar;
		for (int32 i = 0; i <= 16; ++i)
		{
			const float t = (i / 16.f) * 2.f - 1.f;   // -1 left .. 1 right
			const float A = FMath::Abs(t);
			Bar.Add(FVector(-6.f - 13.f * A * A, t * 28.f, 102.f + 3.f * A));
		}
		Tube(ForkB[Steel], Bar, FillV(Bar.Num(), FVector(0.f, 0.f, 1.f)), Fill(Bar.Num(), 1.1f), Fill(Bar.Num(), 1.1f), 2.f, 8);
		for (const float S : { -1.f, 1.f }) Capsule(ForkB[Leather], FVector(-15.f, S * 22.f, 104.f), FVector(-21.f, S * 30.f, 105.f), 1.7f, 1.8f, 10);
	}
	// bell on the left
	Ellipsoid(ForkB[Steel], FVector(-11.f, -15.f, 106.f), FVector(2.4f, 2.4f, 1.6f), FRotator::ZeroRotator, 12, 6);
	// wicker basket on a little bracket
	{
		const FVector C(16.f, 0.f, 80.f);
		const FVector H(13.f, 17.f, 10.f);
		RoundBox(ForkB[Wicker], C - FVector(0.f, 0.f, H.Z - 1.f), FVector(H.X, H.Y, 1.f), 0.8f);
		RoundBox(ForkB[Wicker], C + FVector(H.X, 0.f, 0.f), FVector(1.f, H.Y, H.Z), 0.8f);
		RoundBox(ForkB[Wicker], C - FVector(H.X, 0.f, 0.f), FVector(1.f, H.Y, H.Z), 0.8f);
		RoundBox(ForkB[Wicker], C + FVector(0.f, H.Y, 0.f), FVector(H.X, 1.f, H.Z), 0.8f);
		RoundBox(ForkB[Wicker], C - FVector(0.f, H.Y, 0.f), FVector(H.X, 1.f, H.Z), 0.8f);
		for (const float Z : { -4.f, 2.f })
		{
			RoundBox(ForkB[WickerDark], C + FVector(0.f, 0.f, Z), FVector(H.X + 0.6f, H.Y + 0.6f, 0.9f), 0.5f);
		}
		TArray<FVector> Rim = { C + FVector(H.X, H.Y, H.Z), C + FVector(-H.X, H.Y, H.Z), C + FVector(-H.X, -H.Y, H.Z), C + FVector(H.X, -H.Y, H.Z), C + FVector(H.X, H.Y, H.Z) };
		Tube(ForkB[WickerDark], Rim, FillV(Rim.Num(), FVector(0.f, 0.f, 1.f)), Fill(Rim.Num(), 1.3f), Fill(Rim.Num(), 1.3f), 2.f, 6);
		Capsule(ForkB[Steel], FVector(-6.f, 0.f, 80.f), C - FVector(H.X, 0.f, 0.f), 0.8f, 0.8f, 6);
		Capsule(ForkB[Steel], C + FVector(H.X - 2.f, 0.f, -H.Z), FrontAxle + FVector(0.f, 0.f, 4.f), 0.6f, 0.6f, 6);
	}
	// lamp under the basket
	Capsule(ForkB[Black], FVector(4.f, 0.f, 70.f), FVector(13.f, 0.f, 70.f), 2.6f, 3.2f, 12);
	Ellipsoid(ForkB[Lens], FVector(13.5f, 0.f, 70.f), FVector(0.8f, 2.9f, 2.9f), FRotator::ZeroRotator, 12, 6);

	// ---- Wheels (spin around Y) ----
	Wheel(FrontB, 5.f);
	Wheel(RearB, 7.f);
	// rear cog
	Torus(RearB[Steel], FVector(0.f, 6.5f, 0.f), FVector::ForwardVector, FVector::UpVector, 4.f, 0.8f, 18, 5);

	// ---- Cranks and pedals (Crank space: right arm along +X, left along -X) ----
	for (const float S : { -1.f, 1.f })
	{
		const FVector End(S * CrankLen, S * 9.f, 0.f);
		Capsule(CrankB[Steel], FVector(0.f, S * 9.f, 0.f), End, 1.3f, 1.0f, 8);
		RoundBox(CrankB[Black], End + FVector(0.f, S * 5.f, 0.f), FVector(4.5f, 5.f, 1.2f), 0.6f);
		RoundBox(CrankB[Reflector], End + FVector(4.6f, S * 5.f, 0.f), FVector(0.3f, 3.f, 0.8f), 0.2f);
	}
	Capsule(CrankB[Steel], FVector(0.f, -9.f, 0.f), FVector(0.f, 9.f, 0.f), 1.f, 1.f, 8);

	// ---- Kickstand (Stand space): folds back along the chain stay when riding ----
	Capsule(StandB[Steel], FVector::ZeroVector, FVector(0.f, 0.f, -26.f), 1.1f, 0.9f, 8);
	RoundBox(StandB[Black], FVector(0.f, 0.f, -26.5f), FVector(2.4f, 1.6f, 0.6f), 0.4f);

	TArray<UMaterialInterface*> Mats;
	Mats.SetNum(NumMats);
	Mats[Paint]      = MakeMat(FLinearColor(0.55f, 0.08f, 0.06f), 0.32f, 0.2f);
	Mats[Cream]      = MakeMat(FLinearColor(0.78f, 0.72f, 0.58f), 0.4f, 0.f);
	Mats[Tire]       = MakeMat(FLinearColor(0.025f, 0.025f, 0.027f), 0.85f, 0.f);
	Mats[Steel]      = MakeMat(FLinearColor(0.72f, 0.72f, 0.74f), 0.22f, 1.f);
	Mats[Leather]    = MakeMat(FLinearColor(0.16f, 0.07f, 0.03f), 0.55f, 0.f);
	Mats[Wicker]     = MakeMat(FLinearColor(0.45f, 0.30f, 0.13f), 0.8f, 0.f);
	Mats[WickerDark] = MakeMat(FLinearColor(0.24f, 0.14f, 0.05f), 0.8f, 0.f);
	Mats[Black]      = MakeMat(FLinearColor(0.02f, 0.02f, 0.022f), 0.45f, 0.f);
	Mats[Lens]       = MakeMat(FLinearColor(0.9f, 0.88f, 0.8f), 0.1f, 0.f, FLinearColor(0.3f, 0.28f, 0.22f));
	Mats[Reflector]  = MakeMat(FLinearColor(0.6f, 0.03f, 0.02f), 0.2f, 0.f, FLinearColor(0.15f, 0.005f, 0.f));
	LampMID = Cast<UMaterialInstanceDynamic>(Mats[Lens]);
	const uint32 NoShadow = (1u << Lens) | (1u << Reflector);
	AddMeshParts(FrameB, Mats, Frame, NoShadow);
	AddMeshParts(ForkB, Mats, Fork, NoShadow);
	AddMeshParts(FrontB, Mats, FrontWheel, NoShadow);
	AddMeshParts(RearB, Mats, RearWheel, NoShadow);
	AddMeshParts(CrankB, Mats, Crank, NoShadow);
	AddMeshParts(StandB, Mats, Stand, NoShadow);
}

bool APlanetBike::GetRiderTargets(FVector& AnkleL, FVector& AnkleR, FVector& HandL, FVector& HandR, float& Lean) const
{
	using namespace PlanetBikeDetail;
	const FTransform CX = Crank->GetComponentTransform();
	const FTransform FX = Frame->GetComponentTransform();
	// The ball of the foot on the pedal: the ankle a little behind and above it (in the frame's axes)
	const FVector AnkleOff = FX.TransformVector(FVector(-6.f, 0.f, 8.f));
	AnkleR = CX.TransformPosition(FVector(CrankLen, 12.f, 0.f)) + AnkleOff;
	AnkleL = CX.TransformPosition(FVector(-CrankLen, -12.f, 0.f)) + AnkleOff;
	const FTransform KX = Fork->GetComponentTransform();
	HandL = KX.TransformPosition(FVector(-18.f, -26.f, 107.f));
	HandR = KX.TransformPosition(FVector(-18.f, 26.f, 107.f));
	Lean = -18.f - 6.f * (bBoost ? 1.f : 0.f);
	return true;
}

FVector APlanetBike::FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const
{
	const FQuat Q = GetActorQuat();
	const FVector Up = Q.GetUpVector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetBikeExit), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	// Step off to the left (the stand side), the right, behind, in front
	const FVector Offsets[] = { { -10.f, -85.f, 0.f }, { -10.f, 85.f, 0.f }, { -150.f, 0.f, 0.f }, { 150.f, 0.f, 0.f } };
	for (const FVector& O : Offsets)
	{
		const FVector P = GetActorLocation() + Q.RotateVector(O) + Up * (CapsuleHalfHeight - RideHeight + 12.f);
		if (!GetWorld()->OverlapAnyTestByChannel(P, Q, ECC_Pawn, FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight), Params))
		{
			return P;
		}
	}
	return GetActorLocation() + Up * (HalfHeight + CapsuleHalfHeight + 20.f);
}

void APlanetBike::Tick(float DeltaSeconds)
{
	using namespace PlanetBikeDetail;
	Super::Tick(DeltaSeconds);
	APlanetWorld* P = Planet.Get();
	if (!P) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	const FVector Center = P->GetPlanetCenter();
	if (SmoothUp.IsZero()) SmoothUp = GetActorUpVector();

	// ---- Pedalling ----
	const float In = Driver ? Throttle : 0.f;
	const float MaxFwd = bBoost ? MaxBoost : MaxForward;
	if (bHandbrake || !Driver)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Driver ? Brake : Brake * 0.6f);
	}
	else if (In * Speed < -1.f)
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Brake);
	}
	else if (FMath::Abs(In) > 0.05f)
	{
		Speed += In * (In > 0.f ? (bBoost ? BoostAccel : Accel) : Accel * 0.6f) * Dt;
		if (Speed < -MaxReverse) Speed = -MaxReverse;
		if (Speed > MaxFwd) Speed = FMath::FInterpConstantTo(Speed, MaxFwd, Dt, Brake * 0.5f);
	}
	else
	{
		Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, Coast);
	}

	// ---- Steering: lots of lock when slow, little when fast ----
	const float St = Driver ? Steer : 0.f;
	const float MaxSteer = FMath::Lerp(38.f, 9.f, FMath::Clamp(FMath::Abs(Speed) / MaxBoost, 0.f, 1.f));
	SteerAngle = FMath::FInterpTo(SteerAngle, St * MaxSteer, Dt, 6.f);
	const float YawRate = Speed * FMath::Tan(FMath::DegreesToRadians(SteerAngle)) / WheelBase;   // rad/s
	FVector Fwd = FVector::VectorPlaneProject(GetActorForwardVector(), SmoothUp).GetSafeNormal();
	Fwd = FQuat(SmoothUp, YawRate * Dt).RotateVector(Fwd);

	// ---- Move, colliding with the world; no riding into the sea ----
	const FVector Start = GetActorLocation();
	const FVector Delta = Fwd * Speed * Dt;
	if (!Delta.IsNearlyZero(0.01f))
	{
		const FVector Target = Start + Delta;
		const FVector Nose = Target + Fwd * FMath::Sign(Speed) * HalfLength;
		if (P->IsUnderwater(Nose))
		{
			Speed = -Speed * 0.15f;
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
					SetActorLocation(Target, false);   // a kerb or a step: hop up onto it
				}
				else if (Hit.bStartPenetrating)
				{
					SetActorLocation(Start + Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
					Speed *= 0.5f;
				}
				else
				{
					const float HeadOn = -(Fwd | FVector::VectorPlaneProject(Hit.Normal, SmoothUp).GetSafeNormal());
					Speed = HeadOn > 0.75f ? -Speed * 0.1f : Speed * 0.6f;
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
	if (TraceDown(Loc, Radial, 60.f, 400.f, G))
	{
		GroundPoint = G.ImpactPoint;
		if ((G.ImpactNormal | Radial) > 0.5f) GroundUp = G.ImpactNormal;
	}
	SmoothUp = FMath::VInterpTo(SmoothUp, (GroundUp * 0.6f + Radial * 0.4f).GetSafeNormal(), Dt, 8.f).GetSafeNormal();
	const float HeightErr = ((GroundPoint + Radial * RideHeight) - Loc) | Radial;
	Loc += Radial * HeightErr * FMath::Clamp(Dt * 14.f, 0.f, 1.f);
	Fwd = FVector::VectorPlaneProject(Fwd, SmoothUp).GetSafeNormal();
	SetActorLocationAndRotation(Loc, FRotationMatrix::MakeFromXZ(Fwd, SmoothUp).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);

	// ---- Lean into the turn (balance: tan(lean) = v * yaw rate / g); parked, it rests on its stand ----
	const float TurnLean = FMath::RadiansToDegrees(FMath::Atan(Speed * YawRate / 980.f));
	const bool bParked = !Driver && FMath::Abs(Speed) < 5.f;
	StandAlpha = FMath::FInterpConstantTo(StandAlpha, bParked ? 1.f : 0.f, Dt, 2.5f);
	const float Wobble = Driver && FMath::Abs(Speed) < 120.f ? 1.5f * FMath::Sin(GetGameTimeSinceCreation() * 2.3f) * (1.f - FMath::Abs(Speed) / 120.f) : 0.f;
	const float TargetLean = FMath::Lerp(FMath::Clamp(TurnLean, -32.f, 32.f) + Wobble, StandLean, StandAlpha);
	LeanAngle = FMath::FInterpTo(LeanAngle, TargetLean, Dt, 6.f);
	Frame->SetRelativeRotation(FRotator(0.f, 0.f, LeanAngle));
	Stand->SetRelativeRotation(FRotator(FMath::Lerp(-78.f, 0.f, StandAlpha), 0.f, FMath::Lerp(0.f, -26.f, StandAlpha)));

	// ---- Wheels, cranks (they only turn while pedalling: freewheel), handlebars ----
	WheelSpin = FMath::Fmod(WheelSpin + FMath::RadiansToDegrees(Speed * Dt / WheelRadius), 360.f);
	FrontWheel->SetRelativeRotation(FRotator(-WheelSpin, 0.f, 0.f));
	RearWheel->SetRelativeRotation(FRotator(-WheelSpin, 0.f, 0.f));
	if (Driver && In > 0.05f)
	{
		const float CrankRate = FMath::Max(Speed, 180.f) / WheelRadius * 0.5f;   // rad/s
		CrankAngle = FMath::Fmod(CrankAngle + FMath::RadiansToDegrees(CrankRate * Dt), 360.f);
	}
	Crank->SetRelativeRotation(FRotator(-CrankAngle, 0.f, 0.f));
	Fork->SetRelativeRotation(FRotator(0.f, SteerAngle, 0.f));

	// ---- Lamp: on while someone rides, after dusk ----
	const float Night = P->GetNightAmount();
	const bool bLampOn = Driver && Night > 0.25f;
	Lamp->SetVisibility(bLampOn);
	if (bLampOn) Lamp->SetIntensity(800.f * Night);
	if (LampMID) LampMID->SetVectorParameterValue(TEXT("Emissive"), bLampOn ? FLinearColor(4.f, 3.7f, 3.f) : FLinearColor(0.3f, 0.28f, 0.22f));
}

// ------------------------------------------------------------------------------------------

void APlanetWorld::SpawnBike()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome || Bicycle) return;
	// Beside the stepping-stone path where you start, a few metres off to one side, on flat dry ground
	const FVector Start = GetPlayerStart();
	const FVector Center = GetActorLocation();
	const FVector S0 = (Start - Center).GetSafeNormal();
	const FVector F = FVector::VectorPlaneProject(HomeF, S0).GetSafeNormal();
	const FVector R = FVector::CrossProduct(S0, F);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetBikeSpot), false, this);
	Params.AddIgnoredComponent(TerrainMesh.Get());
	const FCollisionShape Shape = FCollisionShape::MakeBox(FVector(APlanetBike::HalfLength + 40.f, APlanetBike::HalfWidth + 60.f, 70.f));
	for (const float Side : { 320.f, -320.f, 460.f, -460.f, 600.f, -600.f, 800.f, -800.f })
	{
		for (const float Along : { 0.f, -200.f, 200.f, 400.f, -400.f })
		{
			const FVector D = (S0 * Radius + R * Side + F * Along).GetSafeNormal();
			const float H = HeightAt(D);
			if (H < 25.f || IsNearHome(D, 9.f)) continue;
			bool bFlat = true;
			for (const FVector& O : { F, -F, R, -R })
			{
				const float Hn = HeightAt((D * Radius + O * 120.f).GetSafeNormal());
				if (FMath::Abs(Hn - H) > 22.f || Hn < 15.f) { bFlat = false; break; }
			}
			if (!bFlat) continue;
			const FVector Ground = Center + D * (Radius + H);
			const FQuat Q = FRotationMatrix::MakeFromXZ(F, D).ToQuat();
			if (World->OverlapAnyTestByChannel(Ground + D * 85.f, Q, ECC_Visibility, Shape, Params)) continue;
			if (Car && FVector::Dist(Car->GetActorLocation(), Ground) < 600.f) continue;
			// the ground right there must be the terrain (not a deck or a roof)
			FHitResult Hit;
			FCollisionQueryParams GP(SCENE_QUERY_STAT(PlanetBikeGround), false, this);
			if (World->LineTraceSingleByChannel(Hit, Ground + D * 300.f, Ground - D * 100.f, ECC_Visibility, GP)
				&& FMath::Abs(((Hit.ImpactPoint - Ground) | D)) > 25.f) continue;

			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SP.ObjectFlags |= RF_Transient;
			Bicycle = World->SpawnActor<APlanetBike>(APlanetBike::StaticClass(), FTransform(Q, Ground), SP);
			if (Bicycle)
			{
				Bicycle->Init(this, Ground, F);
				UE_LOG(LogTemp, Log, TEXT("TinyPlanet: bike parked %.1f m from the start (side %.0f, along %.0f)"), FVector::Dist(Ground, Start) / 100.f, Side, Along);
			}
			return;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no spot for the bike"));
}
