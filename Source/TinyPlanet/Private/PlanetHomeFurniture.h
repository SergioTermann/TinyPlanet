#pragma once

// The villa's fixed furniture that you sit on, lie on or switch on up close: the L-sofa, the bed and its
// bedside tables and lamps, the study chairs and desk lamp, the loungers, the kitchen tap and sink, the TV
// and its sideboard. Soft shapes (PlanetShapes::SoftBox) for the upholstery, lathed and swept metal for the
// rest. All in the house-local frame of PlanetHomeKit.h; collision stays the plain boxes it always was.

#include "PlanetHomeKit.h"
#include "PlanetMeshShapes.h"

namespace PlanetHomeFurniture
{
	using namespace PlanetHomeDetail;
	using namespace PlanetShapes;

	inline FLinearColor Shade(const FLinearColor& C, float F) { return FLinearColor(C.R * F, C.G * F, C.B * F, C.A); }

	/** Tapered round leg standing on Base, Height tall. */
	inline void Leg(B& M, const FVector& Base, float Height, float RTop, float RFoot, const FLinearColor& Col)
	{
		Lathe(M, Base, { {RFoot, 0.f}, {RFoot * 1.1f, 0.6f}, {RTop, Height} }, 10, Col);
	}

	// ==================================================================================
	// Living room: L-sofa (seats along Y facing -X, plus the short run along X facing -Y)
	// ==================================================================================
	inline void Sofa(FKit& K)
	{
		B& M = K.Body;
		const FLinearColor Cloth = K.Fabric, Frame = Shade(K.Fabric, 0.82f), Seam = Shade(K.Fabric, 0.68f);
		// Short tapered walnut legs under a recessed dark plinth
		for (const FVector2D& P : { FVector2D(48.f, 448.f), FVector2D(150.f, 448.f), FVector2D(150.f, 716.f), FVector2D(-132.f, 716.f), FVector2D(-132.f, 636.f), FVector2D(48.f, 636.f) })
		{
			Leg(M, FVector(P.X, P.Y, FT), 7.f, 2.2f, 1.6f, K.Walnut);
		}
		K.Box(M, FVector(46.f, 446.f, FT + 6.f), FVector(156.f, 718.f, FT + 12.f), K.Black);
		K.Box(M, FVector(-136.f, 634.f, FT + 6.f), FVector(46.f, 718.f, FT + 12.f), K.Black);
		// Upholstered base under the seat cushions
		SoftBox(M, FVector(97.f, 580.f, FT + 19.f), FVector(60.f, 140.f, 8.f), 3.f, Frame);
		SoftBox(M, FVector(-48.f, 678.f, FT + 19.f), FVector(93.f, 45.f, 8.f), 3.f, Frame);
		// Arm at the open end of the long run
		SoftBox(M, FVector(99.f, 450.f, FT + 39.f), FVector(61.f, 12.f, 27.f), 8.f, Cloth);
		K.Box(M, FVector(39.f, 449.5f, FT + 14.f), FVector(39.5f, 450.5f, FT + 62.f), Seam);
		// Back frames: along the long run (behind x = 146) and the short run (y = 712)
		SoftBox(M, FVector(153.f, 584.f, FT + 49.f), FVector(8.f, 138.f, 37.f), 5.f, Frame);
		SoftBox(M, FVector(-48.f, 716.f, FT + 49.f), FVector(97.f, 8.f, 37.f), 5.f, Frame);
		// Seat cushions: three along the long run, two on the short run
		for (const float y : { 500.f, 580.f, 660.f })
		{
			SoftBox(M, FVector(88.f, y, FT + 35.5f), FVector(44.f, 39.5f, 8.5f), 5.f, Cloth, FQuat::Identity, 1.4f);
		}
		for (const float x : { -94.f, -4.f })
		{
			SoftBox(M, FVector(x, 668.f, FT + 35.5f), FVector(44.5f, 36.f, 8.5f), 5.f, Cloth, FQuat::Identity, 1.4f);
		}
		// Back cushions, leaning back a little
		const FQuat LeanX(FVector::YAxisVector, FMath::DegreesToRadians(-9.f));   // top towards +X
		for (const float y : { 500.f, 580.f, 660.f })
		{
			SoftBox(M, FVector(136.f, y, FT + 66.f), FVector(9.f, 38.f, 22.f), 7.f, Cloth, LeanX);
		}
		const FQuat LeanY(FVector::XAxisVector, FMath::DegreesToRadians(9.f));    // top towards +Y
		for (const float x : { -94.f, -4.f })
		{
			SoftBox(M, FVector(x, 702.f, FT + 66.f), FVector(43.f, 9.f, 22.f), 7.f, Cloth, LeanY);
		}
		K.CollOnly(FVector(40.f, 460.f, FT), FVector(130.f, 715.f, FT + 44.f));    // seats
		K.CollOnly(FVector(130.f, 460.f, FT), FVector(158.f, 715.f, FT + 92.f));   // back
		K.CollOnly(FVector(-140.f, 640.f, FT), FVector(40.f, 715.f, FT + 44.f));   // short run
		K.CollOnly(FVector(-140.f, 700.f, FT), FVector(40.f, 724.f, FT + 86.f));   // and its back
	}

