// The rocket stations (one on each planet) and the reusable rocket that flies between them.

#include "PlanetRocket.h"
#include "PlanetAudio.h"
#include "Components/AudioComponent.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "PlanetPlayerController.h"
#include "PlanetMovementComponent.h"
#include "PlanetPlane.h"
#include "PlanetSkyDeck.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetMeshShapes.h"
#include "PlanetFont.h"

#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "CanvasItem.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"

namespace PlanetRocketDetail
{
	using B = FLowPolyMeshBuilder;
	constexpr float BodyR = 110.f;
	constexpr float HingeZ = 200.f, HingeR = 112.f, LegLen = 293.f;
	constexpr float LegOut = 47.f, LegIn = 176.f;     // leg angle from straight down: standing, folded
	constexpr float CabinZ = 930.f;

	/** A box from its centre, half size and rotation, faces outward. */
	void RkBox(B& M, const FVector& C, const FVector& H, const FQuat& Q, const FLinearColor& Col)
	{
		static const float SX[4] = { -1.f, 1.f, 1.f, -1.f };
		static const float SY[4] = { -1.f, -1.f, 1.f, 1.f };
		FVector P[8];
		for (int32 i = 0; i < 4; ++i)
		{
			P[i] = C + Q.RotateVector(FVector(SX[i] * H.X, SY[i] * H.Y, -H.Z));
			P[i + 4] = C + Q.RotateVector(FVector(SX[i] * H.X, SY[i] * H.Y, H.Z));
		}
		static const int32 F[6][4] = { {0,1,2,3}, {4,5,6,7}, {0,1,5,4}, {1,2,6,5}, {2,3,7,6}, {3,0,4,7} };
		for (const auto& Fc : F)
		{
			M.AddTri(P[Fc[0]], P[Fc[1]], P[Fc[2]], Col, C);
			M.AddTri(P[Fc[0]], P[Fc[2]], P[Fc[3]], Col, C);
		}
	}

	/** A flat ring lying on the pad (normal +Z), its segments coloured by ColFn(segment). */
	void RkAnnulus(B& M, float R0, float R1, float Z, int32 Segs, TFunctionRef<FLinearColor(int32)> ColFn)
	{
		const FVector Below(0.f, 0.f, Z - 100.f);
		for (int32 s = 0; s < Segs; ++s)
		{
			const float A0 = 2.f * PI * s / Segs, A1 = 2.f * PI * (s + 1) / Segs;
			const FVector I0(FMath::Cos(A0) * R0, FMath::Sin(A0) * R0, Z), I1(FMath::Cos(A1) * R0, FMath::Sin(A1) * R0, Z);
			const FVector O0(FMath::Cos(A0) * R1, FMath::Sin(A0) * R1, Z), O1(FMath::Cos(A1) * R1, FMath::Sin(A1) * R1, Z);
			M.AddTri(I0, O0, O1, ColFn(s), Below);
			M.AddTri(I0, O1, I1, ColFn(s), Below);
		}
	}

	UStaticMeshComponent* RkComp(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Mat, const TCHAR* Name, bool bCollide)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, MakeUniqueObjectName(Owner, UStaticMeshComponent::StaticClass(), Name), RF_Transient);
		C->SetupAttachment(Parent);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		if (Mat) C->SetMaterial(0, Mat);
		C->SetCanEverAffectNavigation(false);
		if (bCollide)
		{
			C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		}
		else
		{
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		C->RegisterComponent();
		return C;
	}

	FSlateFontInfo RkFont(float Size, bool bBold = false) { return PlanetFont::Get(Size, bBold); }

	FVector2D RkMeasure(const FString& S, const FSlateFontInfo& F)
	{
		if (!FSlateApplication::IsInitialized()) return FVector2D(S.Len() * F.Size * 0.6f, F.Size);
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, F);
	}

	void RkText(UCanvas* C, const FVector2D& Pos, const FString& S, const FSlateFontInfo& F, const FLinearColor& Col, float Align = 0.f)
	{
		FVector2D P = Pos;
		if (Align > 0.f) P.X -= RkMeasure(S, F).X * Align;
		FCanvasTextItem Item(P, FText::FromString(S), F, Col);
		C->DrawItem(Item);
	}

	void RkFill(UCanvas* C, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Col)
	{
		FCanvasTileItem Tile(Pos, Size, Col);
		Tile.BlendMode = SE_BLEND_Translucent;
		C->DrawItem(Tile);
	}

	FVector RkBez(const FVector& A, const FVector& Bp, const FVector& C, const FVector& D, float t)
	{
		const float u = 1.f - t;
		return A * (u * u * u) + Bp * (3.f * u * u * t) + C * (3.f * u * t * t) + D * (t * t * t);
	}

	FVector RkBezD(const FVector& A, const FVector& Bp, const FVector& C, const FVector& D, float t)
	{
		const float u = 1.f - t;
		return (Bp - A) * (3.f * u * u) + (C - Bp) * (6.f * u * t) + (D - C) * (3.f * t * t);
	}
}

// ==========================================================================================
// The station
// ==========================================================================================

APlanetRocketStation::APlanetRocketStation()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

void APlanetRocketStation::Init(APlanetWorld* InPlanet, const FTransform& Xf)
{
	Planet = InPlanet;
	InitIdentity(TEXT("火箭站"), Xf);
	SetActorTransform(Xf);
	Build();
}

FString APlanetRocketStation::GetStationName() const
{
	return (Planet ? Planet->GetPlanetName() : FString()) + TEXT("火箭站");
}

TArray<APlanetRocketStation*> APlanetRocketStation::AllStations(const UObject* Context)
{
	TArray<APlanetRocketStation*> Out;
	for (APlanetWorld* P : APlanetWorld::AllPlanets(Context))
	{
		if (APlanetRocketStation* S = P ? P->GetRocketStation() : nullptr) Out.Add(S);
	}
	return Out;
}

float APlanetRocketStation::RideSecondsTo(const APlanetRocketStation* To) const
{
	// The path is roughly the straight line plus the climb out and the fall in
	const float D = To ? FVector::Dist(GetActorLocation(), To->GetActorLocation()) : 0.f;
	return APlanetRocket::CountdownTime + APlanetRocket::FlightSecondsFor(D * 1.25f) + APlanetRocket::SettleTime;
}

FVector APlanetRocketStation::GetVisitorFeet(FVector& OutFacing) const
{
	const FVector Up = GetActorUpVector();
	FVector Spot = GetActorLocation() + GetActorForwardVector() * (ConsoleX + 170.f) + GetActorRightVector() * 110.f;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetRocketVisitor), false, this);
	if (GetWorld() && GetWorld()->LineTraceSingleByChannel(Hit, Spot + Up * 500.f, Spot - Up * 1500.f, ECC_Visibility, Params)) Spot = Hit.ImpactPoint;
	OutFacing = -GetActorForwardVector();
	return Spot;
}

