// The loading screen (see PlanetLoading.h). Painted by the movie player's loading thread while the game thread is
// stuck in LoadMap, so nothing here may touch a UObject: plain Slate drawing, the default (composite, CJK) font,
// and the build step handed over under a lock.
#include "PlanetLoading.h"

#include "MoviePlayer.h"
#include "Widgets/SLeafWidget.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Math/RandomStream.h"
#include "Misc/ScopeLock.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"

namespace PlanetLoadingDetail
{
	static FCriticalSection StageLock;
	static FString StageText;
	static float StageProgress = 0.f;

	static const FLinearColor Top(0.006f, 0.009f, 0.03f, 1.f);
	static const FLinearColor Bottom(0.026f, 0.014f, 0.068f, 1.f);

	// One dot of the globe: where it sits on the unit sphere and what it is
	struct FGlobeDot { FVector3f P; uint8 Kind; };   // 0 sea, 1 land, 2 ice

	static const TArray<FGlobeDot>& GlobeDots()
	{
		static TArray<FGlobeDot> Dots;
		if (Dots.Num() == 0)
		{
			// a few made-up continents: caps of the sphere round random centres, their coasts wobbled
			FRandomStream Rng(11);
			TArray<FVector4f> Lands;   // centre, angular radius
			for (int32 c = 0; c < 8; ++c)
			{
				const FVector3f Ctr = FVector3f(Rng.GetUnitVector() * FVector(1.0, 1.0, 0.7)).GetSafeNormal();
				Lands.Add(FVector4f(Ctr.X, Ctr.Y, Ctr.Z, Rng.FRandRange(0.28f, 0.6f)));
			}
			const int32 N = 1100;
			const float Golden = PI * (3.f - FMath::Sqrt(5.f));
			for (int32 i = 0; i < N; ++i)
			{
				const float Z = 1.f - 2.f * (i + 0.5f) / N, Rr = FMath::Sqrt(1.f - Z * Z);
				const FVector3f D(FMath::Cos(Golden * i) * Rr, FMath::Sin(Golden * i) * Rr, Z);
				const float Wobble = 0.1f * FMath::Sin(7.f * D.X + 2.f) * FMath::Cos(6.f * D.Y - 1.f) + 0.06f * FMath::Sin(11.f * D.Z);
				bool bLand = false;
				for (const FVector4f& L : Lands)
				{
					bLand |= FMath::Acos(FMath::Clamp(FVector3f::DotProduct(D, FVector3f(L.X, L.Y, L.Z)), -1.f, 1.f)) < L.W + Wobble;
				}
				const uint8 Kind = FMath::Abs(D.Z) > 0.88f ? 2 : bLand ? 1 : 0;
				Dots.Add({ D, Kind });
			}
		}
		return Dots;
	}
}

