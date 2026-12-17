#include "PlanetBalloon.h"
#include "PlanetWorld.h"
#include "PlanetPlane.h"
#include "PlanetCar.h"
#include "PlanetAudio.h"
#include "SmoothMesh.h"
#include "ProceduralMeshComponent.h"

#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace PlanetBalloonDetail
{
	using namespace SmoothMesh;

	constexpr float ClimbRate = 420.f, SinkRate = 380.f;   // cm/s with the burner / the vent fully open
	constexpr float DriftSpeed = 520.f, DriftBoost = 900.f; // cm/s
	constexpr float TurnRate = 28.f;                       // deg/s
	constexpr float MouthZ = 450.f, MouthR = 95.f;         // the envelope's open bottom (above the ground)
	constexpr float BurnerZ = 245.f;
	constexpr float FloorZ = 7.f;                          // basket floor above the ground
	constexpr float RimZ = 118.f;
	constexpr int32 Gores = 16;

	enum EM : uint8 { Gore0, Gore1, Gore2, Crown, Wicker, WickerDark, Leather, Steel, Rope, Sand, FlameMat, NumMats };
}

APlanetBalloon::APlanetBalloon()
{
	using namespace PlanetBalloonDetail;
	PrimaryActorTick.bCanEverTick = true;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Box->InitBoxExtent(FVector(HalfBasket, HalfBasket, HalfZ));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Box->SetMobility(EComponentMobility::Movable);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;

	Rig = CreateDefaultSubobject<USceneComponent>(TEXT("Rig"));
	Rig->SetupAttachment(Box);
	Rig->SetRelativeLocation(FVector(0.f, 0.f, -RootZ));

	FlameLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FlameLight"));
	FlameLight->SetupAttachment(Rig);
	FlameLight->SetRelativeLocation(FVector(0.f, 0.f, BurnerZ + 90.f));
	FlameLight->SetIntensityUnits(ELightUnits::Lumens);
	FlameLight->SetIntensity(0.f);
	FlameLight->SetAttenuationRadius(1600.f);
	FlameLight->SetLightColor(FLinearColor(1.f, 0.62f, 0.28f));
	FlameLight->SetCastShadows(false);
	FlameLight->SetVisibility(false);
}

USceneComponent* APlanetBalloon::GetSeatParent() const
{
	return Rig;
}

void APlanetBalloon::Init(APlanetWorld* InPlanet, const FVector& GroundPoint, const FVector& Forward)
{
	Planet = InPlanet;
	const FVector Center = InPlanet->GetPlanetCenter();
	const FVector Up = (GroundPoint - Center).GetSafeNormal();
	Heading = FVector::VectorPlaneProject(Forward, Up).GetSafeNormal();
	SetActorLocationAndRotation(GroundPoint + Up * RootZ, FRotationMatrix::MakeFromXZ(Heading, Up).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);
	Altitude = (GroundPoint - Center).Size() - InPlanet->GetRadius();
	Clock = FMath::FRand() * 10.f;
	BuildMeshes();
	RememberStart();
}

void APlanetBalloon::OnPlaced()
{
	Heading = GetActorForwardVector();
	VSpeed = Burner = 0.f;
	if (const APlanetWorld* P = Planet.Get()) Altitude = (GetActorLocation() - P->GetPlanetCenter()).Size() - P->GetRadius() - RootZ;
}

