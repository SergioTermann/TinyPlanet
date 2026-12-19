// The minimap in the bottom-left corner: a round, north-up map of the ground around you.
//
// The picture (terrain with hill shading and contours, water by depth, the villa, garage, deck, paths,
// dock, tree tops) is painted on a worker thread into a texture around an anchor,
// using an azimuthal equidistant projection (true distances from the anchor, no seams on a small planet).
// Each frame the texture is panned and turned under a fixed circle so that local north stays up, and
// the live things are drawn on top: you and where you look, the car, the boat, the towers, home.
// "-" and "=" zoom out and in.

#include "PlanetHUD.h"
#include "PlanetRocket.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "PlanetWaypoint.h"
#include "PlanetVehicle.h"
#include "PlanetCar.h"
#include "PlanetBoat.h"
#include "PlanetPlane.h"
#include "PlanetBike.h"
#include "PlanetBalloon.h"
#include "PlanetSub.h"
#include "PlanetHomeKit.h"
#include "PlanetFont.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "CanvasItem.h"
#include "TextureResource.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Misc/ScopeExit.h"

namespace PlanetMiniDetail
{
	constexpr int32 MiniTexN = 400;                                  // texture is MiniTexN x MiniTexN
	constexpr float MiniViewHalf[3] = { 3000.f, 6500.f, 13000.f };  // view radius per zoom level (cm)
	constexpr float MiniTexScale = 1.7f;                             // texture half extent / view radius
	constexpr float MiniReanchor = 0.4f;                             // repaint once you are this far (x view) from the anchor

	FLinearColor MiniSrgb(uint8 R, uint8 G, uint8 B, float A = 1.f)
	{
		FLinearColor L(FColor(R, G, B));
		L.A = A;
		return L;
	}

	/** Map coordinates (cm: X east, Y north) of a unit direction, around the anchor Up. */
	FVector2D MiniProject(const FVector& Dir, const FVector& Up, const FVector& North, const FVector& East, float Radius)
	{
		const float Cos = FMath::Clamp(float(FVector::DotProduct(Dir, Up)), -1.f, 1.f);
		const FVector H = Dir - Up * Cos;
		const float HL = H.Size();
		if (HL < 1e-6f) return FVector2D::ZeroVector;
		return FVector2D(FVector::DotProduct(H, East), FVector::DotProduct(H, North)) * (FMath::Acos(Cos) * Radius / HL);
	}

	FVector MiniUnproject(const FVector2D& M, const FVector& Up, const FVector& North, const FVector& East, float Radius)
	{
		const float Len = M.Size();
		if (Len < 1e-3f) return Up;
		const float Ang = Len / Radius;
		return (Up * FMath::Cos(Ang) + (East * M.X + North * M.Y) * (FMath::Sin(Ang) / Len)).GetSafeNormal();
	}

	/** Everything the painter needs, gathered on the game thread (shapes already in map coordinates). */
	struct FMiniInput
	{
		const APlanetWorld* Planet = nullptr;
		FVector Up, North, East, Center;
		float Half = 0.f, Radius = 1.f;
		bool bHome = false;
		FTransform House, Garage;
		FVector2D PathA, PathB;
		TArray<FVector> Trees;            // map X, map Y, canopy radius (cm)
		bool bDock = false;
		FVector2D Dock0, Dock1;
		float DockHalf = 100.f;
	};

	/** What the ground looks like from above at a house-local point (A = 0 where there is nothing built). */
	FLinearColor MiniBuilt(const FVector& L, const FVector& G, const FVector2D& PathA, const FVector2D& PathB)
	{
		using namespace PlanetHomeDetail;
		// Garage roof and its concrete driveway (garage frame: X -GarDepth..0, driveway 0..700)
		if (G.X > -GarDepth && G.X < 0.f && FMath::Abs(G.Y) < GarHalfW)
		{
			const bool bRim = G.X < -GarDepth + 25.f || G.X > -25.f || FMath::Abs(G.Y) > GarHalfW - 25.f;
			return bRim ? MiniSrgb(150, 120, 104) : MiniSrgb(122, 92, 80);
		}
		if (G.X >= 0.f && G.X < 700.f && FMath::Abs(G.Y) < 200.f) return MiniSrgb(176, 172, 162);
		// The villa: flat roof over the rooms, the open terrace past UY1
		if (FMath::Abs(L.X) < GX && FMath::Abs(L.Y) < GY)
		{
			if (L.Y > UY1) return FMath::Abs(L.X) > GX - WT || L.Y > GY - WT ? MiniSrgb(230, 226, 214) : MiniSrgb(168, 124, 82);
			const bool bRim = FMath::Abs(L.X) > GX - 30.f || L.Y < -GY + 30.f || L.Y > UY1 - 30.f;
			return bRim ? MiniSrgb(214, 212, 204) : MiniSrgb(92, 98, 110);
		}
		// Beach deck with its sandy inset
		if (L.X > DX0 && L.X < DX1 && L.Y > DY0 && L.Y < DY1)
		{
			if (L.X > PX0 && L.X < PX1 && L.Y > PY0 && L.Y < PY1) return MiniSrgb(232, 212, 160);
			return MiniSrgb(186, 140, 94);
		}
		// Entrance walk to the yard path, then the path itself
		if (L.X > GX && L.X < PathStartX + 10.f && FMath::Abs(L.Y - EntryY) < 80.f) return MiniSrgb(190, 186, 176);
		const FVector2D P(L.X, L.Y), AB = PathB - PathA;
		const float T = FMath::Clamp(FVector2D::DotProduct(P - PathA, AB) / FMath::Max(AB.SizeSquared(), 1.f), 0.f, 1.f);
		if (FVector2D::Distance(P, PathA + AB * T) < 60.f) return MiniSrgb(200, 190, 162);
		return FLinearColor::Transparent;
	}