class SPlanetLoadingScreen : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPlanetLoadingScreen) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		T0 = FPlatformTime::Seconds();
		PlanetLoadingDetail::GlobeDots();
		FRandomStream Rng(7);
		for (int32 i = 0; i < 150; ++i)
		{
			Stars.Add(FVector4f(Rng.FRand(), Rng.FRand(), Rng.FRandRange(0.6f, 1.6f), Rng.FRandRange(0.f, 2.f * PI)));
		}
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1280.f, 720.f); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		using namespace PlanetLoadingDetail;
		const double Now = FPlatformTime::Seconds();
		const float T = float(Now - T0);
		const float Dt = LastPaint > 0.0 ? FMath::Clamp(float(Now - LastPaint), 0.f, 0.1f) : 0.f;
		LastPaint = Now;
		const FVector2f Size = FVector2f(G.GetLocalSize());
		const float W = Size.X, H = Size.Y, U = H / 100.f;

		auto Disc = [&](int32 L, const FVector2f& C, float Radius, const FLinearColor& Col)
		{
			const FSlateRoundedBoxBrush B(FLinearColor::White, Radius);
			FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(FVector2f(2.f * Radius, 2.f * Radius), FSlateLayoutTransform(C - FVector2f(Radius, Radius))), &B, ESlateDrawEffect::None, Col);
		};
		auto Bar = [&](int32 L, const FVector2f& Pos, const FVector2f& Sz, const FLinearColor& Col)
		{
			const FSlateRoundedBoxBrush B(FLinearColor::White, Sz.Y * 0.5f);
			FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(Sz, FSlateLayoutTransform(Pos)), &B, ESlateDrawEffect::None, Col);
		};
		auto Label = [&](int32 L, const FString& Text, float Y, float Px, bool bBold, const FLinearColor& Col, int32 Spacing = 0)
		{
			FSlateFontInfo F = FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), FMath::Max(6, FMath::RoundToInt(Px * 0.75f)));
			F.LetterSpacing = Spacing;
			const FVector2f M = FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, F));
			FSlateDrawElement::MakeText(Out, L, G.ToPaintGeometry(M, FSlateLayoutTransform(FVector2f(W * 0.5f - M.X * 0.5f, Y))), Text, F, ESlateDrawEffect::None, Col);
		};

		// ---- The night sky ----
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2D(0.f, 0.f), Top));
		Stops.Add(FSlateGradientStop(FVector2D(0.f, H), Bottom));
		FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(), Stops, Orient_Horizontal);
		++Layer;
		for (const FVector4f& S : Stars)
		{
			const float A = 0.25f + 0.75f * FMath::Abs(FMath::Sin(T * 1.3f * S.Z + S.W));
			Disc(Layer, FVector2f(S.X * W, S.Y * H), S.Z * 0.16f * U, FLinearColor(1.f, 0.97f, 0.9f, 0.85f * A));
		}
		++Layer;

		// ---- The little planet ----
		const float R = 19.f * U;
		const FVector2f C(W * 0.5f, H * 0.4f + FMath::Sin(T * 1.1f) * 0.6f * U);
		for (int32 i = 5; i >= 1; --i) Disc(Layer, C, R * (1.f + 0.09f * i), FLinearColor(0.35f, 0.55f, 1.f, 0.035f));
		++Layer;

		// the ring: tilted, its far half behind the globe and its near half in front, a moon going round on it
		const float Tilt = FMath::DegreesToRadians(-16.f), RA = R * 1.7f, RB = R * 0.36f;
		auto RingPoint = [&](float A)
		{
			const FVector2f Q(RA * FMath::Cos(A), RB * FMath::Sin(A));
			return C + FVector2f(Q.X * FMath::Cos(Tilt) - Q.Y * FMath::Sin(Tilt), Q.X * FMath::Sin(Tilt) + Q.Y * FMath::Cos(Tilt));
		};
		auto Ring = [&](int32 L, float A0, float A1, float Alpha)
		{
			TArray<FVector2f> P;
			for (int32 i = 0; i <= 48; ++i) P.Add(RingPoint(FMath::Lerp(A0, A1, i / 48.f)));
			FSlateDrawElement::MakeLines(Out, L, G.ToPaintGeometry(), P, ESlateDrawEffect::None, FLinearColor(1.f, 0.88f, 0.72f, Alpha), true, FMath::Max(1.5f, 0.55f * U));
		};
		const float MoonA = FMath::Fmod(T * 0.8f, 2.f * PI);
		const bool bMoonBehind = MoonA > PI;
		Ring(Layer, PI, 2.f * PI, 0.5f);
		if (bMoonBehind) Disc(Layer, RingPoint(MoonA), 1.6f * U, FLinearColor(1.f, 0.86f, 0.62f, 0.8f));
		++Layer;

		// the globe: a dark disc and dots on the turning sphere (sea, land, ice), lit from the upper left
		Disc(Layer, C, R * 1.02f, FLinearColor(0.05f, 0.1f, 0.24f, 1.f));
		++Layer;
		const float Spin = T * 0.32f, TiltX = -0.38f;
		const float CS = FMath::Cos(Spin), SS = FMath::Sin(Spin), CT = FMath::Cos(TiltX), ST = FMath::Sin(TiltX);
		const FVector3f Light = FVector3f(-0.55f, 0.6f, 0.55f).GetSafeNormal();
		for (const FGlobeDot& D : GlobeDots())
		{
			const FVector3f A(D.P.X * CS - D.P.Y * SS, D.P.X * SS + D.P.Y * CS, D.P.Z);
			const FVector3f V(A.X, A.Y * CT - A.Z * ST, A.Y * ST + A.Z * CT);   // x right, y towards you, z up
			if (V.Y <= 0.05f) continue;
			const float Shade = 0.35f + 0.65f * FMath::Max(0.f, FVector3f::DotProduct(V, Light));
			FLinearColor Col = D.Kind == 2 ? FLinearColor(0.93f, 0.97f, 1.f, 1.f) : D.Kind == 1 ? FLinearColor(0.47f, 0.86f, 0.42f, 1.f) : FLinearColor(0.3f, 0.6f, 0.98f, 0.6f);
			Col.R *= Shade; Col.G *= Shade; Col.B *= Shade;
			Col.A *= FMath::Clamp((V.Y - 0.05f) * 4.f, 0.f, 1.f);
			const float Dot = R * (D.Kind == 0 ? 0.055f : 0.075f) * (0.45f + 0.55f * V.Y);
			Disc(Layer, C + FVector2f(V.X, -V.Z) * R * 0.97f, Dot * 0.5f, Col);
		}
		++Layer;
		Ring(Layer, 0.f, PI, 0.95f);
		if (!bMoonBehind) Disc(Layer, RingPoint(MoonA), 1.6f * U, FLinearColor(1.f, 0.86f, 0.62f, 1.f));
		++Layer;

		// ---- Name, what is being built, and how far ----
		FString Stage;
		float Target = 0.f;
		{
			FScopeLock L(&StageLock);
			Stage = StageText;
			Target = StageProgress;
		}
		Label(Layer, TEXT("TINY PLANET"), H * 0.72f, 5.2f * U, true, FLinearColor(1.f, 0.95f, 0.86f, 1.f), 260);
		const int32 Dots = int32(T * 2.5f) % 4;
		Label(Layer, (Stage.IsEmpty() ? FString(TEXT("正在准备")) : Stage) + FString::ChrN(Dots, TEXT('.')) + FString::ChrN(3 - Dots, TEXT(' ')),
			H * 0.8f, 2.9f * U, false, FLinearColor(0.76f, 0.8f, 0.9f, 1.f));
		// the bar creeps forward on its own between steps (never past the next one), so it never looks stuck
		Shown = FMath::Min(FMath::Max(Shown + Dt * 0.04f, Shown + (Target - Shown) * FMath::Min(1.f, Dt * 5.f)), FMath::Min(Target + 0.08f, 0.98f));
		const float BW = FMath::Min(W * 0.32f, 60.f * U), BH = 1.1f * U;
		const FVector2f BP(W * 0.5f - BW * 0.5f, H * 0.87f);
		Bar(Layer, BP, FVector2f(BW, BH), FLinearColor(1.f, 1.f, 1.f, 0.12f));
		++Layer;
		const float Fill = FMath::Max(BH, BW * Shown);
		Bar(Layer, BP, FVector2f(Fill, BH), FLinearColor(1.f, 0.82f, 0.42f, 1.f));
		++Layer;
		const float Glint = FMath::Fmod(T * 0.7f, 1.f) * Fill;
		Bar(Layer, BP + FVector2f(FMath::Max(0.f, Glint - 3.f * U), 0.f), FVector2f(FMath::Min(6.f * U, Fill), BH), FLinearColor(1.f, 1.f, 1.f, 0.35f * FMath::Sin(FMath::Fmod(T * 0.7f, 1.f) * PI)));
		return Layer + 1;
	}