void APlanetBalloon::BuildMeshes()
{
	using namespace PlanetBalloonDetail;
	TArray<FB> RigB, FlameB;
	RigB.SetNum(NumMats);
	FlameB.SetNum(NumMats);

	// ---------------- Envelope: an onion of gores, open at the mouth ----------------
	{
		const int32 PerGore = 3;
		const int32 NU = Gores * PerGore;
		const int32 NV = 34;
		const float Top = EnvelopeZ + EnvelopeR * 0.96f;
		TArray<FVector> G;
		G.Reserve(NU * (NV + 1));
		for (int32 v = 0; v <= NV; ++v)
		{
			const float t = float(v) / NV;
			float R, Z;
			if (t < 0.5f)
			{
				// from the mouth, flaring out to the widest ring (slightly convex sides)
				const float u = t / 0.5f;
				R = FMath::Lerp(MouthR, EnvelopeR, FMath::Sin(u * PI * 0.5f));
				Z = FMath::Lerp(MouthZ, EnvelopeZ, u);
			}
			else
			{
				// the dome: a slightly flattened half sphere, closed at the crown
				const float a = (t - 0.5f) / 0.5f * PI * 0.5f;
				R = EnvelopeR * FMath::Cos(a);
				Z = EnvelopeZ + (Top - EnvelopeZ) * FMath::Sin(a);
			}
			for (int32 u = 0; u < NU; ++u)
			{
				const float A = 2.f * PI * u / NU;
				// gores bulge a little between the load tapes
				const float Bulge = 1.f + 0.025f * FMath::Sin(PI * float(u % PerGore) / PerGore) * FMath::Sin(t * PI);
				G.Add(FVector(FMath::Cos(A) * R * Bulge, FMath::Sin(A) * R * Bulge, Z));
			}
		}
		SurfacePick([&](int32 U, int32 V) -> FB&
		{
			if (V >= NV - 3) return RigB[Crown];
			return RigB[Gore0 + (U / PerGore) % 3];
		}, G, NU, NV + 1);
		// the same skin again, facing in, so the open mouth shows the inside
		TArray<FVector> In;
		for (int32 v = NV; v >= 0; --v) for (int32 u = 0; u < NU; ++u) In.Add(G[v * NU + u] * FVector(0.985f, 0.985f, 1.f) - FVector(0.f, 0.f, 2.f));
		for (int32 v = 0; v < NV; ++v)
		{
			for (int32 u = 0; u < NU; ++u)
			{
				const int32 u1 = (u + 1) % NU;
				const FVector A = In[v * NU + u], B = In[v * NU + u1], C = In[(v + 1) * NU + u1], D = In[(v + 1) * NU + u];
				// normals towards the axis (AddTriN winds the triangle to match)
				FVector N = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
				if ((N | (A - FVector(0.f, 0.f, EnvelopeZ * 0.8f))) > 0.f) N = -N;
				FB& Skin = RigB[Gore0 + (u / PerGore) % 3];
				Skin.AddTriN(A, B, C, N, N, N, FLinearColor::White);
				Skin.AddTriN(A, C, D, N, N, N, FLinearColor::White);
			}
		}
		// load tapes down the seams, and the mouth ring
		for (int32 g = 0; g < Gores; ++g)
		{
			TArray<FVector> Tape;
			for (int32 v = 0; v <= NV - 2; v += 2) Tape.Add(G[v * NU + g * PerGore] * 1.006f + FVector(0.f, 0.f, 0.f));
			Tube(RigB[Rope], Tape, FillV(Tape.Num(), FVector(0.f, 0.f, 1.f)), Fill(Tape.Num(), 1.6f), Fill(Tape.Num(), 2.2f), 2.f, 5);
		}
		Torus(RigB[Leather], FVector(0.f, 0.f, MouthZ), FVector::ForwardVector, FVector::RightVector, MouthR, 4.f, 32, 8);
	}

	// ---------------- Basket: woven walls, padded rim, sandbags ----------------
	{
		const float H = HalfBasket - 4.f;
		RoundBox(RigB[Wicker], FVector(0.f, 0.f, FloorZ - 3.f), FVector(H, H, 4.f), 2.f);
		for (int32 s = 0; s < 4; ++s)
		{
			const FRotator Yaw(0.f, 90.f * s, 0.f);
			RoundBox(RigB[Wicker], Yaw.RotateVector(FVector(H, 0.f, 0.f)) + FVector(0.f, 0.f, (RimZ + FloorZ) * 0.5f - 2.f), Yaw.RotateVector(FVector(3.f, H, (RimZ - FloorZ) * 0.5f)).GetAbs(), 1.5f);
			// woven bands and uprights
			for (const float Z : { 30.f, 62.f, 94.f })
			{
				RoundBox(RigB[WickerDark], Yaw.RotateVector(FVector(H + 2.5f, 0.f, 0.f)) + FVector(0.f, 0.f, Z), Yaw.RotateVector(FVector(1.f, H + 1.f, 2.2f)).GetAbs(), 0.8f);
			}
			for (const float Y : { -0.66f, 0.f, 0.66f })
			{
				RoundBox(RigB[WickerDark], Yaw.RotateVector(FVector(H + 2.8f, Y * H, 0.f)) + FVector(0.f, 0.f, (RimZ + FloorZ) * 0.5f), Yaw.RotateVector(FVector(1.f, 1.6f, (RimZ - FloorZ) * 0.5f)).GetAbs(), 0.6f);
			}
			// a sandbag hanging off each side
			const FVector Bag = Yaw.RotateVector(FVector(H + 13.f, H * 0.45f, 0.f)) + FVector(0.f, 0.f, 70.f);
			Ellipsoid(RigB[Sand], Bag, FVector(9.f, 9.f, 13.f), FRotator::ZeroRotator, 12, 8);
			Capsule(RigB[Rope], Bag + FVector(0.f, 0.f, 12.f), Yaw.RotateVector(FVector(H + 3.f, H * 0.45f, 0.f)) + FVector(0.f, 0.f, RimZ - 4.f), 0.6f, 0.6f, 5);
		}
		TArray<FVector> Rim = { FVector(H, H, RimZ), FVector(-H, H, RimZ), FVector(-H, -H, RimZ), FVector(H, -H, RimZ), FVector(H, H, RimZ) };
		Tube(RigB[Leather], Rim, FillV(Rim.Num(), FVector(0.f, 0.f, 1.f)), Fill(Rim.Num(), 5.f), Fill(Rim.Num(), 5.f), 2.f, 10);
	}

	// ---------------- Burner frame, burner, cables to the envelope ----------------
	{
		const float H = HalfBasket - 6.f;
		const float FrameR = 46.f;
		for (int32 c = 0; c < 4; ++c)
		{
			const FVector Corner(c < 2 ? H : -H, (c % 2 == 0) ? H : -H, RimZ + 2.f);
			const FVector Hoop(c < 2 ? FrameR : -FrameR, (c % 2 == 0) ? FrameR : -FrameR, BurnerZ - 10.f);
			Capsule(RigB[Steel], Corner, Hoop, 1.6f, 1.4f, 8);   // flexible rods up to the burner frame
			// cables from the corners up to the mouth ring
			const FVector Mouth = FVector(Corner.X, Corner.Y, 0.f).GetSafeNormal() * (MouthR - 2.f) + FVector(0.f, 0.f, MouthZ);
			Capsule(RigB[Rope], Corner, Mouth, 0.8f, 0.8f, 6);
		}
		TArray<FVector> Square = { FVector(FrameR, FrameR, BurnerZ - 10.f), FVector(-FrameR, FrameR, BurnerZ - 10.f), FVector(-FrameR, -FrameR, BurnerZ - 10.f), FVector(FrameR, -FrameR, BurnerZ - 10.f), FVector(FrameR, FrameR, BurnerZ - 10.f) };
		Tube(RigB[Steel], Square, FillV(Square.Num(), FVector(0.f, 0.f, 1.f)), Fill(Square.Num(), 1.5f), Fill(Square.Num(), 1.5f), 2.f, 8);
		for (const float S : { -1.f, 1.f })
		{
			Capsule(RigB[Steel], FVector(S * FrameR, 0.f, BurnerZ - 10.f), FVector(S * 14.f, 0.f, BurnerZ), 1.2f, 1.2f, 6);
			// two coil burners side by side
			const FVector C(S * 9.f, 0.f, BurnerZ);
			Capsule(RigB[Steel], C - FVector(0.f, 0.f, 9.f), C + FVector(0.f, 0.f, 9.f), 7.5f, 7.5f, 14);
			Torus(RigB[Steel], C + FVector(0.f, 0.f, 9.f), FVector::ForwardVector, FVector::RightVector, 6.5f, 1.2f, 16, 6);
		}
		// fuel tanks in two corners of the basket
		for (const float S : { -1.f, 1.f }) Capsule(RigB[Steel], FVector(-50.f, S * 50.f, FloorZ + 14.f), FVector(-50.f, S * 50.f, FloorZ + 72.f), 13.f, 13.f, 14);
	}

	// ---------------- The flame (its own component, scaled with the burner) ----------------
	{
		TArray<FSKey> Ks;
		const float Rs[] = { 0.f, 9.f, 13.f, 12.f, 9.f, 5.f, 0.f };
		for (int32 i = 0; i < 7; ++i) Ks.Add(KR(0.f, 0.f, i * 22.f, Rs[i]));
		Loft(FlameB[FlameMat], Ks, 12, 3);
	}

	TArray<UMaterialInterface*> Mats;
	Mats.SetNum(NumMats);
	EnvelopeColors = { FLinearColor(0.78f, 0.17f, 0.06f), FLinearColor(0.88f, 0.70f, 0.40f), FLinearColor(0.04f, 0.36f, 0.22f), FLinearColor(0.88f, 0.80f, 0.62f) };
	for (int32 i = 0; i < 4; ++i)
	{
		UMaterialInstanceDynamic* M = MakeMat(EnvelopeColors[i], 0.75f, 0.f);
		Mats[Gore0 + i] = M;
		EnvelopeMats.Add(M);
	}
	Mats[Wicker]     = MakeMat(FLinearColor(0.42f, 0.27f, 0.11f), 0.85f, 0.f);
	Mats[WickerDark] = MakeMat(FLinearColor(0.22f, 0.12f, 0.045f), 0.85f, 0.f);
	Mats[Leather]    = MakeMat(FLinearColor(0.12f, 0.05f, 0.025f), 0.6f, 0.f);
	Mats[Steel]      = MakeMat(FLinearColor(0.7f, 0.7f, 0.72f), 0.3f, 1.f);
	Mats[Rope]       = MakeMat(FLinearColor(0.55f, 0.48f, 0.36f), 0.9f, 0.f);
	Mats[Sand]       = MakeMat(FLinearColor(0.45f, 0.38f, 0.24f), 0.95f, 0.f);
	Mats[FlameMat]   = MakeMat(FLinearColor(1.f, 0.55f, 0.15f), 0.5f, 0.f, FLinearColor(30.f, 12.f, 2.5f), 0.8f);
	AddMeshParts(RigB, Mats, Rig, 0);
	const int32 Before = MeshParts.Num();
	AddMeshParts(FlameB, Mats, Rig, ~0u);
	if (MeshParts.Num() > Before)
	{
		Flame = MeshParts.Last();
		Flame->SetRelativeLocation(FVector(0.f, 0.f, BurnerZ + 8.f));
		Flame->SetVisibility(false);
	}
}