	/** Coffee table: oak top with rounded edges, slim legs, a shelf underneath. */
	inline void CoffeeTable(FKit& K)
	{
		B& M = K.Body;
		RBox(K, M, FVector(-120.f, 510.f, FT + 31.f), FVector(-10.f, 610.f, FT + 36.f), 1.2f, K.Oak);
		K.Box(M, FVector(-118.f, 512.f, FT + 29.5f), FVector(-12.f, 608.f, FT + 31.f), Shade(K.Oak, 0.8f));
		for (const float x : { -112.f, -18.f }) for (const float y : { 518.f, 602.f }) Leg(M, FVector(x, y, FT), 29.5f, 2.f, 1.4f, K.Walnut);
		RBox(K, M, FVector(-114.f, 516.f, FT + 9.f), FVector(-16.f, 604.f, FT + 11.f), 0.6f, K.Walnut);
		K.CollOnly(FVector(-120.f, 510.f, FT), FVector(-10.f, 610.f, FT + 36.f));
	}

	/** TV sideboard on legs with three doors, a soundbar, and the slim wall-mounted TV panel behind the screen. */
	inline void TVWall(FKit& K)
	{
		B& M = K.Body;
		const float X0 = -IX, X1 = -IX + 42.f;
		for (const float y : { 468.f, 712.f }) for (const float x : { X0 + 6.f, X1 - 6.f }) Leg(M, FVector(x, y, FT), 12.f, 1.8f, 1.2f, K.Black);
		RBox(K, M, FVector(X0, 460.f, FT + 12.f), FVector(X1, 720.f, FT + 45.f), 1.f, K.Walnut);
		for (int32 d = 0; d < 3; ++d)
		{
			const float Y0 = 464.f + d * 84.f, Y1 = Y0 + 82.f;
			K.Box(M, FVector(X1 - 0.2f, Y0, FT + 15.f), FVector(X1 + 0.6f, Y1, FT + 42.f), Shade(K.Walnut, 1.1f));
			K.Box(M, FVector(X1 + 0.6f, Y0 + 34.f, FT + 38.f), FVector(X1 + 1.6f, Y1 - 34.f, FT + 39.2f), K.Steel);   // handle
		}
		K.CollOnly(FVector(X0, 460.f, FT), FVector(X1, 720.f, FT + 45.f));
		// Soundbar: dark fabric front, a little status light
		SoftBox(M, FVector(X0 + 14.f, 595.f, FT + 48.5f), FVector(5.f, 42.f, 3.5f), 2.f, B::VC(36, 38, 42));
		K.Box(M, FVector(X0 + 18.9f, 594.f, FT + 47.f), FVector(X0 + 19.2f, 596.f, FT + 47.6f), B::VC(240, 240, 240));
		// TV: slim black panel with a hairline bezel, the screen quad sits at X0 + 6.2
		RBox(K, M, FVector(X0 + 1.f, 499.f, FT + 109.f), FVector(X0 + 5.6f, 691.f, FT + 216.f), 0.8f, B::VC(22, 22, 24));
		K.Box(M, FVector(X0 + 5.6f, 500.f, FT + 110.f), FVector(X0 + 6.1f, 690.f, FT + 112.5f), B::VC(44, 44, 48));      // chin
		K.Box(M, FVector(X0 + 6.1f, 590.f, FT + 110.6f), FVector(X0 + 6.2f, 600.f, FT + 111.6f), B::VC(150, 150, 156));  // logo
		K.Box(M, FVector(X0 + 6.1f, 676.f, FT + 110.8f), FVector(X0 + 6.2f, 677.f, FT + 111.4f), B::VC(200, 40, 30));    // standby light
		K.Box(M, FVector(X0, 560.f, FT + 140.f), FVector(X0 + 1.f, 630.f, FT + 185.f), K.Black);                         // wall bracket
	}