void APlanetRocketStation::Build()
{
	using namespace PlanetRocketDetail;
	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* GlowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* BoardMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Board.M_Board"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	LampMID = UMaterialInstanceDynamic::Create(GlowMat, this);
	LampMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.55f, 0.2f) * 2.f);
	FRandomStream Rng(20261216);

	const FLinearColor Concrete = B::VC(156, 156, 152), ConcreteDk = B::VC(116, 116, 112), Scorch = B::VC(92, 90, 88);
	const FLinearColor Hazard = B::VC(232, 186, 40), Ink = B::VC(36, 36, 38), Paint = B::VC(236, 236, 230);
	const FLinearColor Red = B::VC(196, 66, 48), RedDk = B::VC(150, 48, 36), White = B::VC(232, 232, 228), Steel = B::VC(168, 172, 176), Dark = B::VC(52, 56, 62);
	const FLinearColor Glow = FLinearColor::White;

	// ---- The pad: a concrete disc with a skirt into the ground, a hazard ring, a landing target ----
	{
		B M;
		const float R = PadRadius;
		PlanetShapes::Lathe(M, FVector::ZeroVector, { FVector2D(R + 50.f, -220.f), FVector2D(R + 50.f, PadTop - 16.f), FVector2D(R + 14.f, PadTop), FVector2D(0.f, PadTop) }, 48,
			[&](int32 i) { return i == 0 ? ConcreteDk : Concrete; });
		const float Z = PadTop + 0.8f;
		RkAnnulus(M, R - 92.f, R - 40.f, Z, 48, [&](int32 s) { return (s % 2) ? Hazard : Ink; });
		RkAnnulus(M, 286.f, 318.f, Z, 48, [&](int32) { return Paint; });
		RkAnnulus(M, 0.f, 150.f, Z - 0.3f, 32, [&](int32) { return Scorch; });   // blackened where the engine fires
		RkBox(M, FVector(0.f, 0.f, Z), FVector(170.f, 14.f, 0.6f), FQuat::Identity, Paint);
		RkBox(M, FVector(0.f, 0.f, Z), FVector(14.f, 170.f, 0.6f), FQuat::Identity, Paint);
		RkComp(this, Root, M.Build(this, TEXT("SM_RocketPad"), VertexMat, true), VertexMat, TEXT("RocketPad"), true);

		B G;   // edge lights
		for (int32 k = 0; k < 16; ++k)
		{
			const float A = 2.f * PI * k / 16.f;
			RkBox(G, FVector(FMath::Cos(A) * (R - 16.f), FMath::Sin(A) * (R - 16.f), PadTop + 3.f), FVector(7.f, 7.f, 3.f), FQuat(FVector::UpVector, A), Glow);
		}
		// the beacon on the tower top
		PlanetShapes::Lathe(G, FVector(TowerX, 0.f, 1590.f), { FVector2D(0.f, 0.f), FVector2D(14.f, 4.f), FVector2D(16.f, 18.f), FVector2D(10.f, 30.f), FVector2D(0.f, 34.f) }, 12, Glow);
		UStaticMeshComponent* Lamps = RkComp(this, Root, G.Build(this, TEXT("SM_RocketPadLights"), GlowMat, false), LampMID, TEXT("RocketPadLights"), false);
		Lamps->SetCastShadow(false);
	}

	// ---- The launch tower: a red lattice with a deck on top and a crew arm reaching to the cabin ----
	{
		B M;
		const float H = 1540.f, Hw = 150.f;
		const FVector C(TowerX, 0.f, 0.f);
		const FVector Corners[4] = { C + FVector(-Hw, -Hw, 0.f), C + FVector(Hw, -Hw, 0.f), C + FVector(Hw, Hw, 0.f), C + FVector(-Hw, Hw, 0.f) };
		RkBox(M, C + FVector(0.f, 0.f, -40.f), FVector(Hw + 50.f, Hw + 50.f, 70.f), FQuat::Identity, ConcreteDk);   // footing
		for (int32 i = 0; i < 4; ++i) PlanetShapes::Tube(M, { Corners[i] + FVector(0, 0, 20.f), Corners[i] + FVector(0, 0, H) }, 12.f, 6, Red);
		const int32 Levels = 6;
		for (int32 L = 0; L <= Levels; ++L)
		{
			const float Z0 = 30.f + (H - 30.f) * L / Levels;
			const FLinearColor Col = (L % 2) ? White : Red;
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector A = Corners[i] + FVector(0, 0, Z0), Bn = Corners[(i + 1) % 4] + FVector(0, 0, Z0);
				PlanetShapes::Tube(M, { A, Bn }, 6.f, 5, Col);
				if (L < Levels)
				{
					const float Z1 = 30.f + (H - 30.f) * (L + 1) / Levels;
					// X braces on every face
					PlanetShapes::Tube(M, { A, Corners[(i + 1) % 4] + FVector(0, 0, Z1) }, 4.f, 4, RedDk);
					PlanetShapes::Tube(M, { Bn, Corners[i] + FVector(0, 0, Z1) }, 4.f, 4, RedDk);
				}
			}
		}
		RkBox(M, C + FVector(0.f, 0.f, H + 8.f), FVector(Hw + 40.f, Hw + 40.f, 8.f), FQuat::Identity, Steel);   // top deck
		// a floodlight box on the deck, aimed at the pad
		RkBox(M, C + FVector(Hw + 20.f, 0.f, H + 50.f), FVector(20.f, 60.f, 30.f), FQuat(FVector::RightVector, FMath::DegreesToRadians(-20.f)), Dark);
		RkComp(this, Root, M.Build(this, TEXT("SM_RocketTower"), VertexMat, true), VertexMat, TEXT("RocketTower"), true);

		// The crew arm (looks only, so it never gets in the rocket's way)
		B A;
		const float ArmZ = CabinZ - 40.f, X0 = TowerX + Hw, X1 = -BodyR - 18.f;
		RkBox(A, FVector((X0 + X1) * 0.5f, 0.f, ArmZ), FVector((X1 - X0) * 0.5f, 45.f, 6.f), FQuat::Identity, Steel);
		for (const float S : { -1.f, 1.f })
		{
			PlanetShapes::Tube(A, { FVector(X0, S * 42.f, ArmZ + 100.f), FVector(X1, S * 42.f, ArmZ + 100.f) }, 3.f, 4, White);
			for (int32 k = 0; k <= 4; ++k)
			{
				const float X = FMath::Lerp(X0, X1, k / 4.f);
				PlanetShapes::Tube(A, { FVector(X, S * 42.f, ArmZ), FVector(X, S * 42.f, ArmZ + 100.f) }, 2.5f, 4, White);
			}
		}
		// the little white room at the end, against the cabin door
		RkBox(A, FVector(X1 - 30.f, 0.f, ArmZ + 110.f), FVector(30.f, 58.f, 105.f), FQuat::Identity, White);
		// truss under the arm
		PlanetShapes::Tube(A, { FVector(X0, 0.f, ArmZ - 160.f), FVector(X1 + 60.f, 0.f, ArmZ - 6.f) }, 6.f, 5, RedDk);
		RkComp(this, Root, A.Build(this, TEXT("SM_RocketArm"), VertexMat, false), VertexMat, TEXT("RocketArm"), false);
	}

	// ---- The console: a pedestal with a slanted status screen, facing the way you walk up ----
	{
		B M;
		const float Tilt = FMath::DegreesToRadians(40.f);
		const FVector N(FMath::Cos(Tilt), 0.f, FMath::Sin(Tilt));        // the screen's facing
		const FVector U(-FMath::Sin(Tilt), 0.f, FMath::Cos(Tilt));       // up along the screen
		const FQuat Q(FVector::RightVector, -Tilt);
		const FVector Ctr(ConsoleX, 0.f, 116.f);
		RkBox(M, FVector(ConsoleX - 4.f, 0.f, 52.f), FVector(26.f, 46.f, 54.f), FQuat::Identity, White);
		RkBox(M, FVector(ConsoleX - 4.f, 0.f, 4.f), FVector(38.f, 56.f, 6.f), FQuat::Identity, Dark);
		RkBox(M, Ctr - N * 5.f, FVector(5.f, 52.f, 34.f), Q, Dark);
		RkComp(this, Root, M.Build(this, TEXT("SM_RocketConsole"), VertexMat, true), VertexMat, TEXT("RocketConsole"), true);

		ScreenRT = UKismetRenderingLibrary::CreateRenderTarget2D(this, 640, 400, RTF_RGBA8_SRGB, FLinearColor::Black, false);
		ScreenMID = UMaterialInstanceDynamic::Create(BoardMat, this);
		ScreenMID->SetTextureParameterValue(TEXT("Tex"), ScreenRT);
		ScreenMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.03f, 0.03f, 0.03f));
		ScreenMID->SetScalarParameterValue(TEXT("Roughness"), 0.85f);
		ScreenMID->SetScalarParameterValue(TEXT("Specular"), 0.02f);
		ScreenMID->SetScalarParameterValue(TEXT("SkyOcclusion"), 1.f);
		ScreenMID->SetScalarParameterValue(TEXT("EmissiveStrength"), 2.5f);
		const float HW = 46.f, HH = 28.75f;
		const FVector Y = FVector::RightVector, S0 = Ctr + N * 0.6f;
		B Qd;
		Qd.AddQuadUV(S0 + Y * HW + U * HH, S0 - Y * HW + U * HH, S0 - Y * HW - U * HH, S0 + Y * HW - U * HH,
			FVector2f(0.f, 0.f), FVector2f(1.f, 0.f), FVector2f(1.f, 1.f), FVector2f(0.f, 1.f), N, FLinearColor::White);
		UStaticMeshComponent* Screen = RkComp(this, Root, Qd.Build(this, TEXT("SM_RocketScreen"), BoardMat, false), ScreenMID, TEXT("RocketScreen"), false);
		Screen->SetCastShadow(false);
		AddFocusBox(Root, FVector(ConsoleX, 0.f, 80.f), FVector(50.f, 62.f, 80.f));
	}
	// Aiming at the pad (or the rocket on it) works too
	AddFocusBox(Root, FVector(0.f, 0.f, 520.f), FVector(220.f, 220.f, 500.f));

	Flood = NewObject<UPointLightComponent>(this, TEXT("RocketFlood"));
	Flood->SetupAttachment(Root);
	Flood->SetRelativeLocation(FVector(TowerX + 260.f, 0.f, 1450.f));
	Flood->SetLightColor(FLinearColor(1.f, 0.93f, 0.8f));
	Flood->SetAttenuationRadius(2600.f);
	Flood->SetCastShadows(false);
	Flood->SetIntensity(0.f);
	Flood->RegisterComponent();

	Beacon = NewObject<UPointLightComponent>(this, TEXT("RocketBeacon"));
	Beacon->SetupAttachment(Root);
	Beacon->SetRelativeLocation(FVector(TowerX, 0.f, 1640.f));
	Beacon->SetLightColor(FLinearColor(1.f, 0.2f, 0.1f));
	Beacon->SetAttenuationRadius(900.f);
	Beacon->SetCastShadows(false);
	Beacon->SetIntensity(0.f);
	Beacon->RegisterComponent();
	DrawScreen();
}