float APlanetBalloon::FloorAt(const FVector& WorldPos) const
{
	const APlanetWorld* P = Planet.Get();
	if (!P) return 0.f;
	const FVector Center = P->GetPlanetCenter();
	const FVector Up = (WorldPos - Center).GetSafeNormal();
	float Floor = FMath::Max(P->GetGroundHeight(WorldPos), 0.f);
	// roofs, trees, the dock: trace down from just under the basket
	FHitResult Hit;
	const float Here = (WorldPos - Center).Size() - P->GetRadius();
	if (TraceDown(WorldPos, Up, -5.f, FMath::Max(Here - Floor + 50.f, 100.f), Hit))
	{
		Floor = FMath::Max(Floor, (Hit.ImpactPoint - Center).Size() - P->GetRadius());
	}
	return Floor;
}

bool APlanetBalloon::GetRiderTargets(FVector& AnkleL, FVector& AnkleR, FVector& HandL, FVector& HandR, float& Lean) const
{
	using namespace PlanetBalloonDetail;
	const FTransform X = Rig->GetComponentTransform();
	const FVector Seat = GetSeatOffset();
	AnkleL = X.TransformPosition(FVector(Seat.X + 3.f, -12.f, FloorZ + 9.f));
	AnkleR = X.TransformPosition(FVector(Seat.X + 3.f, 12.f, FloorZ + 9.f));
	// hands on the padded rim in front; one reaches up to the burner valve while it fires
	HandL = X.TransformPosition(FVector(HalfBasket - 8.f, -24.f, RimZ + 4.f));
	HandR = Burner > 0.15f ? X.TransformPosition(FVector(16.f, 14.f, BurnerZ - 18.f)) : X.TransformPosition(FVector(HalfBasket - 8.f, 24.f, RimZ + 4.f));
	Lean = -6.f;
	return true;
}