	/** Arc floor lamp by the sofa: weighted base, slim pole, linen drum shade (the bulb is an APlanetAppliance). */
	inline void FloorLamp(FKit& K, const FVector& P)
	{
		B& M = K.Body;
		const FLinearColor Base = B::VC(46, 46, 50), Brass = B::VC(196, 160, 96), Linen = B::VC(240, 226, 196);
		Lathe(M, P, { {15.f, 0.f}, {15.f, 1.6f}, {14.f, 2.6f}, {4.f, 3.2f}, {1.4f, 4.f} }, 32, Base);
		Lathe(M, P + FVector(0.f, 0.f, 4.f), { {1.f, 0.f}, {1.f, 154.f}, {0.6f, 156.f} }, 10, Base, false, true);
		Lathe(M, P + FVector(0.f, 0.f, 96.f), { {1.5f, 0.f}, {1.5f, 3.f} }, 12, Brass);                  // switch collar
		Lathe(M, P + FVector(0.f, 0.f, 150.f), { {1.8f, 0.f}, {1.8f, 6.f} }, 12, Brass);                 // bulb holder
		// Drum shade: outer and inner skins, with a rim at each end
		Lathe(M, P + FVector(0.f, 0.f, 146.f), { {20.f, 0.f}, {16.f, 30.f} }, 36, Linen, false, false);
		Lathe(M, P + FVector(0.f, 0.f, 146.f), { {15.6f, 30.f}, {19.6f, 0.f} }, 36, Shade(Linen, 1.05f), false, false);
		Tube(M, Arc(P + FVector(0.f, 0.f, 146.f), 19.8f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 36), 0.35f, 5, Brass, true);
		Tube(M, Arc(P + FVector(0.f, 0.f, 176.f), 15.8f, FVector::ForwardVector, FVector::RightVector, 0.f, 360.f, 36), 0.35f, 5, Brass, true);
		for (int32 s = 0; s < 3; ++s)                                                                       // spider arms
		{
			const float a = s * 2.f * PI / 3.f;
			Tube(M, { P + FVector(0.f, 0.f, 156.f), P + FVector(FMath::Cos(a) * 15.6f, FMath::Sin(a) * 15.6f, 175.f) }, 0.3f, 4, Brass);
		}
	}