void APlanetRocketStation::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	const float Night = Planet ? Planet->GetNightAmount() : 0.f;
	const bool bBusy = Rocket.IsValid() && Rocket->IsBusy();
	// The pad lights pulse while the rocket is on its way, and glow softly otherwise
	const float Pulse = bBusy ? 0.55f + 0.45f * FMath::Sin(Time * 6.f) : 0.85f + 0.15f * FMath::Sin(Time * 1.6f);
	if (LampMID) LampMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.5f, 0.18f) * FMath::Lerp(1.6f, 4.f, Night) * Pulse);
	if (Flood) Flood->SetIntensity(Night * 2200.f);
	if (Beacon) Beacon->SetIntensity((FMath::Fmod(Time, 1.4f) < 0.18f ? 1.f : 0.f) * FMath::Lerp(60.f, 260.f, Night));
	if (ScreenMID) ScreenMID->SetScalarParameterValue(TEXT("EmissiveStrength"), FMath::Lerp(3.f, 1.4f, Night));
	ScreenTimer -= DeltaSeconds;
	if (ScreenTimer <= 0.f)
	{
		ScreenTimer = 0.25f;
		DrawScreen();
	}
}

void APlanetRocketStation::DrawScreen()
{
	using namespace PlanetRocketDetail;
	if (!ScreenRT) return;
	UCanvas* C = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, ScreenRT, C, Size, Ctx);
	if (!C) return;
	const float W = Size.X, H = Size.Y;
	const FLinearColor InkC(0.94f, 0.97f, 1.f), SoftC(0.65f, 0.76f, 0.88f), Warm(1.f, 0.62f, 0.3f), Ok(0.45f, 0.95f, 0.6f);
	RkFill(C, FVector2D(0.f, 0.f), Size, FLinearColor(0.035f, 0.05f, 0.09f, 1.f));
	RkFill(C, FVector2D(0.f, 0.f), FVector2D(W, 74.f), FLinearColor(0.85f, 0.32f, 0.14f, 1.f));
	RkText(C, FVector2D(28.f, 14.f), GetStationName(), RkFont(34.f, true), FLinearColor::White);

	const APlanetRocket* Rk = Rocket.Get();
	if (Rk && Rk->IsBusy() && Rk->GetDestination())
	{
		const APlanetRocketStation* O = Rk->GetDestination() == this ? Rk->GetStation() : Rk->GetDestination();
		const float Km = O ? FVector::Dist(GetActorLocation(), O->GetActorLocation()) / 100000.f : 0.f;
		RkText(C, FVector2D(28.f, 96.f), FString::Printf(TEXT("航线  %s  %.1f 公里"), Rk->GetDestination() == this ? TEXT("←") : TEXT("→"), Km), RkFont(26.f), SoftC);
	}
	else
	{
		FString List;
		for (const APlanetRocketStation* O : Destinations()) if (O && O->GetPlanet()) List += (List.IsEmpty() ? TEXT("") : TEXT(" · ")) + O->GetPlanet()->GetPlanetName();
		RkText(C, FVector2D(28.f, 96.f), FString::Printf(TEXT("可去：%s"), *List), RkFont(24.f), SoftC);
	}

	const APlanetRocket* R = Rocket.Get();
	FString Status = TEXT("火箭未就位");
	FLinearColor StatusCol = SoftC;
	FString Hint;
	if (R)
	{
		Status = R->Describe();
		if (R->IsParkedAt(this)) { StatusCol = Ok; Hint = TEXT("按 E 选择目的地"); }
		else if (R->IsBusy()) { StatusCol = Warm; Hint = R->GetDestination() == this ? TEXT("火箭正在飞来") : TEXT("请等火箭降落"); }
		else { StatusCol = Warm; Hint = TEXT("按 E 呼叫火箭"); }
	}
	RkText(C, FVector2D(28.f, 150.f), Status, RkFont(34.f, true), StatusCol);
	const float P = R ? R->GetTripProgress() : -1.f;
	if (P >= 0.f)
	{
		RkFill(C, FVector2D(28.f, 214.f), FVector2D(W - 56.f, 16.f), FLinearColor(1.f, 1.f, 1.f, 0.14f));
		RkFill(C, FVector2D(28.f, 214.f), FVector2D((W - 56.f) * P, 16.f), FLinearColor(1.f, 0.6f, 0.25f, 1.f));
	}
	RkText(C, FVector2D(28.f, 256.f), TEXT("可回收火箭 · 每程 30 – 40 秒"), RkFont(24.f), SoftC);
	if (!Hint.IsEmpty()) RkText(C, FVector2D(W * 0.5f, H - 74.f), Hint, RkFont(32.f, true), InkC, 0.5f);
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Ctx);
}

FString APlanetRocketStation::GetUsePrompt(const APlanetCharacter* By) const
{
	const APlanetRocket* R = Rocket.Get();
	if (!R || Destinations().Num() == 0) return FString();
	if (R->IsParkedAt(this)) return TEXT("乘火箭出发（选择星球）");
	if (R->IsBusy()) return R->GetDestination() == this ? TEXT("火箭正在飞来…") : TEXT("火箭飞行中…");
	const APlanetRocketStation* At = R->GetStation();
	return FString::Printf(TEXT("呼叫火箭（它停在%s）"), At && At->GetPlanet() ? *At->GetPlanet()->GetPlanetName() : TEXT("别处"));
}