FVector APlanetBalloon::FindExitSpot(float CapsuleRadius, float CapsuleHalfHeight) const
{
	const FQuat Q = GetActorQuat();
	const FVector Up = Q.GetUpVector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetBalloonExit), false, this);
	if (Driver) Params.AddIgnoredActor(Driver);
	// Climb out over the side (in the air that's a jump: the jetpack and the glider still work)
	const FVector Offsets[] = { { 0.f, -150.f, 0.f }, { 0.f, 150.f, 0.f }, { -150.f, 0.f, 0.f }, { 150.f, 0.f, 0.f } };
	for (const FVector& O : Offsets)
	{
		const FVector P = GetActorLocation() + Q.RotateVector(O) + Up * (CapsuleHalfHeight - RootZ + 12.f);
		if (!GetWorld()->OverlapAnyTestByChannel(P, Q, ECC_Pawn, FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight), Params))
		{
			return P;
		}
	}
	return GetActorLocation() + Up * (HalfZ + CapsuleHalfHeight + 20.f);
}

FString APlanetBalloon::GetStatusLine(bool bSprinting) const
{
	const APlanetWorld* P = Planet.Get();
	const float Floor = P ? FloorAt(GetActorLocation() - GetActorUpVector() * RootZ) : 0.f;
	const TCHAR* State = !bAirborne ? TEXT("热气球（停在地上）") : Lift > 0.1f ? TEXT("热气球 · 点火上升") : Lift < -0.1f ? TEXT("热气球 · 放气下降") : TEXT("热气球 · 悬停");
	return FString::Printf(TEXT("%s%s · 高度 %.0f m · 离地 %.0f m · %+.1f m/s"), State, bSprinting && bAirborne ? TEXT(" +快飘") : TEXT(""),
		Altitude * 0.01f, FMath::Max(Altitude - Floor, 0.f) * 0.01f, VSpeed * 0.01f);
}