	// ==================================================================================
	// Bedroom: upholstered bed, bedside tables, globe lamps
	// ==================================================================================
	inline void Bed(FKit& K)
	{
		B& M = K.Body;
		const float BY1 = UY1 - WT;   // 225
		const FLinearColor Sheet = B::VC(246, 244, 238), Duvet = B::VC(204, 194, 172), Throw = B::VC(96, 120, 150), Head = B::VC(150, 140, 128);
		for (const float x : { -304.f, -116.f }) for (const float y : { 52.f, 208.f }) Leg(M, FVector(x, y, F2), 10.f, 2.6f, 2.f, K.Walnut);
		RBox(K, M, FVector(-310.f, 45.f, F2 + 10.f), FVector(-110.f, BY1 - 10.f, F2 + 30.f), 1.5f, K.Walnut);
		// Headboard: walnut back panel with upholstered channels
		RBox(K, M, FVector(-312.f, BY1 - 8.f, F2), FVector(-108.f, BY1, F2 + 112.f), 1.2f, K.Walnut);
		for (int32 c = 0; c < 6; ++c)
		{
			const float X = -297.f + c * 31.4f;
			SoftBox(M, FVector(X, BY1 - 11.f, F2 + 80.f), FVector(15.2f, 3.5f, 26.f), 3.4f, Head);
		}
		// Mattress, then the duvet (draped over the sides), the turned-down sheet and a throw at the foot
		SoftBox(M, FVector(-210.f, 130.f, F2 + 41.f), FVector(96.f, 81.f, 11.f), 4.f, Sheet);
		SoftBox(M, FVector(-210.f, 104.f, F2 + 52.f), FVector(99.f, 58.f, 6.f), 4.f, Duvet, FQuat::Identity, 1.f);
		SoftBox(M, FVector(-210.f, 160.f, F2 + 55.f), FVector(99.f, 8.f, 5.f), 4.5f, Sheet);
		SoftBox(M, FVector(-210.f, 66.f, F2 + 55.5f), FVector(100.5f, 17.f, 4.5f), 3.5f, Throw);
		// Two pillows leaning on the headboard
		const FQuat Lean(FVector::XAxisVector, FMath::DegreesToRadians(-14.f));
		for (const float x : { -258.f, -162.f })
		{
			SoftBox(M, FVector(x, 192.f, F2 + 60.f), FVector(41.f, 19.f, 6.f), 5.5f, Sheet, Lean, 2.6f);
		}
		K.CollOnly(FVector(-310.f, 45.f, F2), FVector(-110.f, BY1 - 10.f, F2 + 52.f));
		// Bedside tables: a drawer with a brass knob, on legs; a globe lamp on each (the globe is the lamp's bulb)
		for (const float x0 : { -355.f, -103.f })
		{
			for (const float dx : { 4.f, 36.f }) for (const float y : { BY1 - 36.f, BY1 - 4.f }) Leg(M, FVector(x0 + dx, y, F2), 12.f, 1.4f, 1.f, K.Walnut);
			RBox(K, M, FVector(x0, BY1 - 40.f, F2 + 12.f), FVector(x0 + 40.f, BY1, F2 + 50.f), 1.f, K.Oak);
			K.Box(M, FVector(x0 + 2.f, BY1 - 40.6f, F2 + 30.f), FVector(x0 + 38.f, BY1 - 40.f, F2 + 47.f), Shade(K.Oak, 1.08f));
			K.Box(M, FVector(x0 + 2.f, BY1 - 40.4f, F2 + 28.8f), FVector(x0 + 38.f, BY1 - 40.f, F2 + 29.4f), Shade(K.Oak, 0.7f));
			Sphere(M, FVector(x0 + 20.f, BY1 - 41.2f, F2 + 38.5f), FVector(1.f), 6, 10, B::VC(196, 160, 96));
			K.CollOnly(FVector(x0, BY1 - 40.f, F2), FVector(x0 + 40.f, BY1, F2 + 50.f));
			const FVector L(x0 + 20.f, BY1 - 20.f, F2 + 50.f);
			Lathe(M, L, { {4.2f, 0.f}, {5.8f, 2.5f}, {6.2f, 5.f}, {4.6f, 8.f}, {1.6f, 9.5f} }, 24, B::VC(118, 150, 140));
			Lathe(M, L + FVector(0.f, 0.f, 9.5f), { {1.2f, 0.f}, {1.2f, 1.6f}, {3.4f, 3.2f} }, 16, B::VC(196, 160, 96), false, false);
		}
	}