void APlanetRocketStation::Use(APlanetCharacter* By)
{
	APlanetRocket* R = Rocket.Get();
	if (!R || !By || Destinations().Num() == 0) return;
	if (R->IsParkedAt(this))
	{
		By->OpenRocketPanel(this);
	}
	else if (R->IsBusy())
	{
		By->Toast(R->GetDestination() == this ? TEXT("火箭正在飞来，看天上！") : TEXT("火箭还在路上，等它降落再说"));
	}
	else
	{
		const APlanetRocketStation* At = R->GetStation();
		if (R->Launch(nullptr, this))
		{
			By->Toast(FString::Printf(TEXT("已呼叫火箭：它从%s飞过来，大约 %.0f 秒"), At && At->GetPlanet() ? *At->GetPlanet()->GetPlanetName() : TEXT("别处"),
				At ? At->RideSecondsTo(this) : 30.f));
		}
	}
}

// ==========================================================================================
// The rocket
// ==========================================================================================

APlanetRocket::APlanetRocket()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

void APlanetRocket::Init(APlanetRocketStation* At)
{
	Build();
	Park(At);
}

void APlanetRocket::Build()
{
	using namespace PlanetRocketDetail;
	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* GlowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* LitMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Lit.M_Lit"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	FRandomStream Rng(5150);
	const FLinearColor White = B::VC(238, 238, 234), Soot = B::VC(70, 66, 62), SootLt = B::VC(150, 146, 140);
	const FLinearColor Black = B::VC(30, 30, 34), Metal = B::VC(66, 64, 62), Fin = B::VC(84, 86, 90), Stripe = B::VC(214, 84, 46), Carbon = B::VC(40, 42, 46);

	// ---- Body: engine bell, sooty tail, white tank, black interstage with grid fins, cabin, nose ----
	{
		B M;
		PlanetShapes::Lathe(M, FVector::ZeroVector, { FVector2D(60.f, 70.f), FVector2D(52.f, 92.f), FVector2D(40.f, 116.f), FVector2D(30.f, 130.f) }, 20, Metal, false, false);
		PlanetShapes::Lathe(M, FVector::ZeroVector, { FVector2D(70.f, 124.f), FVector2D(BodyR + 4.f, 130.f), FVector2D(BodyR + 4.f, 142.f) }, 32, Black, true, false);
		const TArray<FVector2D> Tank = { FVector2D(BodyR, 142.f), FVector2D(BodyR, 210.f), FVector2D(BodyR, 320.f), FVector2D(BodyR, 600.f), FVector2D(BodyR, 614.f), FVector2D(BodyR, 780.f),
			FVector2D(BodyR, 870.f), FVector2D(BodyR, 1000.f) };
		PlanetShapes::Lathe(M, FVector::ZeroVector, Tank, 32, [&](int32 i)
		{
			switch (i) { case 0: return Soot; case 1: return SootLt; case 3: return Stripe; case 5: return Black; default: return White; }
		}, false, false);
		PlanetShapes::Lathe(M, FVector::ZeroVector, { FVector2D(BodyR, 1000.f), FVector2D(104.f, 1060.f), FVector2D(92.f, 1120.f), FVector2D(74.f, 1180.f), FVector2D(50.f, 1234.f),
			FVector2D(26.f, 1272.f), FVector2D(8.f, 1294.f), FVector2D(0.f, 1300.f) }, 32, [&](int32 i) { return i >= 5 ? Black : White; }, false, false);
		// Grid fins on the interstage, standing out like little waffles
		for (int32 k = 0; k < 4; ++k)
		{
			const float A = FMath::DegreesToRadians(45.f + 90.f * k);
			const FQuat Q(FVector::UpVector, A);
			const FVector Out = Q.RotateVector(FVector::ForwardVector);
			const FVector C = Out * (BodyR + 40.f) + FVector(0.f, 0.f, 828.f);
			RkBox(M, C, FVector(38.f, 40.f, 5.f), Q, Fin);   // drawn as a plate first; the lattice is cut by dark bars
			for (int32 g = -1; g <= 1; ++g)
			{
				RkBox(M, C + Q.RotateVector(FVector(g * 19.f, 0.f, 0.f)), FVector(1.5f, 40.5f, 5.5f), Q, Carbon);
				RkBox(M, C + Q.RotateVector(FVector(0.f, g * 20.f, 0.f)), FVector(38.5f, 1.5f, 5.5f), Q, Carbon);
			}
			RkBox(M, Out * (BodyR + 2.f) + FVector(0.f, 0.f, 828.f), FVector(4.f, 10.f, 10.f), Q, Carbon);
		}
		// Hatch outline on the cabin, facing the crew arm (-X)
		RkBox(M, FVector(-BodyR - 0.6f, 0.f, CabinZ + 5.f), FVector(0.6f, 34.f, 52.f), FQuat::Identity, B::VC(200, 200, 196));
		Body = RkComp(this, Root, M.Build(this, TEXT("SM_Rocket"), VertexMat, true), VertexMat, TEXT("RocketBody"), true);
	}

	// ---- The cabin's ring of windows ----
	{
		B G;
		for (int32 k = 0; k < 10; ++k)
		{
			const float A = 2.f * PI * (k + 0.5f) / 10.f;
			const FQuat Q(FVector::UpVector, A);
			if (FMath::Abs(FMath::UnwindRadians(A - PI)) < 0.4f) continue;   // the hatch side
			RkBox(G, Q.RotateVector(FVector(BodyR + 0.4f, 0.f, CabinZ + 30.f)), FVector(1.f, 13.f, 17.f), Q, FLinearColor::White);
		}
		WindowMID = UMaterialInstanceDynamic::Create(GlowMat, this);
		WindowMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.82f, 0.55f));
		Windows = RkComp(this, Root, G.Build(this, TEXT("SM_RocketWindows"), GlowMat, false), WindowMID, TEXT("RocketWindows"), false);
		Windows->SetCastShadow(false);
	}

	// ---- Legs: a carbon strut with a fairing and a foot, hinged at the tail ----
	{
		B M;
		PlanetShapes::Tube(M, { FVector(0.f, 0.f, 0.f), FVector(0.f, 0.f, -LegLen) }, 9.f, 6, Carbon);
		RkBox(M, FVector(7.f, 0.f, -LegLen * 0.48f), FVector(3.f, 17.f, LegLen * 0.46f), FQuat::Identity, Carbon);
		RkBox(M, FVector(10.5f, 0.f, -LegLen * 0.48f), FVector(0.6f, 6.f, LegLen * 0.4f), FQuat::Identity, White);
		PlanetShapes::Lathe(M, FVector(0.f, 0.f, -LegLen), { FVector2D(0.f, -10.f), FVector2D(24.f, -7.f), FVector2D(24.f, 2.f), FVector2D(10.f, 8.f) }, 12, Metal, false, true);
		UStaticMesh* LegMesh = M.Build(this, TEXT("SM_RocketLeg"), VertexMat, false);
		for (int32 k = 0; k < 4; ++k)
		{
			UStaticMeshComponent* L = RkComp(this, Root, LegMesh, VertexMat, TEXT("RocketLeg"), false);
			const float A = FMath::DegreesToRadians(45.f + 90.f * k);
			L->SetRelativeLocation(FVector(FMath::Cos(A) * HingeR, FMath::Sin(A) * HingeR, HingeZ));
			Legs.Add(L);
		}
	}

	// ---- Engine flame: an outer orange cone and a white-hot core, with a light ----
	{
		FlameMID = UMaterialInstanceDynamic::Create(GlowMat, this);
		CoreMID = UMaterialInstanceDynamic::Create(GlowMat, this);
		FlameMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.42f, 0.1f));
		FlameMID->SetScalarParameterValue(TEXT("Intensity"), 9.f);
		CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.88f, 0.62f));
		CoreMID->SetScalarParameterValue(TEXT("Intensity"), 22.f);
		B F;
		PlanetShapes::Lathe(F, FVector::ZeroVector, { FVector2D(0.f, -680.f), FVector2D(22.f, -520.f), FVector2D(44.f, -300.f), FVector2D(56.f, -110.f), FVector2D(52.f, -20.f), FVector2D(42.f, 0.f) }, 16, FLinearColor::White, false, true);
		Flame = RkComp(this, Root, F.Build(this, TEXT("SM_RocketFlame"), GlowMat, false), FlameMID, TEXT("RocketFlame"), false);
		B K;
		PlanetShapes::Lathe(K, FVector::ZeroVector, { FVector2D(0.f, -320.f), FVector2D(16.f, -220.f), FVector2D(28.f, -90.f), FVector2D(28.f, 0.f) }, 12, FLinearColor::White, false, true);
		FlameCore = RkComp(this, Root, K.Build(this, TEXT("SM_RocketFlameCore"), GlowMat, false), CoreMID, TEXT("RocketFlameCore"), false);
		for (UStaticMeshComponent* C : { Flame.Get(), FlameCore.Get() })
		{
			C->SetRelativeLocation(FVector(0.f, 0.f, 72.f));
			C->SetCastShadow(false);
		}
		FlameLight = NewObject<UPointLightComponent>(this, TEXT("RocketFlameLight"));
		FlameLight->SetupAttachment(Root);
		FlameLight->SetRelativeLocation(FVector(0.f, 0.f, -180.f));
		FlameLight->SetLightColor(FLinearColor(1.f, 0.55f, 0.25f));
		FlameLight->SetAttenuationRadius(3200.f);
		FlameLight->SetCastShadows(false);
		FlameLight->RegisterComponent();
	}

	// ---- Smoke and dust: puffs in world space, rolling out over the pad ----
	{
		B M;
		M.AddBlob(FVector::ZeroVector, FVector(50.f), 2, 0.08f, Rng, [](const FVector&) { return FLinearColor::White; });
		Smoke = NewObject<UInstancedStaticMeshComponent>(this, TEXT("RocketSmoke"), RF_Transient);
		Smoke->SetupAttachment(Root);
		Smoke->SetUsingAbsoluteLocation(true);
		Smoke->SetUsingAbsoluteRotation(true);
		Smoke->SetUsingAbsoluteScale(true);
		Smoke->SetMobility(EComponentMobility::Movable);
		Smoke->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Smoke->SetCanEverAffectNavigation(false);
		Smoke->SetCastShadow(false);
		Smoke->SetStaticMesh(M.Build(this, TEXT("SM_RocketPuff"), VertexMat, false));
		SmokeMID = UMaterialInstanceDynamic::Create(LitMat, this);
		SmokeMID->SetScalarParameterValue(TEXT("Roughness"), 1.f);
		SmokeMID->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Smoke->SetMaterial(0, SmokeMID);
		SetSmokeColor(FLinearColor(0.9f, 0.9f, 0.88f));
		Smoke->RegisterComponent();
		Smoke->SetWorldLocationAndRotation(FVector::ZeroVector, FQuat::Identity);
	}
	SetFlame(0.f);
}