private:
	double T0 = 0.0;
	mutable double LastPaint = 0.0;
	mutable float Shown = 0.f;
	TArray<FVector4f> Stars;   // x, y (0..1), size, twinkle phase
};

void PlanetLoading::ShowForNextLoad()
{
	if (!IsMoviePlayerEnabled() || !GetMoviePlayer()) return;
	SetStage(TEXT("正在准备"), 0.03f);
	FLoadingScreenAttributes A;
	A.WidgetLoadingScreen = SNew(SPlanetLoadingScreen);
	A.bAutoCompleteWhenLoadingCompletes = true;
	A.bMoviesAreSkippable = false;
	A.MinimumLoadingScreenDisplayTime = 1.2f;
	GetMoviePlayer()->SetupLoadingScreen(A);
}

void PlanetLoading::SetStage(const FString& Text, float Progress)
{
	using namespace PlanetLoadingDetail;
	FScopeLock L(&StageLock);
	StageText = Text;
	StageProgress = FMath::Clamp(Progress, 0.f, 1.f);
}

void PlanetLoading::Preview(bool bShow)
{
	static TSharedPtr<SWidget> Shown;
	UGameViewportClient* VC = GEngine ? GEngine->GameViewport : nullptr;
	if (!VC) return;
	if (Shown.IsValid()) { VC->RemoveViewportWidgetContent(Shown.ToSharedRef()); Shown.Reset(); }
	if (bShow)
	{
		Shown = SNew(SPlanetLoadingScreen);
		VC->AddViewportWidgetContent(Shown.ToSharedRef(), 1000);
	}
}

FLinearColor PlanetLoading::SkyTop() { return PlanetLoadingDetail::Top; }
FLinearColor PlanetLoading::SkyBottom() { return PlanetLoadingDetail::Bottom; }