	// ==================================================================================
	// Study: office chair and reading chair, desk lamp
	// ==================================================================================
	inline void OfficeChair(FKit& K, float CY)
	{
		B& M = K.Body;
		const FLinearColor Shell = B::VC(34, 34, 38), Pad = B::VC(52, 54, 60), Chrome = K.Steel;
		// Five-star base with casters
		Lathe(M, FVector(0.f, CY, F2 + 6.f), { {4.f, 0.f}, {4.f, 3.f}, {3.f, 4.f} }, 16, Shell);
		for (int32 a = 0; a < 5; ++a)
		{
			const float t = a * 2.f * PI / 5.f + 0.3f;
			const FVector D(FMath::Cos(t), FMath::Sin(t), 0.f);
			const FVector Hub(0.f, CY, F2 + 8.f);
			Tube(M, { Hub, Hub + D * 14.f + FVector(0.f, 0.f, -1.5f), Hub + D * 27.f + FVector(0.f, 0.f, -2.5f) }, 1.3f, 6, Shell);
			const FVector W = Hub + D * 27.f + FVector(0.f, 0.f, -5.5f);
			Lathe(M, W - FVector(0.f, 0.f, 0.f), { {0.8f, 0.f}, {0.8f, 3.f} }, 8, Chrome);
			Sphere(M, W + FVector(0.f, 0.f, -0.6f), FVector(2.4f, 1.6f, 2.4f), 6, 10, Shell);
		}
		// Gas lift and the mechanism under the seat
		Lathe(M, FVector(0.f, CY, F2 + 10.f), { {2.8f, 0.f}, {2.8f, 18.f}, {1.8f, 19.f} }, 14, Shell);
		Lathe(M, FVector(0.f, CY, F2 + 29.f), { {1.8f, 0.f}, {1.8f, 9.f} }, 14, Chrome);
		K.Box(M, FVector(-10.f, CY - 8.f, F2 + 38.f), FVector(10.f, CY + 8.f, F2 + 42.f), Shell);
		// Seat and back, with a spine joining them
		SoftBox(M, FVector(0.f, CY, F2 + 46.5f), FVector(25.f, 24.f, 4.5f), 4.f, Pad, FQuat::Identity, 1.f);
		Tube(M, { FVector(0.f, CY + 10.f, F2 + 41.f), FVector(0.f, CY + 29.f, F2 + 43.f), FVector(0.f, CY + 31.f, F2 + 66.f) }, 1.4f, 8, Chrome);
		const FQuat Lean(FVector::XAxisVector, FMath::DegreesToRadians(10.f));
		SoftBox(M, FVector(0.f, CY + 29.f, F2 + 84.f), FVector(23.f, 3.f, 24.f), 4.f, Pad, Lean);
		SoftBox(M, FVector(0.f, CY + 32.f, F2 + 84.f), FVector(21.f, 1.5f, 22.f), 3.f, Shell, Lean);
		// Arms: posts from the mechanism, pads on top
		for (const float s : { -1.f, 1.f })
		{
			Tube(M, { FVector(s * 9.f, CY + 4.f, F2 + 40.f), FVector(s * 26.f, CY + 4.f, F2 + 42.f), FVector(s * 27.f, CY + 2.f, F2 + 64.f) }, 1.2f, 8, Shell);
			SoftBox(M, FVector(s * 27.f, CY - 1.f, F2 + 65.5f), FVector(3.f, 12.f, 1.5f), 1.4f, Pad);
		}
	}

	inline void ReadingChair(FKit& K)
	{
		B& M = K.Body;
		const FLinearColor Cloth = B::VC(206, 150, 64), Deep = Shade(Cloth, 0.85f);
		for (const float x : { 234.f, 312.f }) for (const float y : { -562.f, -488.f }) Leg(M, FVector(x, y, F2), 12.f, 2.f, 1.3f, K.Walnut);
		SoftBox(M, FVector(272.f, -525.f, F2 + 20.f), FVector(46.f, 42.f, 8.f), 3.f, Deep);
		SoftBox(M, FVector(266.f, -525.f, F2 + 34.f), FVector(37.f, 30.f, 6.5f), 4.f, Cloth, FQuat::Identity, 1.4f);
		// Arms and back, all rounded
		for (const float y : { -560.f, -490.f })
		{
			SoftBox(M, FVector(272.f, y, F2 + 40.f), FVector(46.f, 7.f, 20.f), 6.f, Cloth);
		}
		SoftBox(M, FVector(310.f, -525.f, F2 + 56.f), FVector(8.f, 42.f, 42.f), 7.f, Cloth);
		const FQuat Lean(FVector::YAxisVector, FMath::DegreesToRadians(-8.f));
		SoftBox(M, FVector(297.f, -525.f, F2 + 63.f), FVector(6.f, 28.f, 21.f), 5.5f, Deep, Lean);
		K.CollOnly(FVector(230.f, -560.f, F2), FVector(300.f, -490.f, F2 + 40.f));
		K.CollOnly(FVector(300.f, -567.f, F2), FVector(318.f, -483.f, F2 + 98.f));
	}