void APlanetRocket::SetSmokeColor(const FLinearColor& Col)
{
	if (!SmokeMID || SmokeCol.Equals(Col)) return;
	SmokeCol = Col;
	// It is opaque, so it glows a little of its own colour: never a black lump against the light
	SmokeMID->SetVectorParameterValue(TEXT("Color"), Col);
	SmokeMID->SetVectorParameterValue(TEXT("Emissive"), Col * 0.45f);
}

void APlanetRocket::EndPlay(const EEndPlayReason::Type Reason)
{
	if (RideCam) RideCam->Destroy();
	RideCam = nullptr;
	Super::EndPlay(Reason);
}

void APlanetRocket::Park(APlanetRocketStation* At)
{
	State = EState::Parked;
	T = 0.f;
	Station = At;
	Target = nullptr;
	if (!At) return;
	for (APlanetRocketStation* S : APlanetRocketStation::AllStations(this)) if (S) S->Rocket = this;
	At->Rocket = this;
	SetActorLocationAndRotation(At->GetPadPoint(), FRotationMatrix::MakeFromZX(At->GetUp(), At->GetActorForwardVector()).ToQuat());
	SetLegs(1.f);
	SetFlame(0.f);
}

void APlanetRocket::SetLegs(float Deploy)
{
	using namespace PlanetRocketDetail;
	LegDeploy = Deploy;
	const float E = FMath::InterpEaseInOut(0.f, 1.f, FMath::Clamp(Deploy, 0.f, 1.f), 2.f);
	const float Ang = FMath::DegreesToRadians(FMath::Lerp(LegIn, LegOut, E));
	for (int32 k = 0; k < Legs.Num(); ++k)
	{
		const float A = FMath::DegreesToRadians(45.f + 90.f * k);
		// local X points out from the body; a negative turn about Y swings the strut from straight down outwards and up
		if (Legs[k]) Legs[k]->SetRelativeRotation(FQuat(FVector::UpVector, A) * FQuat(FVector::RightVector, -Ang));
	}
}

void APlanetRocket::SetFlame(float Thrust)
{
	FlameNow = Thrust;
	const bool bOn = Thrust > 0.02f;
	const float Flicker = 0.92f + 0.08f * FMath::Sin(T * 47.f) + 0.04f * FMath::Sin(T * 113.f);
	for (UStaticMeshComponent* C : { Flame.Get(), FlameCore.Get() })
	{
		if (!C) continue;
		C->SetVisibility(bOn);
		C->SetRelativeScale3D(FVector(FMath::Lerp(0.6f, 1.f, Thrust) * (1.f + 0.05f * FMath::Sin(T * 61.f)), FMath::Lerp(0.6f, 1.f, Thrust), FMath::Max(Thrust, 0.05f) * Flicker));
	}
	if (FlameLight)
	{
		FlameLight->SetVisibility(bOn);
		FlameLight->SetIntensity(Thrust * 60000.f * Flicker);
	}
}

float APlanetRocket::GetTripProgress() const
{
	const float Total = CountdownTime + FlightTime + SettleTime;
	switch (State)
	{
	case EState::Countdown: return T / Total;
	case EState::Flight:    return (CountdownTime + T) / Total;
	case EState::Settle:    return (CountdownTime + FlightTime + T) / Total;
	default:                return -1.f;
	}
}

FString APlanetRocket::Describe() const
{
	auto NameOf = [](const APlanetRocketStation* S) { return S && S->GetPlanet() ? S->GetPlanet()->GetPlanetName() : FString(TEXT("?")); };
	switch (State)
	{
	case EState::Countdown: return FString::Printf(TEXT("倒计时 %d · 飞往%s"), FMath::CeilToInt(CountdownTime - T), *NameOf(Target.Get()));
	case EState::Flight:    return FString::Printf(TEXT("飞往%s · %d%%"), *NameOf(Target.Get()), FMath::RoundToInt(100.f * GetTripProgress()));
	case EState::Settle:    return FString::Printf(TEXT("已降落在%s"), *NameOf(Target.Get()));
	default:                return FString::Printf(TEXT("火箭停在%s"), *NameOf(Station.Get()));
	}
}