void APlanetBalloon::Tick(float DeltaSeconds)
{
	using namespace PlanetBalloonDetail;
	Super::Tick(DeltaSeconds);
	APlanetWorld* P = Planet.Get();
	if (!P) return;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	Clock += Dt;
	const FVector Center = P->GetPlanetCenter();
	FVector Loc = GetActorLocation();
	FVector Up = (Loc - Center).GetSafeNormal();
	if (Heading.IsZero()) Heading = GetActorForwardVector();
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();

	const float Floor = FloorAt(Loc - Up * RootZ);
	Altitude = (Loc - Center).Size() - P->GetRadius() - RootZ;
	const float Clearance = Altitude - Floor;
	bAirborne = Clearance > 25.f;

	// ---- Burner and vent: a slow, floaty climb or sink; hands off = hold the height ----
	const float L = Driver ? Lift : 0.f;
	const float TargetV = L > 0.f ? ClimbRate * L : SinkRate * L;
	VSpeed = FMath::FInterpTo(VSpeed, TargetV, Dt, L != 0.f ? 0.9f : 1.4f);
	if (!bAirborne && VSpeed < 0.f) VSpeed = 0.f;
	if (Altitude >= Ceiling && VSpeed > 0.f) VSpeed = 0.f;
	if (L < -0.1f && LastLift >= -0.1f) PlanetAudio::Play(this, TEXT("Hiss"), Loc + Up * MouthZ, 0.35f, 0.8f, 3000.f);
	LastLift = L;
	Burner = FMath::FInterpTo(Burner, L > 0.f ? L : 0.f, Dt, L > 0.f ? 9.f : 5.f);

	// ---- Drift and turn (only off the ground) ----
	const float Air = FMath::Clamp(Clearance / 120.f, 0.f, 1.f);
	const float In = Driver ? Throttle : 0.f;
	Speed = FMath::FInterpTo(Speed, In * (bBoost ? DriftBoost : DriftSpeed) * Air, Dt, bAirborne ? 0.7f : 4.f);
	const float St = Driver ? Steer : 0.f;
	Heading = FQuat(Up, FMath::DegreesToRadians(St * TurnRate * Air) * Dt).RotateVector(Heading);

	// ---- Move, bumping into things; never below the ground or above the ceiling ----
	const FVector Move = Heading * Speed * Dt + Up * VSpeed * Dt;
	if (!Move.IsNearlyZero(0.01f))
	{
		FHitResult Hit;
		SetActorLocation(Loc + Move, true, &Hit);
		if (Hit.bBlockingHit)
		{
			if (Hit.bStartPenetrating)
			{
				SetActorLocation(Loc + Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
			}
			else
			{
				if ((Hit.ImpactNormal | Up) > 0.6f) VSpeed = FMath::Max(VSpeed, 0.f);    // set down on a roof or a tree
				else Speed *= -0.25f;                                                    // bumped a wall: bounce off gently
				FHitResult Hit2;
				SetActorLocation(GetActorLocation() + FVector::VectorPlaneProject(Move * (1.f - Hit.Time), Hit.Normal), true, &Hit2);
			}
		}
	}
	Loc = GetActorLocation();
	Up = (Loc - Center).GetSafeNormal();
	const float FloorNow = FloorAt(Loc - Up * RootZ);
	const float Alt = FMath::Clamp((Loc - Center).Size() - P->GetRadius() - RootZ, FloorNow, Ceiling);
	Heading = FVector::VectorPlaneProject(Heading, Up).GetSafeNormal();
	SetActorLocationAndRotation(Center + Up * (P->GetRadius() + Alt + RootZ), FRotationMatrix::MakeFromXZ(Heading, Up).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);
	Altitude = Alt;

	// ---- The basket swings a little under the envelope ----
	const float Sway = bAirborne ? 1.f : 0.15f;
	Rig->SetRelativeRotation(FRotator(-Speed / DriftBoost * 3.5f + 0.8f * FMath::Sin(Clock * 0.7f) * Sway, 0.f,
		St * 2.5f * Air + 1.1f * FMath::Sin(Clock * 0.53f + 1.f) * Sway));

	// ---- Flame, its light and the glow through the fabric ----
	const float Flicker = Burner > 0.02f ? 0.85f + 0.3f * FMath::FRand() : 0.f;
	if (Flame)
	{
		Flame->SetVisibility(Burner > 0.03f);
		Flame->SetRelativeScale3D(FVector(0.7f + 0.3f * Burner, 0.7f + 0.3f * Burner, FMath::Max(Burner * Flicker, 0.05f) * 1.25f));
	}
	const float Night = P->GetNightAmount();
	FlameLight->SetVisibility(Burner > 0.03f);
	FlameLight->SetIntensity(9000.f * Burner * Flicker * (0.4f + Night));
	for (int32 i = 0; i < EnvelopeMats.Num(); ++i)
	{
		const float Glow = Burner * Flicker * (0.08f + 0.9f * Night);
		EnvelopeMats[i]->SetVectorParameterValue(TEXT("Emissive"), EnvelopeColors[i] * FLinearColor(1.f, 0.75f, 0.5f) * Glow);
	}

	// ---- The roar of the burner ----
	if (!BurnerLoop && Driver) BurnerLoop = PlanetAudio::MakeLoop(Rig, TEXT("Jetpack"), 5000.f);
	if (BurnerLoop) PlanetAudio::DriveLoop(BurnerLoop, 0.55f * Burner, 0.55f + 0.15f * Burner, Dt, 6.f);
}

// ------------------------------------------------------------------------------------------

void APlanetWorld::SpawnBalloon()
{
	using namespace PlanetBalloonDetail;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome || HotAirBalloon) return;
	const FVector Center = GetActorLocation();
	const FVector Home = HomeDir.GetSafeNormal();
	const FVector T1 = FVector::VectorPlaneProject(HomeF, Home).GetSafeNormal();
	const FVector T2 = FVector::CrossProduct(Home, T1);
	auto Walk = [&](const FVector& From, const FVector& Dir, float Dist)
	{
		const FVector Axis = FVector::CrossProduct(From, Dir).GetSafeNormal();
		return FQuat(Axis, Dist / Radius).RotateVector(From).GetSafeNormal();
	};
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetBalloonSpot), false, this);
	Params.AddIgnoredComponent(TerrainMesh.Get());
	// keep off the plane's take-off strip
	FVector PlaneAt = FVector::ZeroVector, PlaneFwd = FVector::ZeroVector;
	if (Plane) { PlaneAt = Plane->GetActorLocation(); PlaneFwd = Plane->GetActorForwardVector(); }

	for (float Ring = 1800.f; Ring <= 7000.f; Ring += 300.f)
	{
		float BestScore = BIG_NUMBER;
		FVector BestDir = FVector::ZeroVector;
		for (int32 a = 0; a < 36; ++a)
		{
			const float Ang = 2.f * PI * a / 36.f;
			const FVector Dir = Walk(Home, T1 * FMath::Cos(Ang) + T2 * FMath::Sin(Ang), Ring);
			const float H0 = HeightAt(Dir);
			if (H0 < 40.f || IsNearHome(Dir, 14.f)) continue;
			// a flat meadow about the size of the envelope
			float MaxH = H0, MinH = H0;
			bool bDry = true;
			for (int32 k = 0; k < 8 && bDry; ++k)
			{
				const FVector Out = FQuat(Dir, 2.f * PI * k / 8.f).RotateVector(FVector::VectorPlaneProject(T1, Dir).GetSafeNormal());
				for (const float R : { 200.f, 450.f })
				{
					const float H = HeightAt(Walk(Dir, Out, R));
					bDry = H > 25.f;
					MaxH = FMath::Max(MaxH, H);
					MinH = FMath::Min(MinH, H);
				}
			}
			if (!bDry || MaxH - MinH > 90.f) continue;
			const FVector Ground = Center + Dir * (Radius + H0);
			if (!PlaneAt.IsZero())
			{
				// not on (or just past the end of) the strip, and not right by the plane
				const FVector Rel = Ground - PlaneAt;
				const float Along = Rel | PlaneFwd;
				const float Across = (Rel - PlaneFwd * Along).Size();
				if (Along > -1200.f && Along < 6000.f && Across < APlanetPlane::HalfSpan + 700.f) continue;
			}
			if (Car && FVector::Dist(Car->GetActorLocation(), Ground) < 900.f) continue;
			// nothing in the basket's way, and open sky where the envelope will be
			if (World->OverlapAnyTestByChannel(Ground + Dir * (APlanetBalloon::RootZ + 10.f), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeBox(FVector(APlanetBalloon::HalfBasket + 60.f, APlanetBalloon::HalfBasket + 60.f, APlanetBalloon::HalfZ)), Params)) continue;
			if (World->OverlapAnyTestByChannel(Ground + Dir * APlanetBalloon::EnvelopeZ, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(APlanetBalloon::EnvelopeR + 80.f), Params)) continue;
			if (World->OverlapAnyTestByChannel(Ground + Dir * (MouthZ * 0.6f), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(220.f), Params)) continue;
			const float Score = (MaxH - MinH) + FMath::Abs(H0 - 120.f) * 0.1f;
			if (Score < BestScore) { BestScore = Score; BestDir = Dir; }
		}
		if (BestDir.IsZero()) continue;

		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SP.ObjectFlags |= RF_Transient;
		const FVector Ground = Center + BestDir * (Radius + HeightAt(BestDir));
		const FVector Fwd = FVector::VectorPlaneProject(Home - BestDir, BestDir).GetSafeNormal();   // the basket faces the house
		HotAirBalloon = World->SpawnActor<APlanetBalloon>(APlanetBalloon::StaticClass(), FTransform(Ground), SP);
		if (HotAirBalloon)
		{
			HotAirBalloon->Init(this, Ground, Fwd);
			UE_LOG(LogTemp, Log, TEXT("TinyPlanet: balloon on a meadow %.0f m from the villa"), FVector::Dist(Ground, GetHomeLocation()) / 100.f);
		}
		return;
	}
	UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: no open meadow for the balloon"));
}