	/** Desk lamp: weighted base, sprung twin-rod arms with knuckles, cone shade over the bulb (at Bulb). */
	inline void DeskLamp(FKit& K, const FVector& Base, const FVector& Bulb)
	{
		B& M = K.Body;
		const FLinearColor Paint = K.Frame, Knob = B::VC(196, 160, 96);
		Lathe(M, Base, { {8.f, 0.f}, {8.f, 1.6f}, {7.2f, 2.6f}, {2.f, 3.f} }, 28, Paint);
		Lathe(M, Base + FVector(4.4f, 0.f, 2.4f), { {1.1f, 0.f}, {1.1f, 0.8f}, {0.f, 0.9f} }, 10, B::VC(210, 60, 50));   // switch
		const FVector J0 = Base + FVector(0.f, 0.f, 4.f);
		const FVector J1 = Base + FVector(0.f, 10.f, 42.f);
		const FVector J2 = Bulb + FVector(0.f, -4.f, 8.f);
		const FQuat AlongX(FVector::YAxisVector, FMath::DegreesToRadians(90.f));
		for (const FVector& J : { J0, J1, J2 }) Lathe(M, J + FVector(-2.f, 0.f, 0.f), { {1.5f, 0.f}, {1.5f, 4.f} }, 12, Knob, true, true, AlongX);
		for (const float s : { -1.f, 1.f })
		{
			Tube(M, { J0 + FVector(s * 1.1f, 0.f, 0.f), J1 + FVector(s * 1.1f, 0.f, 0.f) }, 0.45f, 6, Paint);
			Tube(M, { J1 + FVector(s * 1.1f, 0.f, 0.f), J2 + FVector(s * 1.1f, 0.f, 0.f) }, 0.45f, 6, Paint);
		}
		// Springs: thin coils along the lower arm
		{
			TArray<FVector> Coil;
			const FVector A = J0 + (J1 - J0) * 0.25f + FVector(2.4f, 0.f, 0.f), D = (J1 - J0) * 0.45f;
			FVector T1, T2;
			TangentBasis(D.GetSafeNormal(), T1, T2);
			for (int32 k = 0; k <= 60; ++k)
			{
				const float t = k / 60.f, a = t * 2.f * PI * 14.f;
				Coil.Add(A + D * t + (T1 * FMath::Cos(a) + T2 * FMath::Sin(a)) * 0.5f);
			}
			Tube(M, Coil, 0.12f, 4, K.Steel);
		}
		// Shade opening downwards, with an inner skin so it isn't see-through from below
		const FVector S = Bulb + FVector(0.f, 0.f, -2.5f);
		Lathe(M, S, { {7.5f, 0.f}, {6.4f, 4.f}, {3.6f, 8.f}, {2.2f, 10.f}, {0.f, 10.6f} }, 24, Paint, false, true);
		Lathe(M, S, { {3.4f, 7.8f}, {6.1f, 4.f}, {7.2f, 0.f} }, 24, B::VC(236, 236, 230), false, false);
	}