bool APlanetRocket::Launch(APlanetCharacter* InRider, APlanetRocketStation* To)
{
	using namespace PlanetRocketDetail;
	APlanetRocketStation* From = Station.Get();
	if (State != EState::Parked || !From || !To || To == From) return false;
	Target = To;

	// The path: straight up off the pad, a long arc through space, and straight down onto the other pad
	P0 = From->GetPadPoint();
	P3 = To->GetPadPoint();
	const float D = FVector::Dist(P0, P3);
	P1 = P0 + From->GetUp() * D * 0.42f;
	P2 = P3 + To->GetUp() * D * 0.42f;
	// Swing wide of any planet in the way (the middle of the arc, not the pads at either end)
	const TArray<APlanetWorld*> Worlds = APlanetWorld::AllPlanets(this);
	for (int32 Pass = 0; Pass < 8; ++Pass)
	{
		float Worst = 0.f;
		FVector Push = FVector::ZeroVector;
		for (int32 i = 10; i <= 246; i += 4)
		{
			const FVector Pt = RkBez(P0, P1, P2, P3, i / 256.f);
			for (const APlanetWorld* W : Worlds)
			{
				if (!W) continue;
				const FVector Off = Pt - W->GetPlanetCenter();
				const float Need = W->GetRadius() + 6000.f - float(Off.Size());
				if (Need > Worst) { Worst = Need; Push = Off.GetSafeNormal() * Need * 1.6f; }
			}
		}
		if (Worst <= 0.f) break;
		P1 += Push;
		P2 += Push;
	}
	PlaneN = FVector::CrossProduct(From->GetUp(), P3 - P0).GetSafeNormal();
	if (PlaneN.IsNearlyZero()) PlaneN = From->GetActorRightVector();
	constexpr int32 N = 256;
	LenTable.SetNum(N + 1);
	LenTable[0] = 0.f;
	FVector Prev = P0;
	for (int32 i = 1; i <= N; ++i)
	{
		const FVector Pt = RkBez(P0, P1, P2, P3, float(i) / N);
		LenTable[i] = LenTable[i - 1] + FVector::Dist(Prev, Pt);
		Prev = Pt;
	}
	FlightTime = FlightSecondsFor(LenTable.Last());
	ParkQ = GetActorQuat();
	EndQ = FRotationMatrix::MakeFromZX(To->GetUp(), To->GetActorForwardVector()).ToQuat();
	{
		// How close the path passes to either planet's ground, for the log
		float Clear = BIG_NUMBER;
		for (int32 i = 8; i <= N - 8; i += 4)
		{
			const FVector Pt = RkBez(P0, P1, P2, P3, float(i) / N);
			for (const APlanetWorld* W : Worlds)
			{
				if (W) Clear = FMath::Min(Clear, float(FVector::Dist(Pt, W->GetPlanetCenter()) - W->GetRadius()));
			}
		}
		UE_LOG(LogTemp, Log, TEXT("Rocket: %s -> %s, path %.0f m in %.0f s, closest to the ground mid-flight %.0f m%s"), *From->GetStationName(), *To->GetStationName(),
			LenTable.Last() / 100.f, FlightTime, Clear / 100.f, InRider ? TEXT(", with you aboard") : TEXT(", empty"));
	}

	State = EState::Countdown;
	T = 0.f;
	SaidCount = -1;
	Rider = InRider;
	if (InRider)
	{
		if (!RideCam)
		{
			FActorSpawnParameters SP;
			SP.ObjectFlags |= RF_Transient;
			RideCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, SP);
			if (RideCam)
			{
				RideCam->GetCameraComponent()->SetFieldOfView(62.f);
				RideCam->GetCameraComponent()->bConstrainAspectRatio = false;
			}
		}
		InRider->BoardRocket(this);
		TickCamera(0.f, 0.f);
		if (APlayerController* PC = Cast<APlayerController>(InRider->GetController()))
		{
			if (RideCam) PC->SetViewTargetWithBlend(RideCam, 1.2f, VTBlend_Cubic);
		}
		InRider->Toast(FString::Printf(TEXT("已登上火箭，前往%s"), *To->GetPlanet()->GetPlanetName()));
	}
	return true;
}

FVector APlanetRocket::PathAt(float S) const
{
	using namespace PlanetRocketDetail;
	if (LenTable.Num() < 2) return GetActorLocation();
	const float Want = FMath::Clamp(S, 0.f, 1.f) * LenTable.Last();
	int32 Lo = 0, Hi = LenTable.Num() - 1;
	while (Hi - Lo > 1)
	{
		const int32 Mid = (Lo + Hi) / 2;
		if (LenTable[Mid] < Want) Lo = Mid; else Hi = Mid;
	}
	const float Seg = LenTable[Hi] - LenTable[Lo];
	const float U = (Lo + (Seg > 0.f ? (Want - LenTable[Lo]) / Seg : 0.f)) / (LenTable.Num() - 1);
	return RkBez(P0, P1, P2, P3, U);
}

FVector APlanetRocket::TangentAt(float S) const
{
	const FVector A = PathAt(FMath::Max(S - 0.002f, 0.f)), Bp = PathAt(FMath::Min(S + 0.002f, 1.f));
	const FVector D = (Bp - A).GetSafeNormal();
	return D.IsNearlyZero() ? GetActorUpVector() : D;
}

void APlanetRocket::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	T += DeltaSeconds;
	const float Night = Station.IsValid() && Station->GetPlanet() ? Station->GetPlanet()->GetNightAmount() : 0.f;
	if (WindowMID) WindowMID->SetScalarParameterValue(TEXT("Intensity"), FMath::Lerp(0.8f, 4.f, Night));

	switch (State)
	{
	case EState::Parked:
		SetFlame(0.f);
		break;
	case EState::Countdown:
	{
		const int32 Left = FMath::CeilToInt(CountdownTime - T);
		if (Rider.IsValid() && Left != SaidCount && Left >= 1 && Left <= 3)
		{
			Rider->Toast(FString::Printf(TEXT("倒计时 %d"), Left));
			PlanetAudio::Play2D(this, TEXT("Click"), 0.7f, 0.7f);
		}
		SaidCount = Left;
		// The engine lights a moment before liftoff
		const float Ignite = FMath::SmoothStep(CountdownTime - 1.4f, CountdownTime - 0.2f, T);
		SetFlame(Ignite * 0.95f);
		TickCamera(DeltaSeconds, 0.f);
		if (T >= CountdownTime)
		{
			State = EState::Flight;
			T = 0.f;
			if (Rider.IsValid()) Rider->Toast(TEXT("点火，升空！"));
			PlanetAudio::Play(this, TEXT("RocketLaunch"), GetActorLocation(), 1.f, 1.f, 30000.f);
		}
		break;
	}
	case EState::Flight:
		TickFlight(DeltaSeconds);
		break;
	case EState::Settle:
		SetFlame(1.f - FMath::SmoothStep(0.f, 0.5f, T));
		TickCamera(DeltaSeconds, 1.f);
		if (T >= SettleTime) Arrive();
		break;
	}
	TickSmoke(DeltaSeconds);
	// the engine roars while it burns
	if (!RoarLoop && FlameNow > 0.02f) RoarLoop = PlanetAudio::MakeLoop(GetRootComponent(), TEXT("Rocket"), 30000.f);
	PlanetAudio::DriveLoop(RoarLoop, FlameNow * 0.8f, 0.85f + 0.25f * FlameNow, DeltaSeconds, 3.f);
}