	bool MiniHouseCasts(const FVector& L)
	{
		using namespace PlanetHomeDetail;
		return FMath::Abs(L.X) < GX && FMath::Abs(L.Y) < GY;
	}

	TArray<FColor> MiniPaint(const FMiniInput& In)
	{
		const double StartSec = FPlatformTime::Seconds();
		ON_SCOPE_EXIT { UE_LOG(LogTemp, Log, TEXT("Minimap painted: %.0f m across, %d trees, %.0f ms"), In.Half / 50.f, In.Trees.Num(), (FPlatformTime::Seconds() - StartSec) * 1000.0); };
		const int32 N = MiniTexN, NB = N + 2;
		const float Px = 2.f * In.Half / N;
		auto MapOf = [&In, Px](int32 Col, int32 Row) { return FVector2D(-In.Half + (Col + 0.5f) * Px, In.Half - (Row + 0.5f) * Px); };
		auto DirOf = [&In](const FVector2D& M) { return MiniUnproject(M, In.Up, In.North, In.East, In.Radius); };

		// ---- Heights, with a one-pixel border for the slopes ----
		TArray<float> Hgt;
		Hgt.SetNumUninitialized(NB * NB);
		ParallelFor(NB, [&](int32 Row)
		{
			for (int32 Col = 0; Col < NB; ++Col) Hgt[Row * NB + Col] = In.Planet->MapHeightAt(DirOf(MapOf(Col - 1, Row - 1)));
		});

		// ---- Ground, water and the villa ----
		TArray<FLinearColor> Pix;
		Pix.SetNumUninitialized(N * N);
		const FVector LightDir = FVector(-1.f, 1.f, 1.3f).GetSafeNormal();   // from the north-west
		const FLinearColor Shallow = MiniSrgb(110, 196, 214), Deep = MiniSrgb(22, 82, 132), Foam = MiniSrgb(228, 244, 246);
		ParallelFor(N, [&](int32 Row)
		{
			for (int32 Col = 0; Col < N; ++Col)
			{
				auto H = [&](int32 DC, int32 DR) { return Hgt[(Row + 1 + DR) * NB + Col + 1 + DC]; };
				const float Hc = H(0, 0);
				const float Hx = H(1, 0) - H(-1, 0), Hy = H(0, -1) - H(0, 1);   // east and north differences over 2 px
				const FVector2D M = MapOf(Col, Row);
				const FVector Dir = DirOf(M);
				FLinearColor Out;
				if (Hc < 0.f)
				{
					const float Depth = FMath::Clamp(-Hc / 320.f, 0.f, 1.f);
					Out = FMath::Lerp(Shallow, Deep, FMath::Sqrt(Depth));
					const bool bShore = H(1, 0) >= 0.f || H(-1, 0) >= 0.f || H(0, 1) >= 0.f || H(0, -1) >= 0.f;
					if (bShore) Out = FMath::Lerp(Out, Foam, 0.65f);
				}
				else
				{
					const float Slope = (FMath::Abs(Hx) + FMath::Abs(Hy)) / (2.f * Px);
					Out = In.Planet->MapGroundColor(Dir, Hc, Slope);
					// Hill shading (relief exaggerated: the plains are gentle)
					const FVector Nrm = FVector(-Hx / (2.f * Px) * 4.f, -Hy / (2.f * Px) * 4.f, 1.f).GetSafeNormal();
					const float Shade = FVector::DotProduct(Nrm, LightDir) / LightDir.Z;
					Out *= FMath::Clamp(0.55f + 0.45f * Shade, 0.6f, 1.25f);
					// Contours every metre
					const int32 Band = FMath::FloorToInt(Hc / 100.f);
					if (Band > 0 && (FMath::FloorToInt(H(1, 0) / 100.f) != Band || FMath::FloorToInt(H(0, 1) / 100.f) != Band)) Out *= 0.86f;
				}
				if (In.bHome)
				{
					const FVector World = In.Center + Dir * (In.Radius + FMath::Max(Hc, 0.f));
					const FVector L = In.House.InverseTransformPosition(World);
					if (FMath::Abs(L.X) < 3500.f && FMath::Abs(L.Y) < 3500.f)
					{
						const FVector G = In.Garage.InverseTransformPosition(World);
						const FLinearColor Built = MiniBuilt(L, G, In.PathA, In.PathB);
						if (Built.A > 0.f) Out = Built;
						else
						{
							// The villa's shadow falls to the south-east
							const FVector Toward = In.Center + DirOf(M + FVector2D(-1.f, 1.f) * 160.f) * (In.Radius + FMath::Max(Hc, 0.f));
							if (MiniHouseCasts(In.House.InverseTransformPosition(Toward))) Out *= 0.62f;
						}
					}
				}
				Pix[Row * N + Col] = Out;
			}
		});

		auto ToPix = [&In, Px](const FVector2D& M) { return FVector2D((M.X + In.Half) / Px - 0.5f, (In.Half - M.Y) / Px - 0.5f); };
		// Paints a capsule (a thick segment) with soft edges
		auto Capsule = [&](const FVector2D& A, const FVector2D& B, float Rad, const FLinearColor& Col, float Alpha)
		{
			const int32 X0 = FMath::Max(0, FMath::FloorToInt(FMath::Min(A.X, B.X) - Rad - 1.f)), X1 = FMath::Min(N - 1, FMath::CeilToInt(FMath::Max(A.X, B.X) + Rad + 1.f));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt(FMath::Min(A.Y, B.Y) - Rad - 1.f)), Y1 = FMath::Min(N - 1, FMath::CeilToInt(FMath::Max(A.Y, B.Y) + Rad + 1.f));
			const FVector2D AB = B - A;
			const float L2 = FMath::Max(AB.SizeSquared(), 1e-4f);
			for (int32 Yp = Y0; Yp <= Y1; ++Yp) for (int32 Xp = X0; Xp <= X1; ++Xp)
			{
				const FVector2D P(Xp, Yp);
				const float T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / L2, 0.f, 1.f);
				const float Cover = FMath::Clamp(Rad + 0.5f - FVector2D::Distance(P, A + AB * T), 0.f, 1.f);
				if (Cover > 0.f) Pix[Yp * N + Xp] = FMath::Lerp(Pix[Yp * N + Xp], Col, Cover * Alpha);
			}
		};

		// ---- Dock ----
		if (In.bDock) Capsule(ToPix(In.Dock0), ToPix(In.Dock1), In.DockHalf / Px, MiniSrgb(170, 128, 86), 1.f);

		// ---- Trees: a shadow, then a round canopy lit from the north-west ----
		for (const FVector& Tr : In.Trees)
		{
			const FVector2D C = ToPix(FVector2D(Tr.X, Tr.Y));
			const float Rad = FMath::Max(1.2f, Tr.Z / Px);
			Capsule(C + FVector2D(0.35f, 0.35f) * Rad, C + FVector2D(0.35f, 0.35f) * Rad, Rad, FLinearColor::Black, 0.35f);
		}
		const FLinearColor Leaf = MiniSrgb(44, 64, 32), LeafLit = MiniSrgb(112, 128, 62);   // dark olive oaks on golden ground
		for (const FVector& Tr : In.Trees)
		{
			const FVector2D C = ToPix(FVector2D(Tr.X, Tr.Y));
			const float Rad = FMath::Max(1.2f, Tr.Z / Px);
			const int32 X0 = FMath::Max(0, FMath::FloorToInt(C.X - Rad - 1.f)), X1 = FMath::Min(N - 1, FMath::CeilToInt(C.X + Rad + 1.f));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt(C.Y - Rad - 1.f)), Y1 = FMath::Min(N - 1, FMath::CeilToInt(C.Y + Rad + 1.f));
			for (int32 Yp = Y0; Yp <= Y1; ++Yp) for (int32 Xp = X0; Xp <= X1; ++Xp)
			{
				const FVector2D D = (FVector2D(Xp, Yp) - C) / Rad;
				const float Cover = FMath::Clamp((1.f - D.Size()) * Rad + 0.5f, 0.f, 1.f);
				if (Cover <= 0.f) continue;
				const float Lit = FMath::Clamp(0.55f - (D.X + D.Y) * 0.45f, 0.f, 1.f);
				Pix[Yp * N + Xp] = FMath::Lerp(Pix[Yp * N + Xp], FMath::Lerp(Leaf, LeafLit, Lit), Cover);
			}
		}

		// ---- Out to sRGB; the outer ring is fog, so a stretched edge reads as "not painted yet" ----
		TArray<FColor> Out;
		Out.SetNumUninitialized(N * N);
		const FColor Fog(40, 50, 60, 255);
		for (int32 Row = 0; Row < N; ++Row) for (int32 Col = 0; Col < N; ++Col)
		{
			const bool bEdge = Row < 2 || Col < 2 || Row >= N - 2 || Col >= N - 2;
			Out[Row * N + Col] = bEdge ? Fog : Pix[Row * N + Col].ToFColor(true);
		}
		return Out;
	}

	const TCHAR* MiniCompassName(float Deg)
	{
		static const TCHAR* Names[8] = { TEXT("北"), TEXT("东北"), TEXT("东"), TEXT("东南"), TEXT("南"), TEXT("西南"), TEXT("西"), TEXT("西北") };
		return Names[((FMath::RoundToInt(Deg / 45.f) % 8) + 8) % 8];
	}
}

void APlanetHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	if (MiniJob.IsValid()) MiniJob.Wait();   // the painter reads the planet
	Super::EndPlay(Reason);
}

void APlanetHUD::StartMiniMapJob(APlanetWorld* Planet, const FMiniFrame& F)
{
	using namespace PlanetMiniDetail;
	TSharedRef<FMiniInput> In = MakeShared<FMiniInput>();
	In->Planet = Planet;
	In->Up = F.Up; In->North = F.North; In->East = F.East; In->Half = F.Half;
	In->Center = Planet->GetPlanetCenter();
	In->Radius = Planet->GetRadius();
	const float Keep = F.Half * 1.1f;
	auto Proj = [&](const FVector& WorldPos) { return MiniProject((WorldPos - In->Center).GetSafeNormal(), F.Up, F.North, F.East, In->Radius); };
	auto ProjDir = [&](const FVector& Dir) { return MiniProject(Dir, F.Up, F.North, F.East, In->Radius); };
	auto Near = [Keep](const FVector2D& M) { return FMath::Abs(M.X) < Keep && FMath::Abs(M.Y) < Keep; };

	In->bHome = Planet->HasHome();
	if (In->bHome)
	{
		In->House = Planet->GetHouseXf();
		In->Garage = Planet->GetGarageXf();
		Planet->GetHomePath(In->PathA, In->PathB);
	}
	for (const FVector4& T : MiniTrees)
	{
		const FVector2D M = Proj(FVector(T.X, T.Y, T.Z));
		if (Near(M)) In->Trees.Add(FVector(M.X, M.Y, T.W));
	}
	FVector D0, D1;
	if (Planet->GetDockDeck(D0, D1, In->DockHalf))
	{
		In->bDock = true;
		In->Dock0 = ProjDir(D0);
		In->Dock1 = ProjDir(D1);
	}
	MiniPending = F;
	MiniJob = Async(EAsyncExecution::ThreadPool, [In]() { return MiniPaint(*In); });
}