	// ==================================================================================
	// Loungers (beach terrace and roof terrace): lying along Y, head end at +Y
	// ==================================================================================
	inline void Lounger(FKit& K, float X, float Y0, float Z)
	{
		B& M = K.Body;
		const float Y1 = Y0 + 190.f;
		const FLinearColor Teak = B::VC(164, 112, 66), TeakDk = B::VC(140, 94, 54), Alu = K.Steel, Pad = B::VC(240, 236, 226);
		// Aluminium frame: two side rails, cross bars, four legs
		for (const float s : { -1.f, 1.f })
		{
			Tube(M, { FVector(X + s * 32.f, Y0 + 2.f, Z + 24.f), FVector(X + s * 32.f, Y1 - 56.f, Z + 24.f) }, 1.4f, 8, Alu);
			for (const float y : { Y0 + 8.f, Y1 - 64.f })
			{
				Tube(M, { FVector(X + s * 32.f, y, Z + 24.f), FVector(X + s * 31.f, y + (y < Y0 + 50.f ? -2.f : 2.f), Z + 1.f) }, 1.2f, 8, Alu);
				Sphere(M, FVector(X + s * 31.f, y + (y < Y0 + 50.f ? -2.f : 2.f), Z + 1.f), FVector(2.f, 2.f, 1.2f), 4, 8, K.Black);
			}
		}
		for (const float y : { Y0 + 3.f, Y1 - 58.f }) Tube(M, { FVector(X - 32.f, y, Z + 24.f), FVector(X + 32.f, y, Z + 24.f) }, 1.2f, 8, Alu);
		// Teak slats on the flat part
		for (float y = Y0 + 4.f; y < Y1 - 62.f; y += 9.f)
		{
			RBox(K, M, FVector(X - 31.f, y, Z + 25.f), FVector(X + 31.f, y + 7.f, Z + 28.f), 0.5f, (int32((y - Y0) / 9.f) % 2) ? Teak : TeakDk);
		}
		// Backrest: frame and slats tilted up 40 degrees
		const FQuat Q(FVector::XAxisVector, FMath::DegreesToRadians(40.f));
		const FVector Hinge(X, Y1 - 60.f, Z + 26.f);
		auto Back = [&](float Along, float Up) { return Hinge + Q.RotateVector(FVector(0.f, Along, Up)); };
		for (const float s : { -1.f, 1.f })
		{
			Tube(M, { Back(0.f, -2.f) + FVector(s * 32.f, 0.f, 0.f), Back(70.f, -2.f) + FVector(s * 32.f, 0.f, 0.f) }, 1.3f, 8, Alu);
			Tube(M, { Back(40.f, -2.f) + FVector(s * 31.f, 0.f, 0.f), FVector(X + s * 31.f, Y1 - 30.f, Z + 24.f) }, 0.9f, 6, Alu);   // prop
		}
		for (float a = 2.f; a < 68.f; a += 9.f)
		{
			K.OBox(M, Back(a + 3.5f, -0.5f), FVector(31.f, 3.5f, 1.5f), Q, (int32(a / 9.f) % 2) ? Teak : TeakDk);
		}
		// Cushions
		SoftBox(M, FVector(X, (Y0 + Y1 - 62.f) * 0.5f, Z + 32.5f), FVector(31.f, (Y1 - 62.f - Y0) * 0.5f - 2.f, 4.5f), 3.5f, Pad, FQuat::Identity, 0.8f);
		SoftBox(M, Back(35.f, 4.5f), FVector(31.f, 33.f, 4.f), 3.5f, Pad, Q, 0.8f);
		SoftBox(M, Back(62.f, 11.f), FVector(22.f, 7.f, 4.f), 4.f, Shade(Pad, 0.94f), Q, 1.5f);   // head pillow
		K.CollOnly(FVector(X - 34.f, Y0, Z), FVector(X + 34.f, Y1 - 50.f, Z + 37.f));
	}