void APlanetRocket::TickFlight(float DeltaSeconds)
{
	const float Tau = FMath::Clamp(T / FlightTime, 0.f, 1.f);
	// Slow off the pad, fast through space, slowing all the way down to touch the other pad gently
	const float S = FMath::InterpEaseInOut(0.f, 1.f, Tau, 2.2f);
	const FVector Pos = PathAt(S);
	const FVector Tan = TangentAt(S);
	// Nose along the way it goes; halfway it flips over to fall tail-first and land on its engine
	const float Flip = FMath::SmoothStep(0.46f, 0.62f, Tau);
	const FVector Dir = FQuat(PlaneN, PI * Flip).RotateVector(Tan);
	FQuat Q = FRotationMatrix::MakeFromZX(Dir, PlaneN).ToQuat();
	if (Tau < 0.07f) Q = FQuat::Slerp(ParkQ, Q, FMath::SmoothStep(0.f, 0.07f, Tau));
	if (Tau > 0.9f) Q = FQuat::Slerp(Q, EndQ, FMath::SmoothStep(0.9f, 1.f, Tau));
	SetActorLocationAndRotation(Pos, Q);

	SetLegs(Tau < 0.5f ? 1.f - FMath::SmoothStep(0.03f, 0.12f, Tau) : FMath::SmoothStep(0.84f, 0.94f, Tau));
	const float Ascent = 1.f - FMath::SmoothStep(0.25f, 0.3f, Tau);
	const float Landing = FMath::SmoothStep(0.64f, 0.69f, Tau) * FMath::Lerp(1.f, 0.7f, FMath::SmoothStep(0.97f, 1.f, Tau));
	SetFlame(FMath::Max(Ascent, Landing));

	if (Rider.IsValid())
	{
		const int32 Stage = Tau < 0.3f ? 0 : Tau < 0.46f ? 1 : Tau < 0.64f ? 2 : Tau < 0.84f ? 3 : 4;
		if (Stage != SaidCount - 10)
		{
			SaidCount = Stage + 10;
			static const TCHAR* Lines[] = { nullptr, TEXT("发动机关机，滑行穿过太空"), TEXT("翻转：尾部朝前准备降落"), TEXT("再次点火减速"), TEXT("展开着陆腿") };
			if (Lines[Stage]) Rider->Toast(Lines[Stage]);
		}
	}
	TickCamera(DeltaSeconds, Tau);

	if (T >= FlightTime)
	{
		SetActorLocationAndRotation(P3, EndQ);
		SetLegs(1.f);
		State = EState::Settle;
		T = 0.f;
		if (Rider.IsValid()) Rider->Toast(TEXT("着陆成功！"));
	}
}

void APlanetRocket::TickCamera(float DeltaSeconds, float Tau)
{
	APlanetRocketStation* A = Station.Get();
	APlanetRocketStation* Bs = Target.Get();
	if (!Rider.IsValid() || !RideCam || !A || !Bs) return;
	const FVector Mid = GetActorLocation() + GetActorUpVector() * 620.f;
	// A shot from beside the pad for the countdown and liftoff, a chase camera through space, and a shot from beside the other pad for the landing
	const FVector LaunchPos = A->GetActorLocation() + A->GetActorForwardVector() * 2400.f + A->GetActorRightVector() * 1200.f + A->GetUp() * 260.f;
	const FVector LandPos = Bs->GetActorLocation() + Bs->GetActorForwardVector() * 2400.f - Bs->GetActorRightVector() * 1200.f + Bs->GetUp() * 260.f;
	const float S = LenTable.Num() > 1 ? FMath::InterpEaseInOut(0.f, 1.f, Tau, 2.2f) : 0.f;
	const FVector V = LenTable.Num() > 1 ? TangentAt(S) : A->GetUp();
	const FVector Lift = FVector::CrossProduct(PlaneN, V).GetSafeNormal();
	// after the flip the nose points back at the camera, so it hangs further off
	const float Back = 2600.f + 1800.f * FMath::SmoothStep(0.46f, 0.62f, Tau);
	const FVector Chase = GetActorLocation() - V * Back + PlaneN * 1100.f + Lift * 500.f;
	const float WLaunch = State == EState::Countdown ? 1.f : (State == EState::Flight ? 1.f - FMath::SmoothStep(0.05f, 0.17f, Tau) : 0.f);
	const float WLand = State == EState::Settle ? 1.f : (State == EState::Flight ? FMath::SmoothStep(0.8f, 0.9f, Tau) : 0.f);
	CamPos = FMath::Lerp(FMath::Lerp(Chase, LaunchPos, WLaunch), LandPos, WLand);
	// In the cruise, look a little ahead so the planet you are heading for is in the picture
	// (only on the way out: once it has flipped, keep the rocket itself in the middle)
	const float Cruise = (1.f - WLaunch) * (1.f - WLand) * (1.f - FMath::SmoothStep(0.44f, 0.6f, Tau));
	const FVector LookAt = Mid + V * (3500.f * Cruise);
	const float Over = FMath::SmoothStep(0.3f, 0.75f, Tau);
	FVector CamUp = (A->GetUp() * (1.f - Over) + Bs->GetUp() * Over).GetSafeNormal();
	if (CamUp.IsNearlyZero()) CamUp = Bs->GetUp();
	RideCam->SetActorLocationAndRotation(CamPos, FRotationMatrix::MakeFromXZ(LookAt - CamPos, CamUp).Rotator());
}

void APlanetRocket::Puff(const FVector& At, const FVector& Vel, float Size, float Life)
{
	FPuff P;
	P.Pos = At;
	P.Vel = Vel;
	P.Size = Size;
	P.Life = Life;
	if (Puffs.Num() >= 120)
	{
		// recycle the oldest
		int32 Oldest = 0;
		for (int32 i = 1; i < Puffs.Num(); ++i) if (Puffs[i].Age / Puffs[i].Life > Puffs[Oldest].Age / Puffs[Oldest].Life) Oldest = i;
		Puffs[Oldest] = P;
	}
	else Puffs.Add(P);
}

void APlanetRocket::TickSmoke(float DeltaSeconds)
{
	if (!Smoke) return;
	const float Thrust = Flame && Flame->IsVisible() ? FMath::Clamp(Flame->GetRelativeScale3D().Z, 0.f, 1.f) : 0.f;
	if (Thrust > 0.25f && State != EState::Parked)
	{
		// Which pad is under the flame, and how high above it the engine is
		const FVector Nozzle = GetActorLocation() + GetActorUpVector() * 70.f;
		for (APlanetRocketStation* S : { Station.Get(), Target.Get() })
		{
			if (!S) continue;
			const FVector Up = S->GetUp();
			const float Height = FVector::DotProduct(Nozzle - S->GetPadPoint(), Up);
			if (Height < -50.f || Height > 4500.f || FVector::VectorPlaneProject(Nozzle - S->GetPadPoint(), Up).Size() > 2000.f) continue;
			const float Near = 1.f - FMath::SmoothStep(300.f, 4500.f, Height);
			if (S->GetPlanet()) SetSmokeColor(S->GetPlanet()->GetDustColor());   // white steam at home, each planet's own dust elsewhere
			PuffTimer += DeltaSeconds * 34.f * Near * Thrust;
			FVector T1 = FVector::CrossProduct(Up, S->GetActorForwardVector()).GetSafeNormal(), T2 = FVector::CrossProduct(Up, T1);
			while (PuffTimer > 1.f)
			{
				PuffTimer -= 1.f;
				const float A = FMath::FRandRange(0.f, 2.f * PI);
				const FVector Out = T1 * FMath::Cos(A) + T2 * FMath::Sin(A);
				Puff(S->GetPadPoint() + Out * FMath::FRandRange(40.f, 160.f) + Up * 40.f, Out * FMath::FRandRange(500.f, 1100.f) * Near + Up * FMath::FRandRange(40.f, 220.f),
					FMath::FRandRange(1.f, 1.8f), FMath::FRandRange(2.4f, 4.f));
			}
		}
		// A short trail behind the engine on the way up
		const APlanetWorld* Under = APlanetWorld::FindNearest(this, Nozzle);
		const float Alt = Under ? FVector::Dist(Nozzle, Under->GetPlanetCenter()) - Under->GetRadius() : 0.f;
		if (State == EState::Flight && T < FlightTime * 0.3f && Alt < 60000.f && Alt > 1500.f && FMath::FRand() < DeltaSeconds * 14.f)
		{
			Puff(Nozzle - GetActorUpVector() * 400.f, -GetActorUpVector() * 300.f, FMath::FRandRange(1.4f, 2.4f), 2.5f);
		}
	}
	if (Puffs.Num() == 0 && Smoke->GetInstanceCount() == 0) return;

	TArray<FTransform> Xf;
	Xf.Reserve(Puffs.Num());
	for (int32 i = Puffs.Num() - 1; i >= 0; --i)
	{
		FPuff& P = Puffs[i];
		P.Age += DeltaSeconds;
		if (P.Age >= P.Life) { Puffs.RemoveAtSwap(i); continue; }
		P.Pos += P.Vel * DeltaSeconds;
		P.Vel *= FMath::Exp(-1.7f * DeltaSeconds);
	}
	for (const FPuff& P : Puffs)
	{
		const float A = P.Age / P.Life;
		const float Sz = P.Size * (0.4f + 1.6f * FMath::Sqrt(A)) * (1.f - FMath::SmoothStep(0.65f, 1.f, A));
		Xf.Add(FTransform(FRotator(P.Age * 20.f, P.Life * 50.f, 0.f), P.Pos, FVector(FMath::Max(Sz, 0.01f))));
	}
	if (Xf.Num() != Smoke->GetInstanceCount())
	{
		Smoke->ClearInstances();
		if (Xf.Num() > 0) Smoke->AddInstances(Xf, false, true);
	}
	else if (Xf.Num() > 0)
	{
		Smoke->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
	}
}