void APlanetHUD::DrawMiniMap(APlanetWorld* Planet, const APlanetCharacter* C)
{
	using namespace PlanetMiniDetail;
	if (!Planet || !C || !Canvas) return;
	const float Dt = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.016f;

	// ---- Zoom ----
	if (PlayerOwner)
	{
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::Hyphen) || PlayerOwner->WasInputKeyJustPressed(EKeys::Subtract)) MiniZoom = FMath::Min(MiniZoom + 1, 2);
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::Equals) || PlayerOwner->WasInputKeyJustPressed(EKeys::Add)) MiniZoom = FMath::Max(MiniZoom - 1, 0);
	}
	const float WantView = MiniViewHalf[MiniZoom];
	MiniView = MiniView <= 0.f ? WantView : FMath::FInterpTo(MiniView, WantView, Dt, 7.f);

	const FVector PCtr = Planet->GetPlanetCenter();
	const float Rad = Planet->GetRadius();
	const APlanetVehicle* Driven = C->GetDrivenVehicle();
	const AActor* MeActor = Driven ? static_cast<const AActor*>(Driven) : static_cast<const AActor*>(C);
	const FVector MeDir = (MeActor->GetActorLocation() - PCtr).GetSafeNormal();
	const FVector PlanetUp = Planet->GetActorUpVector();
	FVector LocalN = FVector::VectorPlaneProject(PlanetUp, MeDir).GetSafeNormal();
	if (LocalN.IsNearlyZero()) LocalN = FVector::VectorPlaneProject(Planet->GetActorForwardVector(), MeDir).GetSafeNormal();
	const FVector LocalE = FVector::CrossProduct(MeDir, LocalN).GetSafeNormal();

	// ---- The painted picture: collect a finished one, start a new one when you have wandered off ----
	if (MiniJob.IsValid() && MiniJob.IsReady())
	{
		TArray<FColor> Pixels = MiniJob.Get();
		MiniJob.Reset();
		if (UTexture2D* Tex = UTexture2D::CreateTransient(MiniTexN, MiniTexN, PF_B8G8R8A8))
		{
			Tex->SRGB = true;
			Tex->Filter = TF_Bilinear;
			Tex->AddressX = TA_Clamp;
			Tex->AddressY = TA_Clamp;
			FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
			void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
			Mip.BulkData.Unlock();
			Tex->UpdateResource();
			MiniTex = Tex;
			MiniShown = MiniPending;
		}
	}
	const float WantHalf = WantView * MiniTexScale;
	// The villa and the dock are built a moment after the planet: repaint when they appear
	FVector DockA, DockB;
	float DockW = 0.f;
	const int32 Stamp = (Planet->HasHome() ? 1000 : 0) + (Planet->GetDockDeck(DockA, DockB, DockW) ? 2000 : 0) + (Planet->IsSatellite() ? 4000 + Planet->SatKind * 10000 : 0);
	bool bRepaint = !MiniTex || !FMath::IsNearlyEqual(MiniShown.Half, WantHalf) || MiniShown.Stamp != Stamp;
	if (!bRepaint) bRepaint = MiniProject(MeDir, MiniShown.Up, MiniShown.North, MiniShown.East, Rad).Size() > WantView * MiniReanchor;
	if (bRepaint && !MiniJob.IsValid() && LocalE.IsNormalized())
	{
		FMiniFrame F;
		F.Up = MeDir; F.North = LocalN; F.East = LocalE; F.Half = WantHalf; F.Stamp = Stamp;
		if (MiniTrees.Num() == 0 || MiniShown.Stamp != Stamp) Planet->GetTreeSpots(MiniTrees);
		StartMiniMapJob(Planet, F);
	}
	// Until the first picture arrives, overlays use a frame centred on you
	FMiniFrame Fr = MiniShown;
	if (!MiniTex) { Fr.Up = MeDir; Fr.North = LocalN; Fr.East = LocalE; Fr.Half = WantHalf; }
	auto Proj = [&](const FVector& WorldPos) { return MiniProject((WorldPos - PCtr).GetSafeNormal(), Fr.Up, Fr.North, Fr.East, Rad); };

	// Local north at you, as the picture sees it: keeps north up without a jump when the picture is repainted
	const FVector2D Pm = MiniProject(MeDir, Fr.Up, Fr.North, Fr.East, Rad);
	FVector2D Nm = (MiniProject((MeDir * Rad + LocalN * 100.f).GetSafeNormal(), Fr.Up, Fr.North, Fr.East, Rad) - Pm).GetSafeNormal();
	if (Nm.IsNearlyZero()) Nm = FVector2D(0.f, 1.f);
	const FVector2D Em(Nm.Y, -Nm.X);

	// ---- Layout ----
	// Touch screens: top right, smaller (the bottom left is the stick)
	const float Rpx = (bTouch ? 72.f : 100.f) * S;
	const float HeaderH = 20.f * S, FooterH = 20.f * S;
	const float PanelW = Rpx * 2.f + 20.f * S;
	const float PanelX = bTouch ? Canvas->ClipX - SafeR - PanelW - 14.f * S : 18.f * S;
	const float PanelH = HeaderH + Rpx * 2.f + FooterH + 24.f * S;
	const float PanelY = bTouch ? 12.f * S : Canvas->ClipY - PanelH - 18.f * S;
	const FVector2D Mc(PanelX + PanelW * 0.5f, PanelY + HeaderH + 10.f * S + Rpx);
	const float K = Rpx / MiniView;   // px per cm
	auto ToScreen = [&](const FVector2D& M) { const FVector2D D = M - Pm; return Mc + FVector2D(FVector2D::DotProduct(D, Em), -FVector2D::DotProduct(D, Nm)) * K; };
	auto ScreenToMap = [&](const FVector2D& Sp) { const FVector2D D = (Sp - Mc) / K; return Pm + Em * D.X - Nm * D.Y; };
	auto WorldToScreen = [&](const FVector& WorldPos) { return ToScreen(Proj(WorldPos)); };
	auto ScreenDir = [&](const FVector& WorldPos, const FVector& Fwd)   // a direction on the ground, as a screen direction
	{
		const FVector Up = (WorldPos - PCtr).GetSafeNormal();
		const FVector T = FVector::VectorPlaneProject(Fwd, Up).GetSafeNormal();
		return (ToScreen(MiniProject((Up * Rad + T * 100.f).GetSafeNormal(), Fr.Up, Fr.North, Fr.East, Rad)) - ToScreen(MiniProject(Up, Fr.Up, Fr.North, Fr.East, Rad))).GetSafeNormal();
	};
	const FTexture* White = Canvas->DefaultTexture ? Canvas->DefaultTexture->GetResource() : nullptr;
	auto Tri = [&](const FVector2D& A, const FVector2D& B, const FVector2D& Cc, const FLinearColor& Col)
	{
		FCanvasTriangleItem T(A, B, Cc, White);
		T.SetColor(Col);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
	};
	auto Disc = [&](const FVector2D& P, float DiscR, const FLinearColor& Col, int32 Sides = 20)
	{
		for (int32 i = 0; i < Sides; ++i)
		{
			const float A0 = 2.f * PI * i / Sides, A1 = 2.f * PI * (i + 1) / Sides;
			Tri(P, P + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * DiscR, P + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * DiscR, Col);
		}
	};
	auto Inside = [&](const FVector2D& P, float Margin) { return FVector2D::Distance(P, Mc) < Rpx - Margin; };
	// Puts an off-map marker on the rim, pointing out towards the thing
	auto RimPin = [&](const FVector2D& P, const FLinearColor& Col)
	{
		const FVector2D D = (P - Mc).GetSafeNormal();
		const FVector2D Tip = Mc + D * (Rpx + 7.f * S), Side(-D.Y, D.X);
		const FVector2D Base = Mc + D * (Rpx - 3.f * S);
		Tri(Tip + D * 1.5f * S, Base + Side * 6.5f * S, Base - Side * 6.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.6f));
		Tri(Tip, Base + Side * 5.f * S, Base - Side * 5.f * S, Col);
		return Mc + D * (Rpx - 14.f * S);
	};

	// ---- Panel and header ----
	Rect(PanelX, PanelY, PanelW, PanelH, FLinearColor(0.015f, 0.03f, 0.05f, 0.72f));
	BarHits.Add({ FBox2D(FVector2D(PanelX, PanelY), FVector2D(PanelX + PanelW, PanelY + PanelH)), 9 });   // tap it: the big map (M)
	const FLinearColor MiniAccent(0.45f, 0.85f, 1.f), MiniSoft(0.9f, 0.92f, 0.95f, 0.92f), MiniDim(0.7f, 0.76f, 0.8f, 0.85f);
	const int32 Room = Planet->RoomAt(MeActor->GetActorLocation());
	Text(APlanetWorld::RoomName(Room), PanelX + 10.f * S, PanelY + 5.f * S, 11.f, MiniAccent, true);
	FVector CamFwd = MeActor->GetActorForwardVector();
	if (PlayerOwner && PlayerOwner->PlayerCameraManager) CamFwd = PlayerOwner->PlayerCameraManager->GetCameraRotation().Vector();
	const FVector CamT = FVector::VectorPlaneProject(CamFwd, MeDir).GetSafeNormal();
	const float Heading = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(CamT, LocalE), FVector::DotProduct(CamT, LocalN)));
	const FString HeadStr = FString::Printf(TEXT("朝%s %03d°"), MiniCompassName(Heading), (FMath::RoundToInt(Heading) + 360) % 360);
	Text(HeadStr, PanelX + PanelW - 10.f * S - Measure(HeadStr, 10.f).X, PanelY + 6.f * S, 10.f, MiniSoft);

	// ---- The round map ----
	Disc(Mc, Rpx + 3.f * S, FLinearColor(0.75f, 0.86f, 0.9f, 0.55f), 72);
	{
		const int32 Sides = 72;
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(Sides);
		auto UV = [&](const FVector2D& Sp)
		{
			const FVector2D M = ScreenToMap(Sp);
			return FVector2D((M.X + Fr.Half) / (2.f * Fr.Half), (Fr.Half - M.Y) / (2.f * Fr.Half));
		};
		const FLinearColor Tint = MiniTex ? FLinearColor::White : FLinearColor(0.12f, 0.24f, 0.32f);
		for (int32 i = 0; i < Sides; ++i)
		{
			const float A0 = 2.f * PI * i / Sides, A1 = 2.f * PI * (i + 1) / Sides;
			FCanvasUVTri T;
			T.V0_Pos = Mc;
			T.V1_Pos = Mc + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Rpx;
			T.V2_Pos = Mc + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Rpx;
			T.V0_UV = UV(T.V0_Pos); T.V1_UV = UV(T.V1_Pos); T.V2_UV = UV(T.V2_Pos);
			T.V0_Color = T.V1_Color = T.V2_Color = Tint;
			Tris.Add(T);
		}
		FCanvasTriangleItem Map(Tris, MiniTex && MiniTex->GetResource() ? MiniTex->GetResource() : White);
		Map.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(Map);
	}

	// ---- Where you look: a soft cone ----
	{
		const FVector2D Look = ScreenDir(MeActor->GetActorLocation(), CamFwd);
		if (!Look.IsNearlyZero())
		{
			const float Half = FMath::DegreesToRadians(32.f), Base = FMath::Atan2(Look.Y, Look.X);
			const int32 Steps = 8;
			for (int32 i = 0; i < Steps; ++i)
			{
				const float A0 = Base - Half + 2.f * Half * i / Steps, A1 = Base - Half + 2.f * Half * (i + 1) / Steps;
				FCanvasUVTri T;
				T.V0_Pos = Mc;
				T.V1_Pos = Mc + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Rpx * 0.55f;
				T.V2_Pos = Mc + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Rpx * 0.55f;
				T.V0_Color = FLinearColor(1.f, 0.95f, 0.7f, 0.32f);
				T.V1_Color = T.V2_Color = FLinearColor(1.f, 0.95f, 0.7f, 0.f);
				FCanvasTriangleItem Item(TArray<FCanvasUVTri>({ T }), White);
				Item.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(Item);
			}
		}
	}

	// ---- Home (the villa itself shows when zoomed in; further out, a marker) ----
	if (Planet->HasHome())
	{
		const FVector HomePos = Planet->GetHouseXf().GetLocation();
		const FVector2D P = WorldToScreen(HomePos);
		const FLinearColor HomeCol(1.f, 0.78f, 0.35f);
		if (Inside(P, 8.f * S))
		{
			if (MiniZoom > 0 && FVector2D::Distance(P, Mc) > 22.f * S)
			{
				Tri(P + FVector2D(0.f, -7.f) * S, P + FVector2D(-6.f, -1.f) * S, P + FVector2D(6.f, -1.f) * S, HomeCol);
				Rect(P.X - 4.f * S, P.Y - 1.f * S, 8.f * S, 6.f * S, HomeCol);
				Text(TEXT("家"), P.X, P.Y - 20.f * S, 8.5f, HomeCol, true, true);
			}
		}
		else
		{
			const FVector2D Lp = RimPin(P, HomeCol);
			const float Dist = Rad * FMath::Acos(FMath::Clamp(float(FVector::DotProduct(MeDir, (HomePos - PCtr).GetSafeNormal())), -1.f, 1.f)) / 100.f;
			Text(FString::Printf(TEXT("家 %.0fm"), Dist), Lp.X, Lp.Y - 6.f * S, 8.f, HomeCol, true, true);
		}
	}

	// ---- The rocket station on this planet ----
	if (const APlanetRocketStation* St = Planet->GetRocketStation())
	{
		const FVector2D P = WorldToScreen(St->GetActorLocation());
		const FLinearColor RocketCol(1.f, 0.5f, 0.28f);
		if (Inside(P, 8.f * S))
		{
			if (FVector2D::Distance(P, Mc) > 16.f * S)
			{
				Tri(P + FVector2D(0.f, -8.f) * S, P + FVector2D(-3.5f, 3.f) * S, P + FVector2D(3.5f, 3.f) * S, RocketCol);
				Tri(P + FVector2D(-3.5f, 3.f) * S, P + FVector2D(-6.f, 6.f) * S, P + FVector2D(-2.f, 3.f) * S, RocketCol);
				Tri(P + FVector2D(3.5f, 3.f) * S, P + FVector2D(2.f, 3.f) * S, P + FVector2D(6.f, 6.f) * S, RocketCol);
				if (MiniZoom < 2) Text(TEXT("火箭站"), P.X, P.Y + 7.f * S, 8.f, RocketCol, true, true);
			}
		}
		else
		{
			const FVector2D Lp = RimPin(P, RocketCol);
			const float Dist = Rad * FMath::Acos(FMath::Clamp(float(FVector::DotProduct(MeDir, (St->GetActorLocation() - PCtr).GetSafeNormal())), -1.f, 1.f)) / 100.f;
			Text(FString::Printf(TEXT("火箭站 %.0fm"), Dist), Lp.X, Lp.Y - 6.f * S, 8.f, RocketCol, true, true);
		}
	}

	// ---- Towers (on the home planet) ----
	for (const APlanetWaypoint* W : C->Waypoints)
	{
		if (!W || Planet->IsSatellite()) continue;
		const bool bLit = W->IsActive();
		const FVector2D P = WorldToScreen(W->GetActorLocation());
		const FLinearColor Col = bLit ? FLinearColor(0.3f, 0.87f, 1.f) : FLinearColor(0.78f, 0.83f, 0.84f);
		if (Inside(P, 6.f * S))
		{
			Diamond(P, 5.f * S, Col, FLinearColor(0.f, 0.f, 0.f, 0.7f));
			if (bLit && MiniZoom < 2 && FVector2D::Distance(P, Mc) > 20.f * S) Text(W->GetPlaceName(), P.X, P.Y + 6.f * S, 8.f, Col, false, true);
		}
		else if (bLit) RimPin(P, Col);
	}

	// ---- The others in the live room: a pink dot with their initial, or a pin on the rim when off the map ----
	{
		TArray<APlanetCharacter::FLivePlayer> Others;
		C->GetLivePlayers(Others);
		for (const APlanetCharacter::FLivePlayer& O : Others)
		{
			if (O.bMe) continue;
			const FLinearColor Pink(1.f, 0.45f, 0.7f);
			const FVector2D P = WorldToScreen(O.Feet);
			if (Inside(P, 6.f * S))
			{
				Disc(P, 6.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.7f), 16);
				Disc(P, 5.f * S, Pink, 16);
				Text(O.Name.Left(1), P.X, P.Y - 6.f * S, 8.f, FLinearColor::White, true, true);
			}
			else
			{
				RimPin(P, Pink);
			}
		}
	}

	// ---- Car and boat (when you are not in them) ----
	auto Vehicle = [&](const AActor* V, const FLinearColor& Col, float Len, float Wid, bool bPointed)
	{
		if (!V || V == Driven) return;
		const FVector2D P = WorldToScreen(V->GetActorLocation());
		if (!Inside(P, 6.f * S)) return;
		FVector2D F = ScreenDir(V->GetActorLocation(), V->GetActorForwardVector());
		if (F.IsNearlyZero()) F = FVector2D(0.f, -1.f);
		const FVector2D Sd(-F.Y, F.X);
		const float L = FMath::Max(Len * K, 6.f * S) * 0.5f, Wd = FMath::Max(Wid * K, 3.5f * S) * 0.5f;
		auto Quad = [&](float Grow, const FLinearColor& QCol)
		{
			const FVector2D A = P + F * (L + Grow), Bk = P - F * (L + Grow), Sx = Sd * (Wd + Grow);
			if (bPointed)
			{
				const FVector2D Mid = P + F * (L * 0.35f);
				Tri(A, Mid + Sx, Mid - Sx, QCol);
				Tri(Mid + Sx, Bk + Sx, Bk - Sx, QCol);
				Tri(Mid + Sx, Bk - Sx, Mid - Sx, QCol);
			}
			else
			{
				Tri(A + Sx, Bk + Sx, Bk - Sx, QCol);
				Tri(A + Sx, Bk - Sx, A - Sx, QCol);
			}
		};
		Quad(1.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.7f));
		Quad(0.f, Col);
	};
	Vehicle(Planet->GetCar(), FLinearColor(0.95f, 0.3f, 0.22f), 450.f, 190.f, false);
	Vehicle(Planet->GetBoat(), FLinearColor(0.97f, 0.97f, 0.94f), 520.f, 200.f, true);
	Vehicle(Planet->GetBike(), FLinearColor(0.45f, 0.9f, 0.55f), 200.f, 70.f, false);
	Vehicle(Planet->GetSub(), FLinearColor(1.f, 0.78f, 0.1f), 380.f, 150.f, true);
	// The balloon: a round dot in its colours
	if (const AActor* Bl = Planet->GetBalloon(); Bl && Bl != Driven)
	{
		const FVector2D P = WorldToScreen(Bl->GetActorLocation());
		if (Inside(P, 7.f * S))
		{
			const float R = FMath::Max(APlanetBalloon::EnvelopeR * K, 4.5f * S);
			Disc(P, R + 1.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.7f), 16);
			Disc(P, R, FLinearColor(0.95f, 0.35f, 0.2f), 16);
			Disc(P, R * 0.45f, FLinearColor(0.98f, 0.85f, 0.55f), 12);
		}
	}
	// The plane: a little cross (fuselage, wing, tail) in its colours
	if (const AActor* Pl = Planet->GetPlane(); Pl && Pl != Driven)
	{
		const FVector2D P = WorldToScreen(Pl->GetActorLocation());
		FVector2D F = ScreenDir(Pl->GetActorLocation(), Pl->GetActorForwardVector());
		if (F.IsNearlyZero()) F = FVector2D(0.f, -1.f);
		if (Inside(P, 8.f * S))
		{
			const FVector2D Sd(-F.Y, F.X);
			const float U = FMath::Max(K, 7.f * S / 620.f);   // never smaller than ~7 px long
			auto Bar = [&](const FVector2D& C, float HalfAlong, float HalfAcross, float Grow, const FLinearColor& Col)
			{
				const FVector2D A = F * (HalfAlong * U + Grow), B = Sd * (HalfAcross * U + Grow);
				Tri(C + A + B, C - A + B, C - A - B, Col);
				Tri(C + A + B, C - A - B, C + A - B, Col);
			};
			const FLinearColor Ink(0.f, 0.f, 0.f, 0.7f), Body(0.97f, 0.97f, 0.95f), Wing(0.95f, 0.62f, 0.1f);
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				const float G = Pass == 0 ? 1.5f * S : 0.f;
				Bar(P, 310.f, 50.f, G, Pass == 0 ? Ink : Body);
				Bar(P + F * 50.f * U, 48.f, 480.f, G, Pass == 0 ? Ink : Wing);
				Bar(P - F * 290.f * U, 30.f, 160.f, G, Pass == 0 ? Ink : Wing);
			}
		}
	}

	// ---- You ----
	{
		FVector2D F = ScreenDir(MeActor->GetActorLocation(), MeActor->GetActorForwardVector());
		if (F.IsNearlyZero()) F = FVector2D(0.f, -1.f);
		const FVector2D Sd(-F.Y, F.X);
		Disc(Mc, 9.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.25f), 16);
		Tri(Mc + F * 10.f * S, Mc - F * 7.f * S + Sd * 7.5f * S, Mc - F * 3.5f * S, FLinearColor::White);
		Tri(Mc + F * 10.f * S, Mc - F * 3.5f * S, Mc - F * 7.f * S - Sd * 7.5f * S, FLinearColor::White);
		Tri(Mc + F * 7.f * S, Mc - F * 5.f * S + Sd * 5.f * S, Mc - F * 2.5f * S, FLinearColor(1.f, 0.5f, 0.2f));
		Tri(Mc + F * 7.f * S, Mc - F * 2.5f * S, Mc - F * 5.f * S - Sd * 5.f * S, FLinearColor(1.f, 0.5f, 0.2f));
	}

	// ---- Compass letters on the rim ----
	struct FMark { const TCHAR* L; FVector2D D; bool bNorth; };
	const FMark Marks[4] = { { TEXT("N"), FVector2D(0.f, -1.f), true }, { TEXT("E"), FVector2D(1.f, 0.f), false }, { TEXT("S"), FVector2D(0.f, 1.f), false }, { TEXT("W"), FVector2D(-1.f, 0.f), false } };
	for (const FMark& Mk : Marks)
	{
		const FVector2D P = Mc + Mk.D * Rpx;
		Disc(P, 8.f * S, Mk.bNorth ? FLinearColor(0.85f, 0.22f, 0.2f, 0.95f) : FLinearColor(0.05f, 0.08f, 0.12f, 0.9f), 14);
		Text(Mk.L, P.X, P.Y - 7.f * S, 9.f, FLinearColor::White, true, true);
	}

	// ---- Footer: scale bar and the zoom keys ----
	{
		const float Steps[] = { 5.f, 10.f, 20.f, 25.f, 50.f, 100.f };
		float Metres = Steps[0];
		for (const float M : Steps) if (M * 100.f * K <= Rpx * 0.75f) Metres = M;
		const float BarW = Metres * 100.f * K;
		const float BY = PanelY + PanelH - FooterH * 0.5f - 4.f * S, BX = PanelX + 12.f * S;
		Rect(BX, BY, BarW, 2.f * S, MiniSoft);
		Rect(BX, BY - 4.f * S, 1.5f * S, 6.f * S, MiniSoft);
		Rect(BX + BarW - 1.5f * S, BY - 4.f * S, 1.5f * S, 6.f * S, MiniSoft);
		Text(FString::Printf(TEXT("%.0f m"), Metres), BX + BarW + 6.f * S, BY - 7.f * S, 9.f, MiniSoft);
		const FString Hint = TEXT("- / = 缩放");
		Text(Hint, PanelX + PanelW - 10.f * S - Measure(Hint, 9.f).X, BY - 7.f * S, 9.f, MiniDim);
	}
}