	// ==================================================================================
	// Kitchen: under-mounted sink with a gooseneck mixer tap (the water is an APlanetAppliance)
	// ==================================================================================
	/** The counter run (cabinets + worktop) with a real sink bowl cut into it between SX0 and SX1. */
	inline void CounterWithSink(FKit& K, const FLinearColor& Cab, const FLinearColor& Top, float SX0, float SX1, float SY0, float SY1, float BowlZ)
	{
		B& M = K.Body;
		const float X0 = -IX, X1 = 180.f, Y0 = -IY, Y1 = -IY + 62.f, CabTop = FT + 86.f, WTop = FT + 90.f;
		// Cabinets, leaving room for the bowl
		K.Box(M, FVector(X0, Y0, FT), FVector(SX0, Y1, CabTop), Cab);
		K.Box(M, FVector(SX1, Y0, FT), FVector(X1, Y1, CabTop), Cab);
		K.Box(M, FVector(SX0, Y0, FT), FVector(SX1, Y1, BowlZ - 2.f), Cab);
		K.Box(M, FVector(SX0, SY1, BowlZ - 2.f), FVector(SX1, Y1, CabTop), Cab);   // front of the sink cabinet
		K.Box(M, FVector(SX0, Y0, BowlZ - 2.f), FVector(SX1, SY0, CabTop), Cab);   // behind the bowl
		K.CollOnly(FVector(X0, Y0, FT), FVector(X1, Y1, CabTop));
		// Worktop in four pieces around the hole
		K.Box(M, FVector(X0, Y0, CabTop), FVector(SX0, Y1 + 4.f, WTop), Top);
		K.Box(M, FVector(SX1, Y0, CabTop), FVector(X1 + 4.f, Y1 + 4.f, WTop), Top);
		K.Box(M, FVector(SX0, Y0, CabTop), FVector(SX1, SY0, WTop), Top);
		K.Box(M, FVector(SX0, SY1, CabTop), FVector(SX1, Y1 + 4.f, WTop), Top);
		K.CollOnly(FVector(X0, Y0, CabTop), FVector(X1 + 4.f, Y1 + 4.f, WTop));
		// Steel bowl: floor, four walls, a polished lip and a drain
		const FLinearColor Steel = K.Steel, Bowl = Shade(K.Steel, 0.62f);
		K.Box(M, FVector(SX0, SY0, BowlZ - 2.f), FVector(SX1, SY1, BowlZ), Bowl);
		K.Box(M, FVector(SX0, SY0, BowlZ), FVector(SX0 + 0.8f, SY1, WTop), Bowl);
		K.Box(M, FVector(SX1 - 0.8f, SY0, BowlZ), FVector(SX1, SY1, WTop), Bowl);
		K.Box(M, FVector(SX0, SY0, BowlZ), FVector(SX1, SY0 + 0.8f, WTop), Bowl);
		K.Box(M, FVector(SX0, SY1 - 0.8f, BowlZ), FVector(SX1, SY1, WTop), Bowl);
		for (const float d : { 0.f, 1.f })
		{
			K.Box(M, FVector(SX0 - 1.2f, d ? SY1 - 0.2f : SY0 - 1.2f, WTop), FVector(SX1 + 1.2f, d ? SY1 + 1.2f : SY0 + 0.2f, WTop + 0.3f), Steel);
			K.Box(M, FVector(d ? SX1 - 0.2f : SX0 - 1.2f, SY0, WTop), FVector(d ? SX1 + 1.2f : SX0 + 0.2f, SY1, WTop + 0.3f), Steel);
		}
		const FVector Drain((SX0 + SX1) * 0.5f, (SY0 + SY1) * 0.5f, BowlZ);
		Lathe(M, Drain, { {4.f, 0.f}, {4.f, 0.15f}, {0.f, 0.15f} }, 20, Steel, false, true);
		Lathe(M, Drain, { {2.4f, 0.16f}, {0.f, 0.2f} }, 16, K.Black, false, true);
		for (int32 r = 0; r < 4; ++r) K.Box(M, FVector(Drain.X - 2.2f, Drain.Y - 1.5f + r, BowlZ + 0.2f), FVector(Drain.X + 2.2f, Drain.Y - 1.2f + r, BowlZ + 0.25f), Steel);
	}

	/** Gooseneck mixer standing at Base (on the worktop) with its outlet over Outlet. */
	inline void KitchenTap(FKit& K, const FVector& Base, const FVector& Outlet)
	{
		B& M = K.Body;
		const FLinearColor Chrome = B::VC(214, 218, 222);
		Lathe(M, Base, { {3.2f, 0.f}, {3.2f, 0.6f}, {2.6f, 1.2f}, {2.4f, 12.f}, {2.f, 14.f} }, 20, Chrome);
		// Neck: up, over in an arc, down to the outlet
		const float Top = Outlet.Z + 14.f, Rr = (Outlet.Y - Base.Y) * 0.5f;
		TArray<FVector> Path = { Base + FVector(0.f, 0.f, 13.f), FVector(Base.X, Base.Y, Top - Rr) };
		for (int32 k = 1; k < 16; ++k)
		{
			const float a = PI * k / 16.f;
			Path.Add(FVector(Base.X, Base.Y + Rr - FMath::Cos(a) * Rr, Top - Rr + FMath::Sin(a) * Rr));
		}
		Path.Add(FVector(Outlet.X, Outlet.Y, Top - Rr));
		Path.Add(FVector(Outlet.X, Outlet.Y, Outlet.Z + 2.f));
		Tube(M, Path, 1.3f, 12, Chrome);
		Lathe(M, FVector(Outlet.X, Outlet.Y, Outlet.Z), { {1.6f, 0.f}, {1.6f, 2.4f} }, 14, Chrome);
		Lathe(M, FVector(Outlet.X, Outlet.Y, Outlet.Z - 0.05f), { {1.2f, 0.f}, {0.f, 0.f} }, 12, B::VC(90, 94, 98), false, false);
		// Single lever on the side of the body
		const FVector Pivot = Base + FVector(-2.4f, 0.f, 9.f);
		Sphere(M, Pivot, FVector(1.4f), 6, 10, Chrome);
		Tube(M, { Pivot, Pivot + FVector(-8.f, 0.f, 3.f), Pivot + FVector(-11.f, 0.f, 3.6f) }, 0.6f, 8, Chrome);
	}
}