void APlanetRocket::Arrive()
{
	APlanetRocketStation* To = Target.Get();
	APlanetCharacter* C = Rider.Get();
	Rider = nullptr;
	Park(To);
	if (C && To)
	{
		FVector Facing;
		const FVector Feet = To->GetVisitorFeet(Facing);
		C->LeaveRocket(Feet, Facing);
		const APlanetWorld* P = To->GetPlanet();
		C->Toast(P && P->IsSatellite() ? FString::Printf(TEXT("欢迎来到%s！到处走走吧 · 回程在火箭站按 E · H 直接回家"), *P->GetPlanetName())
			: FString::Printf(TEXT("欢迎回到%s"), P ? *P->GetPlanetName() : TEXT("")));
	}
	UE_LOG(LogTemp, Log, TEXT("Rocket: landed at %s"), To ? *To->GetStationName() : TEXT("?"));
}

// ==========================================================================================
// Placing the stations
// ==========================================================================================

void APlanetWorld::SpawnRocketStations()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || bSatellite || RocketStation || !bHasHome || Satellites.Num() == 0 || !Satellites[0]) return;
	const FVector Center = GetActorLocation();
	const FVector Home = HomeDir.GetSafeNormal();
	const FVector T1 = FVector::VectorPlaneProject(HomeR, Home).GetSafeNormal();
	const FVector T2 = FVector::CrossProduct(Home, T1);
	const FVector SatDir = (Satellites[0]->GetActorLocation() - Center).GetSafeNormal();
	auto Walk = [&](const FVector& From, const FVector& Dir, float Dist)
	{
		const FVector Axis = FVector::CrossProduct(From, Dir).GetSafeNormal();
		return Axis.IsNearlyZero() ? From : FQuat(Axis, Dist / Radius).RotateVector(From).GetSafeNormal();
	};
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetRocketSpot), false, this);
	Params.AddIgnoredComponent(TerrainMesh.Get());
	FVector DockPos = FVector::ZeroVector, DockFacing;
	const bool bDock = GetDockSpot(DockPos, DockFacing);

	FVector Best = FVector::ZeroVector;
	float BestScore = -BIG_NUMBER;
	for (int32 Pass = 0; Pass < 2 && Best.IsNearlyZero(); ++Pass)
	{
		const float Clear = Pass == 0 ? 1000.f : 720.f;   // a looser second try if the first finds nothing
		for (float Ring = 5000.f; Ring <= 9400.f; Ring += 400.f)
		{
			for (int32 a = 0; a < 24; ++a)
			{
				const float Ang = 2.f * PI * a / 24.f;
				const FVector Dir = Walk(Home, T1 * FMath::Cos(Ang) + T2 * FMath::Sin(Ang), Ring);
				const float H = HeightAt(Dir);
				if (H < 90.f) continue;   // not in the water or on the beach
				const FVector Side1 = FVector::VectorPlaneProject(T1, Dir).GetSafeNormal(), Side2 = FVector::CrossProduct(Dir, Side1);
				bool bLevel = true;
				for (int32 k = 0; k < 8 && bLevel; ++k)
				{
					const float A = 2.f * PI * k / 8.f;
					const FVector Way = Side1 * FMath::Cos(A) + Side2 * FMath::Sin(A);
					bLevel = FMath::Abs(HeightAt(Walk(Dir, Way, 380.f)) - H) < 30.f && FMath::Abs(HeightAt(Walk(Dir, Way, 640.f)) - H) < 45.f
						&& FMath::Abs(HeightAt(Walk(Dir, Way, 1000.f)) - H) < 140.f;
				}
				if (!bLevel) continue;
				const FVector Pad = GetSurfacePoint(Dir);
				if (FVector::Dist(Pad, GetHomeLocation()) < 3400.f) continue;
				if (SkyDeck && FVector::Dist(Pad, SkyDeck->GetPadGround()) < 2800.f) continue;
				if (Plane && FVector::Dist(Pad, Plane->GetActorLocation()) < 3000.f) continue;
				if (bDock && FVector::Dist(Pad, DockPos) < 2600.f) continue;
				if (World->OverlapAnyTestByChannel(Pad + Dir * 500.f, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Clear), Params)) continue;
				// Facing the red planet is best, and not too far from home
				const float Score = float(FVector::DotProduct(Dir, SatDir)) * 2.f - Ring / 10000.f;
				if (Score > BestScore) { BestScore = Score; Best = Dir; }
			}
		}
	}
	if (Best.IsNearlyZero())
	{
		UE_LOG(LogTemp, Warning, TEXT("Rocket station: no place found"));
		return;
	}

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags |= RF_Transient;
	// Home planet: the console faces the villa, so it is the first thing you meet walking over
	const FVector PadA = GetSurfacePoint(Best);
	FVector ToHome = FVector::VectorPlaneProject(GetHomeLocation() - PadA, Best).GetSafeNormal();
	if (ToHome.IsNearlyZero()) ToHome = FVector::VectorPlaneProject(T1, Best).GetSafeNormal();
	const FTransform XfA(FRotationMatrix::MakeFromZX(Best, ToHome).ToQuat(), PadA);
	APlanetRocketStation* A = World->SpawnActor<APlanetRocketStation>(APlanetRocketStation::StaticClass(), XfA, SP);
	if (!A) return;
	A->Init(this, XfA);
	RocketStation = A;
	// Every other planet: standing at the console you look over the pad towards the home planet in the sky
	for (APlanetWorld* Sat : Satellites)
	{
		if (!Sat) continue;
		const FVector SDir = Sat->FindSpawnDirection();
		const FVector PadB = Sat->GetSurfacePoint(SDir);
		FVector Away = -FVector::VectorPlaneProject(Center - PadB, SDir).GetSafeNormal();
		if (Away.IsNearlyZero()) Away = FVector::VectorPlaneProject(FVector::ForwardVector, SDir).GetSafeNormal();
		const FTransform XfB(FRotationMatrix::MakeFromZX(SDir, Away).ToQuat(), PadB);
		APlanetRocketStation* Bst = World->SpawnActor<APlanetRocketStation>(APlanetRocketStation::StaticClass(), XfB, SP);
		if (!Bst) continue;
		Bst->Init(Sat, XfB);
		Sat->RocketStation = Bst;
	}

	Rocket = World->SpawnActor<APlanetRocket>(APlanetRocket::StaticClass(), XfA, SP);
	if (Rocket) Rocket->Init(A);
	UE_LOG(LogTemp, Log, TEXT("Rocket station: %.0f m from home, %.0f m from the villa door; stations on %d other planets"),
		FMath::Acos(FMath::Clamp(float(FVector::DotProduct(Best, Home)), -1.f, 1.f)) * Radius / 100.f, FVector::Dist(PadA, GetHomeDoorstep()) / 100.f, Satellites.Num());
}
