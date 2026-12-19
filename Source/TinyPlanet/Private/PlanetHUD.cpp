#include "PlanetHUD.h"
#include "PlanetLoading.h"
#include "PlanetUser.h"
#include "PlanetPlayerController.h"
#include "PlanetVehicle.h"
#include "PlanetCharacter.h"
#include "PlanetInteract.h"
#include "PlanetWorld.h"
#include "PlanetMovementComponent.h"
#include "PlanetRocket.h"
#include "PlanetClock.h"
#include "PlanetFont.h"
#include "PlanetDaily.h"
#include "PlanetWaypoint.h"
#include "PlanetInteract.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "CanvasItem.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

namespace
{
	// Runtime UFont wrapping Slate's default composite font (CJK fallback), so Chinese text renders
	FSlateFontInfo HudFont(float Size, bool bBold)
	{
		return PlanetFont::Get(Size, bBold);
	}

	const TCHAR* WeekdayName(const FDateTime& T)
	{
		static const TCHAR* Names[7] = { TEXT("周一"), TEXT("周二"), TEXT("周三"), TEXT("周四"), TEXT("周五"), TEXT("周六"), TEXT("周日") };
		return Names[int32(T.GetDayOfWeek()) % 7];
	}

	FString OffsetText(float Hours)
	{
		const int32 Minutes = FMath::RoundToInt(Hours * 60.f);
		const int32 A = FMath::Abs(Minutes);
		return A % 60 == 0 ? FString::Printf(TEXT("UTC%s%d"), Minutes < 0 ? TEXT("-") : TEXT("+"), A / 60)
		                   : FString::Printf(TEXT("UTC%s%d:%02d"), Minutes < 0 ? TEXT("-") : TEXT("+"), A / 60, A % 60);
	}

	const FLinearColor Accent(0.45f, 0.85f, 1.f);
	const FLinearColor Soft(0.9f, 0.92f, 0.95f, 0.92f);
	const FLinearColor HighlightKey(1.f, 0.85f, 0.4f);
}

APlanetWorld* APlanetHUD::FindPlanet() const
{
	if (APlanetWorld* Main = APlanetWorld::FindMain(this)) return Main;   // the clock, the look and the map live on the home planet
	return nullptr;
}

void APlanetHUD::Text(const FString& Str, float X, float Y, float Size, const FLinearColor& Color, bool bBold, bool bCentre)
{
	FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Str), HudFont(Size * S, bBold), Color);
	Item.bCentreX = bCentre;
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.75f));
	Canvas->DrawItem(Item);
}

FVector2D APlanetHUD::Measure(const FString& Str, float Size, bool bBold) const
{
	if (!FSlateApplication::IsInitialized()) return FVector2D(Str.Len() * Size * S, Size * S * 1.4f);
	const TSharedRef<FSlateFontMeasure> M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	return M->Measure(Str, HudFont(Size * S, bBold));
}

void APlanetHUD::Rect(float X, float Y, float W, float H, const FLinearColor& Color)
{
	FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Color);
	Tile.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Tile);
}

void APlanetHUD::Frame(float X, float Y, float W, float H, const FLinearColor& Color, float Thick)
{
	FCanvasBoxItem Box(FVector2D(X, Y), FVector2D(W, H));
	Box.SetColor(Color);
	Box.LineThickness = Thick;
	Canvas->DrawItem(Box);
}

void APlanetHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas) return;
	S = FMath::Max(0.8f, Canvas->ClipY / 900.f);
	bTouch = APlanetPlayerController::IsTouchUI();
	SafeL = SafeR = 0.f;
	if (const APlanetPlayerController* TPC = Cast<APlanetPlayerController>(PlayerOwner))
	{
		SafeL = TPC->GetSafeInsets().X;
		SafeR = TPC->GetSafeInsets().Y;
	}
	BarHits.Reset();
	APlanetWorld* Planet = FindPlanet();
	const APlanetCharacter* C = Cast<APlanetCharacter>(GetOwningPawn());
	// The way in: nothing but the dive (and the sky of the loading screen lifting off it) until it has nearly landed
	if (C && C->IsIntroPlaying() && C->GetIntro() < 0.8f)
	{
		DrawIntro(C);
		return;
	}
	if (C && C->IsMapOpen() && Planet)
	{
		DrawMap(Planet, C);
		DrawTouch(C);
		DrawFade(C);
		return;
	}
	MapHits.Reset();

	// ---- Top left: title, controls, status ----
	float Y = 16.f * S;
	const float X = 22.f * S + SafeL;
	const float Line = 19.f * S;
	const bool bBusy = C && (C->GetBoard() || C->IsClockPanelOpen());
	const bool bPhoto = C && C->IsPhotoMode();
	if (bPhoto)
	{
		DrawViewfinder(C);
		DrawPhotoThumb(C);
		DrawTouch(C);
		return;
	}
	{
		// the game mark: a little ringed planet, then the name
		const float Mark = 20.f * S;
		const FVector2D TSz = Measure(TEXT("TINY PLANET"), 13.f, true);
		DrawLogoMark(X + Mark * 0.5f, Y + TSz.Y * 0.5f, Mark);
		Text(TEXT("TINY PLANET"), X + Mark + 6.f * S, Y, 13.f, Accent, true);
		// which planet this is; a visit says whose
		const bool bVisit = PlanetUser::IsVisiting();
		const FString Where = bVisit ? FString::Printf(TEXT("做客：%s 的「%s」"), *PlanetUser::GetVisit().Owner, *PlanetUser::CurrentPlanet().Name)
			: PlanetUser::IsLoggedIn() ? FString::Printf(TEXT("「%s」"), *PlanetUser::CurrentPlanet().Name) : FString();
		if (!Where.IsEmpty()) Text(Where, X + Mark + 6.f * S + TSz.X + 8.f * S, Y + 0.5f * S, 12.f, bVisit ? FLinearColor(1.f, 0.82f, 0.45f) : Soft, bVisit);
	}
	Y += Line * 1.15f;
	if (!bBusy && !bTouch)
	{
		Text(TEXT("WASD 移动 · 鼠标 视角 · 滚轮 缩放（推到最近 = 第一人称）· V 切换人称 · Shift 冲刺"), X, Y, 10.5f, Soft); Y += Line;
		Text(TEXT("空格 跳（按住 = 喷气背包一直往上飞，松开 = 展翼滑翔下来，Ctrl 收翅）· 走向峭壁 = 攀爬· F 悬停飞行 · 按住 T 预览一天 · Tab 世界时钟 · M 星图传送 · H 回家 · B 去码头 · J 去飞机 · K 去空中平台 · L 去火箭站 · P 画风（卡通 / 写实）· Y 许愿（随时都能打开）· O 用户设置（许愿用的大模型和钥匙）· I 星球（我的星球、联机、拜访别人）· U 换人"), X, Y, 10.5f, Soft); Y += Line;
		Text(TEXT("E 使用 / 上下车 · 左键 拿起·放下 · 右键 扔 · 按住 R + 鼠标 转动手里的东西 · Esc 退出当前操作"), X, Y, 10.5f, Soft); Y += Line;
		Text(TEXT("X 观察（小东西举到眼前、切到第一人称，鼠标转着看，滚轮拉近）· Z 打开 / 合上（箱盖、书、瓶盖、切水果……）"), X, Y, 10.5f, Soft); Y += Line;
		Text(TEXT("技能栏 1–8：冲刺 · 拾取 · 收进背包 · 取出 · 放下 · 丢掉 · 跳跃 · 使用 · G 切换到生活（打电话、拍照、喝咖啡……）"), X, Y, 10.5f, Soft); Y += Line;
	}

	if (C && Planet)
	{
		Y += Line * 0.4f;
		const FDateTime T = Planet->GetClockLocalTime();
		FString Clock = FString::Printf(TEXT("%s · %d年%d月%d日 %s %s · %s · 太阳高度 %.0f°%s"), *Planet->GetClockPlaceName(), T.GetYear(), T.GetMonth(), T.GetDay(),
			WeekdayName(T), *T.ToString(TEXT("%H:%M")), *OffsetText(Planet->GetClockUtcOffset()), Planet->GetClockSunElevation(),
			Planet->IsTimePreviewing() ? TEXT("（预览中）") : TEXT(""));
		if (!Planet->bSyncRealTime)
		{
			const int32 Minutes = FMath::FloorToInt(Planet->GetTimeOfDay() * 24.f * 60.f);
			Clock = FString::Printf(TEXT("星球时间 %02d:%02d"), Minutes / 60, Minutes % 60);
		}
		if (const APlanetVehicle* Car = C->GetDrivenVehicle())
		{
			Text(Car->GetStatusLine(C->IsSprinting()), X, Y, 11.5f, Accent, true); Y += Line;
			Text(Clock, X, Y, 10.5f, Soft); Y += Line;
			Text(Car->GetHelpLine(bTouch), X, Y, 10.5f, Soft);
		}
		else if (const APlanetRocket* Ride = Cast<APlanetRocket>(C->RocketRide.Get()))
		{
			const APlanetRocketStation* To = Ride->GetDestination();
			const float Km = To ? FVector::Dist(Ride->GetActorLocation(), To->GetPadPoint()) / 100000.f : 0.f;
			Text(FString::Printf(TEXT("乘火箭 · %s · 离着陆点 %.2f km"), *Ride->Describe(), Km), X, Y, 11.5f, Accent, true);
			Y += Line;
			Text(Clock, X, Y, 10.5f, Soft);
		}
		else
		{
			const FString Mode = C->IsSeated() ? (C->GetSeatPose() == uint8(EPlanetSeatPose::Sit) ? TEXT("坐着") : TEXT("躺着"))
				: C->IsSwimming() ? TEXT("游泳") : C->IsFlyingMode() ? TEXT("飞行") : C->bClimbing ? TEXT("攀爬") : C->bJetting ? TEXT("喷气背包")
				: C->GlideBlend > 0.5f ? TEXT("滑翔") : TEXT("步行");
			Text(FString::Printf(TEXT("%s%s%s · 高度 %.1f m · 速度 %.1f m/s"), *Mode, C->IsSprinting() ? TEXT(" +冲刺") : TEXT(""), C->IsFirstPerson() ? TEXT(" · 第一人称") : TEXT(""),
				C->GetAltitudeMeters(), C->GetSpeedMeters()), X, Y, 11.5f, Accent, true);
			Y += Line;
			Text(Clock, X, Y, 10.5f, Soft);
		}
	}
	if (!C) return;

	DrawLive(C);
	if (C->GetBoard()) DrawWriting(C);
	else if (!C->IsClockPanelOpen())
	{
		DrawPrompt(C);
		if (!C->GetDrivenVehicle())
		{
			DrawItemCard(C);
			DrawBookPage(C);
		}
	}
	if (!C->GetBoard() && !C->IsClockPanelOpen())
	{
		DrawCall(C);
		DrawWatch(C, Planet);
		if (!C->GetDrivenVehicle())
		{
			DrawDailyBar(C);
			DrawBackpack(C);
		}
	}
	DrawPhotoThumb(C);
	if (Planet && !C->IsClockPanelOpen() && !C->GetBoard())
	{
		// The minimap shows the ground you are on, whichever planet that is
		const UPlanetMovementComponent* PM = Cast<UPlanetMovementComponent>(C->GetCharacterMovement());
		APlanetWorld* Here = PM && PM->GetPlanet() ? PM->GetPlanet() : Planet;
		DrawMiniMap(Here, C);
	}
	if (C->IsRocketPanel()) DrawRocketPanel(C);
	else if (C->IsClockPanelOpen() && Planet) DrawClockPanel(Planet, C);
	else ClockHits.Reset();

	// ---- Toast ----
	float Alpha = 0.f;
	const FString Msg = C->GetToast(Alpha);
	if (!Msg.IsEmpty())
	{
		const FVector2D Sz = Measure(Msg, 13.f);
		const float BX = Canvas->ClipX * 0.5f - Sz.X * 0.5f - 18.f * S, BY = Canvas->ClipY * 0.2f;
		Rect(BX, BY, Sz.X + 36.f * S, Sz.Y + 16.f * S, FLinearColor(0.02f, 0.04f, 0.08f, 0.7f * Alpha));
		Text(Msg, Canvas->ClipX * 0.5f, BY + 8.f * S, 13.f, FLinearColor(1.f, 0.95f, 0.85f, Alpha), false, true);
	}
	DrawTouch(C);
	DrawFade(C);
}

void APlanetHUD::DrawPrompt(const APlanetCharacter* C)
{
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.5f;
	const APlanetInteractable* F = C->GetFocus();
	const APlanetProp* Held = C->GetHeld();

	// Crosshair (not over a thing held up to the eyes)
	if (!C->GetDrivenVehicle() && !C->IsInspectingInHand())
	{
		const float R = (F ? 5.f : 2.5f) * S;
		const FLinearColor Col = F ? HighlightKey : FLinearColor(1.f, 1.f, 1.f, 0.7f);
		FCanvasNGonItem Dot(FVector2D(CX, CY), FVector2D(R + 1.5f * S, R + 1.5f * S), 16, FLinearColor(0.f, 0.f, 0.f, 0.45f));
		Canvas->DrawItem(Dot);
		FCanvasNGonItem Dot2(FVector2D(CX, CY), FVector2D(R, R), 16, Col);
		Canvas->DrawItem(Dot2);
	}

	// Touch screens get tappable actions in the "nearby" list instead of key hints (PlanetTouch.cpp)
	if (bTouch) return;

	TArray<FString> Lines;
	const APlanetProp* Look = C->GetInspected();
	if (Look)
	{
		// Looking at something up close: what the mouse, the wheel and the keys do now
		Lines.Add(FString::Printf(TEXT("正在观察：%s"), *Look->DisplayName));
		FString L = C->IsInspectingInHand() ? TEXT("移动鼠标 转着看 · 滚轮 拉近 / 推远") : TEXT("鼠标 环顾 · 滚轮 拉近 / 推远 · WASD 换个角度");
		const FString Open = Look->GetOpenPrompt();
		if (!Open.IsEmpty()) L += FString::Printf(TEXT(" · [Z] %s"), *Open);
		const FString Use = Look->GetUsePrompt(C);
		if (!Use.IsEmpty() && (C->IsInspectingInHand() || F == Look)) L += FString::Printf(TEXT(" · [E] %s"), *Use);
		Lines.Add(L);
		Lines.Add(C->IsInspectingInHand() ? TEXT("[X] / Esc 看完了（东西留在手里）· [左键] 放下") : TEXT("[X] / Esc 看完了"));
	}
	else if (Held)
	{
		Lines.Add(FString::Printf(TEXT("手里：%s"), *Held->DisplayName));
		Lines.Add(TEXT("[左键] 放下 · [右键] 扔出 · 按住 R 转动 · 滚轮 远近"));
		FString L = TEXT("[X] 举到眼前观察");
		const FString Open = Held->GetOpenPrompt();
		if (!Open.IsEmpty()) L += FString::Printf(TEXT(" · [Z] %s"), *Open);
		const FString Use = Held->GetUsePrompt(C);
		if (!Use.IsEmpty()) L += FString::Printf(TEXT(" · [E] %s"), *Use);
		Lines.Add(L);
		if (C->IsRotatingHeld()) Lines.Add(TEXT("移动鼠标转动物品"));
	}
	else if (C->IsSeated())
	{
		// Busy on the sofa (laptop, phone...): the hint moves out of the way, down to the activity status
		if (C->Activity == EPlanetActivity::None)
		{
			const FString Use = F ? F->GetUsePrompt(C) : FString();
			Lines.Add(Use.IsEmpty() ? TEXT("[E] / 空格 起身") : FString::Printf(TEXT("[E] %s   [空格] 起身"), *Use));
		}
	}
	else if (F)
	{
		const FString Use = F->GetUsePrompt(C);
		const APlanetProp* P = Cast<APlanetProp>(F);
		FString L;
		if (!Use.IsEmpty()) L = FString::Printf(TEXT("[E] %s"), *Use);
		if (P && P->CanCarry()) L += FString::Printf(TEXT("%s[左键] 拿起"), L.IsEmpty() ? TEXT("") : TEXT("   "));
		if (P)
		{
			L += FString::Printf(TEXT("%s[X] 观察"), L.IsEmpty() ? TEXT("") : TEXT("   "));
			const FString Open = P->GetOpenPrompt();
			if (!Open.IsEmpty()) L += FString::Printf(TEXT("   [Z] %s"), *Open);
		}
		Lines.Add(F->DisplayName);
		Lines.Add(L);
	}
	else if (const APlanetVehicle* V = C->GetEnterableVehicle())
	{
		Lines.Add(FString::Printf(TEXT("%s   [E] %s"), V->GetDisplayName(), V->GetEnterVerb()));
	}
	if (Lines.Num() == 0) return;

	float W = 0.f;
	for (const FString& L : Lines) W = FMath::Max(W, Measure(L, 12.f).X);
	const float LH = 22.f * S;
	// Lower down while something is held up to the eyes, so the hint is not in front of it
	const float BY = Canvas->ClipY * (Look ? 0.7f : 0.64f);
	Rect(CX - W * 0.5f - 16.f * S, BY - 6.f * S, W + 32.f * S, LH * Lines.Num() + 12.f * S, FLinearColor(0.02f, 0.04f, 0.08f, 0.55f));
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		const bool bTitle = i == 0 && Lines.Num() > 1;
		Text(Lines[i], CX, BY + i * LH, bTitle ? 12.5f : 12.f, bTitle ? Accent : HighlightKey, bTitle, true);
	}
}

void APlanetHUD::DrawWriting(const APlanetCharacter* C)
{
	const APlanetBoard* B = C->GetBoard();
	const APlanetBoard::FSpec& Spec = B->GetSpec();
	const float CX = Canvas->ClipX * 0.5f;

	if (B->IsTyped())
	{
		if (bTouch) return;   // on a phone the text box sits up here itself
		// The text box below has the keys; up here just how the text fits
		const FString Info = FString::Printf(TEXT("%s · %d 字 · 字高 %.1f cm · %d 行%s"), *B->DisplayName, B->GetTypedText().Len(), B->GetFittedTextCm(), B->GetDrawnLines(),
			B->IsTextOverflowing() ? TEXT(" · 写不下了，后面的放不上去") : TEXT(""));
		const FVector2D IS = Measure(Info, 12.f);
		const float Top = bTouch ? Canvas->ClipY * 0.1f : 14.f * S;   // under the "返回" button on a phone
		Rect(CX - IS.X * 0.5f - 14.f * S, Top, IS.X + 28.f * S, IS.Y + 10.f * S, FLinearColor(0.02f, 0.04f, 0.08f, 0.6f));
		Text(Info, CX, Top + 5.f * S, 12.f, B->IsTextOverflowing() ? FLinearColor(1.f, 0.6f, 0.4f) : Soft, false, true);
		return;
	}

	// Help bar
	const FString Help = FString::Printf(TEXT("%s · 左键 写 · 右键 擦 · 1-%d 换颜色 · 滚轮 粗细 · C 清空 · E / Esc / 点板外 离开（自动保存）"), *B->DisplayName, FMath::Min(4, Spec.Inks.Num()));
	const FVector2D HS = Measure(Help, 12.f);
	Rect(CX - HS.X * 0.5f - 14.f * S, 14.f * S, HS.X + 28.f * S, HS.Y + 10.f * S, FLinearColor(0.02f, 0.04f, 0.08f, 0.6f));
	Text(Help, CX, 19.f * S, 12.f, Soft, false, true);

	// Ink palette
	const int32 N = FMath::Min(4, Spec.Inks.Num());
	const float Cell = 92.f * S;
	const float PX = CX - Cell * N * 0.5f, PY = Canvas->ClipY - 70.f * S;
	Rect(PX - 10.f * S, PY - 10.f * S, Cell * N + 20.f * S, 58.f * S, FLinearColor(0.02f, 0.04f, 0.08f, 0.6f));
	for (int32 i = 0; i < N; ++i)
	{
		const float X0 = PX + i * Cell;
		const FLinearColor Ink = Spec.Inks[i];
		Rect(X0 + 8.f * S, PY, 24.f * S, 24.f * S, FLinearColor(Spec.Paper.R, Spec.Paper.G, Spec.Paper.B, 1.f));
		FCanvasNGonItem Dot(FVector2D(X0 + 20.f * S, PY + 12.f * S), FVector2D(8.f * S, 8.f * S), 16, FLinearColor(Ink.R, Ink.G, Ink.B, 1.f));
		Canvas->DrawItem(Dot);
		if (i == B->Ink) Frame(X0 + 4.f * S, PY - 4.f * S, Cell - 8.f * S, 32.f * S, HighlightKey, 2.f);
		Text(FString::Printf(TEXT("%d %s"), i + 1, Spec.InkNames.IsValidIndex(i) ? *Spec.InkNames[i] : TEXT("")), X0 + 38.f * S, PY + 3.f * S, 10.5f, Soft);
	}
	Text(FString::Printf(TEXT("笔粗 %.1f mm%s"), Spec.PenWidth * B->WidthScale / Spec.PixelsPerCm * 10.f, C->IsErasing() ? TEXT(" · 橡皮擦") : TEXT("")),
		CX, PY + 30.f * S, 10.f, Soft, false, true);

	// Pen tip outline on the board
	if (C->IsPenOnBoard())
	{
		const FVector2D UV = C->GetPenUV();
		const float Rcm = B->GetPenPixels(C->IsErasing()) * 0.5f / Spec.PixelsPerCm;
		const FVector P0 = Canvas->Project(B->UVToWorld(UV));
		const FVector P1 = Canvas->Project(B->UVToWorld(UV + FVector2D(Rcm / Spec.Size.X, 0.f)));
		const float R = FMath::Max(2.f, FVector2D(P1.X - P0.X, P1.Y - P0.Y).Size());
		const FLinearColor Ink = B->GetInkColor();
		const FLinearColor Col = C->IsErasing() ? FLinearColor(1.f, 0.4f, 0.3f) : FLinearColor(Ink.R, Ink.G, Ink.B, 1.f);
		for (int32 k = 0; k < 24; ++k)
		{
			const float A0 = 2.f * PI * k / 24.f, A1 = 2.f * PI * (k + 1) / 24.f;
			FCanvasLineItem L(FVector2D(P0.X + R * FMath::Cos(A0), P0.Y + R * FMath::Sin(A0)), FVector2D(P0.X + R * FMath::Cos(A1), P0.Y + R * FMath::Sin(A1)));
			L.SetColor(Col);
			L.LineThickness = 1.5f;
			Canvas->DrawItem(L);
		}
	}
}

void APlanetHUD::DrawClockPanel(APlanetWorld* Planet, const APlanetCharacter* C)
{
	ClockHits.Reset();
	const TArray<FPlanetCity>& Cities = PlanetClock::Cities();
	static const TCHAR* Regions[6] = { TEXT("亚洲"), TEXT("欧洲"), TEXT("非洲"), TEXT("美洲"), TEXT("大洋洲"), TEXT("极地") };

	const float PW = FMath::Min(1180.f * S, Canvas->ClipX - 40.f * S);
	const float RowH = 25.f * S;
	int32 MaxRows = 0;
	for (const TCHAR* R : Regions)
	{
		int32 N = 0;
		for (const FPlanetCity& City : Cities) if (FCString::Strcmp(City.Region, R) == 0) ++N;
		MaxRows = FMath::Max(MaxRows, N);
	}
	const float PH = 150.f * S + MaxRows * RowH + 40.f * S;
	const float PX = (Canvas->ClipX - PW) * 0.5f, PY = FMath::Max(10.f * S, (Canvas->ClipY - PH) * 0.5f);
	Rect(PX, PY, PW, PH, FLinearColor(0.015f, 0.025f, 0.05f, 0.88f));
	Frame(PX, PY, PW, PH, FLinearColor(0.3f, 0.6f, 0.9f, 0.6f), 1.5f);

	float MX = -1.f, MY = -1.f;
	APlanetPlayerController::GetPointer(PlayerOwner, MX, MY);
	auto Hover = [&](float X, float Y, float W, float H) { return MX >= X && MX <= X + W && MY >= Y && MY <= Y + H; };

	const FDateTime Utc = FDateTime::UtcNow();
	const FDateTime Here = Planet->GetClockLocalTime();
	Text(TEXT("世界时钟"), PX + 24.f * S, PY + 16.f * S, 17.f, Accent, true);
	Text(FString::Printf(TEXT("天空现在跟随：%s · %s %s · %s"), *Planet->GetClockPlaceName(), WeekdayName(Here), *Here.ToString(TEXT("%H:%M:%S")), *OffsetText(Planet->GetClockUtcOffset())),
		PX + 24.f * S, PY + 48.f * S, 12.f, Soft);
	Text(TEXT("点一个城市，星球上的太阳、昼夜和时间就会和那里此刻一样（含夏令时、极昼和极夜）"), PX + 24.f * S, PY + 72.f * S, 10.5f, FLinearColor(0.7f, 0.75f, 0.8f));

	// "This computer" button
	{
		const FString Label = FString::Printf(TEXT("本机时间（跟随电脑时钟 · %s）"), *OffsetText(PlanetClock::ComputerUtcOffset()));
		const FVector2D Sz = Measure(Label, 11.5f);
		const float BX = PX + PW - Sz.X - 48.f * S, BY = PY + 16.f * S, BW = Sz.X + 24.f * S, BH = 28.f * S;
		const bool bCur = Planet->GetClockCity() == INDEX_NONE;
		Rect(BX, BY, BW, BH, bCur ? FLinearColor(0.1f, 0.35f, 0.6f, 0.9f) : Hover(BX, BY, BW, BH) ? FLinearColor(0.2f, 0.25f, 0.35f, 0.9f) : FLinearColor(0.1f, 0.12f, 0.18f, 0.9f));
		if (C->GetClockPanelSelection() == -1) Frame(BX, BY, BW, BH, HighlightKey, 1.5f);
		Text(Label, BX + 12.f * S, BY + 5.f * S, 11.5f, FLinearColor::White);
		ClockHits.Add({ FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + BH)), -1 });
	}

	const float ColW = (PW - 40.f * S) / 6.f;
	const float Top = PY + 108.f * S;
	for (int32 r = 0; r < 6; ++r)
	{
		const float CX0 = PX + 20.f * S + r * ColW;
		Text(Regions[r], CX0 + 6.f * S, Top, 12.5f, Accent, true);
		int32 Row = 0;
		for (int32 i = 0; i < Cities.Num(); ++i)
		{
			const FPlanetCity& City = Cities[i];
			if (FCString::Strcmp(City.Region, Regions[r]) != 0) continue;
			const float EX = CX0, EY = Top + 30.f * S + Row * RowH, EW = ColW - 8.f * S, EH = RowH - 3.f * S;
			++Row;
			const bool bCur = Planet->GetClockCity() == i;
			const bool bHover = Hover(EX, EY, EW, EH);
			if (bCur || bHover) Rect(EX, EY, EW, EH, bCur ? FLinearColor(0.1f, 0.35f, 0.6f, 0.9f) : FLinearColor(0.2f, 0.25f, 0.35f, 0.8f));
			if (C->GetClockPanelSelection() == i) Frame(EX, EY, EW, EH, HighlightKey, 1.5f);
			float Elev = 0.f, Az = 0.f;
			PlanetClock::SunPosition(Utc, City.Lat, City.Lon, Elev, Az);
			const FLinearColor DotCol = Elev > 0.f ? FLinearColor(1.f, 0.82f, 0.25f) : Elev > -6.f ? FLinearColor(1.f, 0.5f, 0.3f) : FLinearColor(0.35f, 0.42f, 0.8f);
			FCanvasNGonItem Dot(FVector2D(EX + 10.f * S, EY + EH * 0.5f), FVector2D(4.5f * S, 4.5f * S), 12, DotCol);
			Canvas->DrawItem(Dot);
			const FDateTime T = PlanetClock::LocalTime(City, Utc);
			Text(City.Name, EX + 20.f * S, EY + 2.f * S, 10.5f, FLinearColor::White);
			const FString TS = T.ToString(TEXT("%H:%M"));
			const float TW = Measure(TS, 10.5f, true).X;
			Text(TS, EX + EW - TW - 6.f * S, EY + 2.f * S, 10.5f, Elev > -6.f ? FLinearColor(1.f, 0.93f, 0.75f) : FLinearColor(0.7f, 0.76f, 1.f), true);
			ClockHits.Add({ FBox2D(FVector2D(EX, EY), FVector2D(EX + EW, EY + EH)), i });
		}
	}
	// Legend
	const float LY = PY + PH - 30.f * S;
	const FLinearColor Legend[3] = { FLinearColor(1.f, 0.82f, 0.25f), FLinearColor(1.f, 0.5f, 0.3f), FLinearColor(0.35f, 0.42f, 0.8f) };
	static const TCHAR* LegendText[3] = { TEXT("白天"), TEXT("晨昏"), TEXT("夜晚") };
	for (int32 k = 0; k < 3; ++k)
	{
		const float LX = PX + 30.f * S + k * 80.f * S;
		FCanvasNGonItem Dot(FVector2D(LX, LY + 9.f * S), FVector2D(4.5f * S, 4.5f * S), 12, Legend[k]);
		Canvas->DrawItem(Dot);
		Text(LegendText[k], LX + 10.f * S, LY, 10.5f, FLinearColor(0.7f, 0.75f, 0.8f));
	}
	Text(TEXT("点击城市切换 · ↑↓ 选择 Enter 确认 · Tab / Esc 关闭"), PX + PW - 24.f * S - Measure(TEXT("点击城市切换 · ↑↓ 选择 Enter 确认 · Tab / Esc 关闭"), 10.5f).X, LY, 10.5f, FLinearColor(0.7f, 0.75f, 0.8f));
}

void APlanetHUD::DrawRocketPanel(const APlanetCharacter* C)
{
	ClockHits.Reset();
	const APlanetRocketStation* St = C->GetRocketPanelStation();
	if (!St) return;
	const TArray<APlanetRocketStation*> Dest = St->Destinations();
	const int32 N = Dest.Num();

	// More than five places to go: two columns, filled top to bottom (so ↑↓ walks down one and on into the next)
	const int32 Cols = N > 5 ? 2 : 1, Rows = FMath::DivideAndRoundUp(FMath::Max(N, 1), Cols);
	const float PW = FMath::Min((Cols == 2 ? 1180.f : 760.f) * S, Canvas->ClipX - 40.f * S);
	const float Gap = 8.f * S;
	const float RowH = FMath::Clamp((Canvas->ClipY - 20.f * S - 158.f * S) / Rows - Gap, 58.f * S, 74.f * S);
	const float PH = 118.f * S + Rows * (RowH + Gap) + 40.f * S;
	const float PX = (Canvas->ClipX - PW) * 0.5f, PY = FMath::Max(10.f * S, (Canvas->ClipY - PH) * 0.5f);
	Rect(PX, PY, PW, PH, FLinearColor(0.015f, 0.025f, 0.05f, 0.9f));
	Frame(PX, PY, PW, PH, FLinearColor(1.f, 0.55f, 0.25f, 0.6f), 1.5f);

	float MX = -1.f, MY = -1.f;
	APlanetPlayerController::GetPointer(PlayerOwner, MX, MY);
	auto Hover = [&](float X, float Y, float W, float H) { return MX >= X && MX <= X + W && MY >= Y && MY <= Y + H; };

	Text(TEXT("选择目的地"), PX + 24.f * S, PY + 16.f * S, 18.f, FLinearColor(1.f, 0.7f, 0.4f), true);
	Text(FString::Printf(TEXT("从%s出发 · 点一颗星球，火箭就会倒计时起飞"), *St->GetStationName()), PX + 24.f * S, PY + 50.f * S, 11.5f, Soft);
	// Close
	{
		const float BW = 34.f * S, BX = PX + PW - BW - 14.f * S, BY = PY + 14.f * S;
		Rect(BX, BY, BW, BW, Hover(BX, BY, BW, BW) ? FLinearColor(0.35f, 0.2f, 0.18f, 0.95f) : FLinearColor(0.12f, 0.14f, 0.2f, 0.9f));
		Text(TEXT("×"), BX + BW * 0.5f, BY + 3.f * S, 17.f, FLinearColor::White, true, true);
		ClockHits.Add({ FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + BW)), -1 });
	}

	for (int32 i = 0; i < N; ++i)
	{
		const APlanetRocketStation* D = Dest[i];
		const APlanetWorld* P = D ? D->GetPlanet() : nullptr;
		if (!P) continue;
		const int32 Col = i / Rows, Row = i % Rows;
		const float EW = (PW - 40.f * S - (Cols - 1) * 12.f * S) / Cols, EH = RowH;
		const float EX = PX + 20.f * S + Col * (EW + 12.f * S), EY = PY + 90.f * S + Row * (RowH + Gap);
		const bool bSel = C->GetClockPanelSelection() == i, bHover = Hover(EX, EY, EW, EH);
		Rect(EX, EY, EW, EH, bHover ? FLinearColor(0.2f, 0.24f, 0.34f, 0.92f) : FLinearColor(0.08f, 0.1f, 0.16f, 0.9f));
		if (bSel) Frame(EX, EY, EW, EH, HighlightKey, 1.5f);
		// A little globe in the planet's colours
		const FLinearColor Tint = P->IsSatellite() ? P->GetDustColor() : FLinearColor(0.3f, 0.62f, 0.95f);
		const FVector2D G(EX + 38.f * S, EY + EH * 0.5f);
		FCanvasNGonItem Disc(G, FVector2D(23.f * S, 23.f * S), 28, Tint * 0.55f);
		Canvas->DrawItem(Disc);
		FCanvasNGonItem Lit(G - FVector2D(5.f * S, 5.f * S), FVector2D(15.f * S, 15.f * S), 24, FMath::Lerp(Tint, FLinearColor::White, 0.18f));
		Canvas->DrawItem(Lit);
		Text(FString::Printf(TEXT("%d"), i + 1), EX + 8.f * S, EY + 6.f * S, 10.f, FLinearColor(1.f, 1.f, 1.f, 0.7f), true);

		Text(P->GetPlanetName(), EX + 76.f * S, EY + 10.f * S, 16.f, FLinearColor::White, true);
		Text(P->GetPlanetBlurb(), EX + 76.f * S, EY + EH - 34.f * S, 11.f, FLinearColor(0.72f, 0.78f, 0.86f));
		const float Km = FVector::Dist(St->GetActorLocation(), D->GetActorLocation()) / 100000.f;
		const float Night = P->GetNightAt(D->GetActorLocation());
		const FString Info = FString::Printf(TEXT("%.1f 公里 · 约 %.0f 秒 · %s"), Km, St->RideSecondsTo(D), Night > 0.6f ? TEXT("那边是夜里") : Night > 0.25f ? TEXT("那边是黄昏") : TEXT("那边是白天"));
		const float IW = Measure(Info, 11.f, true).X;
		Text(Info, EX + EW - IW - 14.f * S, EY + 12.f * S, 11.f, Night > 0.6f ? FLinearColor(0.7f, 0.76f, 1.f) : FLinearColor(1.f, 0.88f, 0.6f), true);
		if (!P->IsSatellite()) Text(TEXT("回家"), EX + EW - Measure(TEXT("回家"), 11.f, true).X - 14.f * S, EY + EH - 34.f * S, 11.f, Accent, true);
		else
		{
			const TCHAR* Flag = P->bSurveyed ? TEXT("已插探测旗") : TEXT("还没插旗");
			Text(Flag, EX + EW - Measure(Flag, 11.f, true).X - 14.f * S, EY + EH - 34.f * S, 11.f, P->bSurveyed ? FLinearColor(1.f, 0.62f, 0.25f) : FLinearColor(0.55f, 0.6f, 0.66f), true);
		}
		ClockHits.Add({ FBox2D(FVector2D(EX, EY), FVector2D(EX + EW, EY + EH)), i });
	}
	const FString Hint = TEXT("点击星球出发 · ↑↓ 选择 Enter 出发 · 数字键直选 · E / Esc 关闭");
	Text(Hint, PX + PW * 0.5f, PY + PH - 30.f * S, 10.5f, FLinearColor(0.7f, 0.75f, 0.8f), false, true);
}

bool APlanetHUD::ClockPanelHit(const FVector2D& ScreenPos, int32& OutCity) const
{
	for (const FHit& H : ClockHits)
	{
		if (H.Box.IsInside(ScreenPos))
		{
			OutCity = H.City;
			return true;
		}
	}
	return false;
}

// ------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------
// Daily activity bar (bottom centre), call card, camera viewfinder, watch
// ------------------------------------------------------------------------------------------

void APlanetHUD::DrawDailyBar(const APlanetCharacter* C)
{
	const int32 Num = PlanetDaily::Num;
	const float Sz = 50.f * S, Gap = 8.f * S;
	const float W = Num * Sz + (Num - 1) * Gap;
	const float CX = Canvas->ClipX * 0.5f;
	const float X0 = CX - W * 0.5f;
	const float Y0 = Canvas->ClipY - Sz - 32.f * S;
	const float Now = GetWorld()->GetTimeSeconds();

	Rect(X0 - 12.f * S, Y0 - 10.f * S, W + 24.f * S, Sz + 10.f * S + 28.f * S, FLinearColor(0.01f, 0.02f, 0.04f, 0.36f));

	// Page tabs: G switches
	{
		const bool bAct = C->BarPage == 0;
		const float TY = Y0 - 10.f * S - 20.f * S;
		const float TW = 64.f * S, TH = 20.f * S;
		for (int32 t = 0; t < 2; ++t)
		{
			const bool bOn = (t == 0) == bAct;
			BarHits.Add({ FBox2D(FVector2D(X0 - 12.f * S + t * (TW + 2.f * S), TY), FVector2D(X0 - 12.f * S + t * (TW + 2.f * S) + TW, TY + TH)), 8 });
			Rect(X0 - 12.f * S + t * (TW + 2.f * S), TY, TW, TH, bOn ? FLinearColor(0.1f, 0.2f, 0.32f, 0.85f) : FLinearColor(0.01f, 0.02f, 0.04f, 0.45f));
			Text(t == 0 ? TEXT("动作") : TEXT("生活"), X0 - 12.f * S + t * (TW + 2.f * S) + TW * 0.5f, TY + 2.f * S, 10.5f, bOn ? FLinearColor::White : FLinearColor(0.6f, 0.62f, 0.66f), bOn, true);
		}
		if (!bTouch) Text(TEXT("[G] 切换"), X0 - 12.f * S + 2.f * (TW + 2.f * S) + 6.f * S, TY + 3.f * S, 9.5f, HighlightKey);
	}

	for (int32 i = 0; i < Num; ++i)
	{
		const bool bActPage = C->BarPage == 0;
		const PlanetActions::FActionInfo& AF = PlanetActions::Get(i);
		const PlanetDaily::FDailyInfo& DF = PlanetDaily::Get(i);
		const FLinearColor FCol = bActPage ? AF.Color : DF.Color;
		const TCHAR* Short = bActPage ? AF.Short : DF.Short;
		const float Denied = bActPage ? C->ActionDenied[i] : C->DailyDenied[i];
		const float CD = bActPage ? C->ActionCD[i] : 0.f;
		const float X = X0 + i * (Sz + Gap) + (Denied > 0.f ? FMath::Sin(Denied * 70.f) * 3.f * S : 0.f);
		const bool bActive = bActPage ? (i == PlanetActions::Dash && C->DashTime > 0.f)
		                              : (C->Activity == DF.Activity && DF.Activity != EPlanetActivity::None);
		const bool bAvail = bActPage ? (C->CanUseAction(i, nullptr) || CD > 0.f)
		                             : (C->CanStartDaily(i, nullptr) || bActive || C->DailyCD[i] > 0.f);
		const float Flash = (bActPage ? C->ActionFlash[i] : C->DailyFlash[i]) / 0.35f;

		BarHits.Add({ FBox2D(FVector2D(X - Gap * 0.5f, Y0 - 2.f * S), FVector2D(X + Sz + Gap * 0.5f, Y0 + Sz + 20.f * S)), i });
		Rect(X, Y0, Sz, Sz, FLinearColor(0.03f, 0.05f, 0.09f, 0.82f));
		if (bActive) Rect(X, Y0, Sz, Sz, FLinearColor(FCol.R, FCol.G, FCol.B, 0.2f + 0.07f * FMath::Sin(Now * 4.f)));
		if (Flash > 0.f) Rect(X, Y0, Sz, Sz, FLinearColor(FCol.R, FCol.G, FCol.B, 0.45f * Flash));
		const FLinearColor IconCol = bAvail && CD <= 0.f ? FCol : FLinearColor(0.42f, 0.45f, 0.5f);
		if (bActPage) DrawActionIcon(i, FVector2D(X + Sz * 0.5f, Y0 + Sz * 0.5f), Sz * 0.3f, IconCol);
		else DrawDailyIcon(i, FVector2D(X + Sz * 0.5f, Y0 + Sz * 0.5f), Sz * 0.3f, IconCol);
		if (CD > 0.f) Rect(X, Y0, Sz, Sz * FMath::Clamp(CD, 0.f, 1.f), FLinearColor(0.f, 0.f, 0.f, 0.55f));

		FLinearColor Border = bAvail ? FCol * 0.85f : FLinearColor(0.3f, 0.33f, 0.38f);
		if (Denied > 0.f) Border = FLinearColor(1.f, 0.3f, 0.25f);
		Border = FMath::Lerp(Border, FLinearColor::White, FMath::Clamp(Flash, 0.f, 1.f));
		Border.A = 0.95f;
		Frame(X, Y0, Sz, Sz, Border, (bActive ? 2.6f : 1.3f) * S);
		if (bActive) Frame(X - 3.f * S, Y0 - 3.f * S, Sz + 6.f * S, Sz + 6.f * S, FLinearColor(FCol.R, FCol.G, FCol.B, 0.5f), 1.f * S);

		Rect(X + 2.f * S, Y0 + 2.f * S, 13.f * S, 14.f * S, FLinearColor(0.f, 0.f, 0.f, 0.6f));
		Text(FString::FromInt(i + 1), X + 8.5f * S, Y0 + 1.5f * S, 9.f, HighlightKey, true, true);
		Text(Short, X + Sz * 0.5f, Y0 + Sz + 4.f * S, 10.f, bAvail ? Soft : FLinearColor(0.6f, 0.62f, 0.66f), bActive, true);
	}

	// What is going on right now (above the bar)
	FString State;
	const float Sec = C->ActivityTime;
	switch (C->Activity)
	{
	case EPlanetActivity::Phone:
		State = !C->bCallConnected ? FString::Printf(TEXT("正在呼叫 %s%s"), PlanetDaily::ContactName(C->CallContact), *FString::ChrN(1 + int32(Sec * 2.f) % 3, TEXT('.')))
			: FString::Printf(TEXT("通话中 · %s · %02d:%02d · Esc 挂断"), PlanetDaily::ContactName(C->CallContact), int32(C->CallSeconds) / 60, int32(C->CallSeconds) % 60);
		break;
	case EPlanetActivity::Coffee: State = FString::Printf(TEXT("喝咖啡 · 还剩 %d 口"), FMath::Clamp(3 - (Sec > 2.6f) - (Sec > 5.4f) - (Sec > 8.2f), 0, 3)); break;
	case EPlanetActivity::Laptop:
		State = FString::Printf(TEXT("《%s》 · 已写 %d 字%s · Esc 合上"), PlanetDaily::DocTitle(C->LaptopDoc), C->TypedToday,
			C->GetVelocity().Size() > 40.f ? TEXT(" · 走路时没法打字") : TEXT(""));
		break;
	case EPlanetActivity::Sweep: State = FString::Printf(TEXT("扫地中 · 已扫 %.1f m² · 边走边扫，Esc 放下"), C->SweptM2); break;
	case EPlanetActivity::Stretch: State = TEXT("伸懒腰……"); break;
	case EPlanetActivity::Watch: State = TEXT("看手表 · Esc 放下"); break;
	default: break;
	}
	float MY = Y0 - 36.f * S;
	if (!State.IsEmpty())
	{
		const int32 Idx = PlanetDaily::IndexOf(C->Activity);
		const FVector2D SS = Measure(State, 11.f);
		MY -= SS.Y + 6.f * S;
		Rect(CX - SS.X * 0.5f - 10.f * S, MY - 3.f * S, SS.X + 20.f * S, SS.Y + 6.f * S, FLinearColor(0.01f, 0.02f, 0.05f, 0.55f));
		Text(State, CX, MY, 11.f, Idx != INDEX_NONE ? PlanetDaily::Get(Idx).Color : Soft, false, true);
	}
	if (C->DailyMsgTime > 0.f && !C->DailyMsg.IsEmpty())
	{
		const float A = FMath::Min(1.f, C->DailyMsgTime / 0.5f);
		const FVector2D MS = Measure(C->DailyMsg, 12.f);
		MY -= MS.Y + 14.f * S;
		Rect(CX - MS.X * 0.5f - 12.f * S, MY - 4.f * S, MS.X + 24.f * S, MS.Y + 8.f * S, FLinearColor(0.01f, 0.02f, 0.05f, 0.6f * A));
		FLinearColor MC = C->DailyMsgColor;
		MC.A = A;
		Text(C->DailyMsg, CX, MY, 12.f, MC, false, true);
	}
}

void APlanetHUD::DrawDailyIcon(int32 Index, const FVector2D& Ctr, float R, const FLinearColor& Col)
{
	auto L = [&](const FVector2D& A, const FVector2D& B, float T = 2.f)
	{
		Canvas->K2_DrawLine(Ctr + A * R, Ctr + B * R, T * S, Col);
	};
	auto Arc = [&](const FVector2D& C0, float Rad, float A0, float A1, int32 N, float T = 2.f)
	{
		for (int32 k = 0; k < N; ++k)
		{
			const float a = FMath::DegreesToRadians(FMath::Lerp(A0, A1, float(k) / N)), b = FMath::DegreesToRadians(FMath::Lerp(A0, A1, float(k + 1) / N));
			L(C0 + FVector2D(FMath::Cos(a), FMath::Sin(a)) * Rad, C0 + FVector2D(FMath::Cos(b), FMath::Sin(b)) * Rad, T);
		}
	};
	auto Box = [&](float X0, float Y0, float X1, float Y1, float T = 2.f)
	{
		L(FVector2D(X0, Y0), FVector2D(X1, Y0), T); L(FVector2D(X1, Y0), FVector2D(X1, Y1), T);
		L(FVector2D(X1, Y1), FVector2D(X0, Y1), T); L(FVector2D(X0, Y1), FVector2D(X0, Y0), T);
	};
	auto Dot = [&](const FVector2D& P, float Rad)
	{
		Canvas->K2_DrawPolygon(nullptr, Ctr + P * R, FVector2D(Rad * R, Rad * R), 12, Col);
	};

	switch (PlanetDaily::Get(Index).Activity)
	{
	case EPlanetActivity::Phone:      // handset
		Box(-0.5f, -0.95f, 0.5f, 0.95f);
		L(FVector2D(-0.5f, -0.7f), FVector2D(0.5f, -0.7f), 1.2f);
		L(FVector2D(-0.5f, 0.68f), FVector2D(0.5f, 0.68f), 1.2f);
		Dot(FVector2D(0.f, 0.82f), 0.08f);
		Arc(FVector2D(0.55f, -0.55f), 0.35f, -80.f, 0.f, 4, 1.5f);
		Arc(FVector2D(0.55f, -0.55f), 0.6f, -80.f, 0.f, 5, 1.5f);
		break;
	case EPlanetActivity::Photo:      // camera
		Box(-1.f, -0.5f, 1.f, 0.8f);
		L(FVector2D(-0.4f, -0.5f), FVector2D(-0.25f, -0.78f)); L(FVector2D(-0.25f, -0.78f), FVector2D(0.25f, -0.78f)); L(FVector2D(0.25f, -0.78f), FVector2D(0.4f, -0.5f));
		Arc(FVector2D(0.f, 0.15f), 0.42f, 0.f, 360.f, 14);
		Dot(FVector2D(0.f, 0.15f), 0.14f);
		Dot(FVector2D(0.72f, -0.28f), 0.07f);
		break;
	case EPlanetActivity::Coffee:     // takeaway cup with steam
		L(FVector2D(-0.55f, -0.35f), FVector2D(-0.42f, 0.95f)); L(FVector2D(0.55f, -0.35f), FVector2D(0.42f, 0.95f)); L(FVector2D(-0.42f, 0.95f), FVector2D(0.42f, 0.95f));
		Box(-0.62f, -0.52f, 0.62f, -0.35f);
		L(FVector2D(-0.5f, 0.15f), FVector2D(0.5f, 0.15f), 1.3f); L(FVector2D(-0.47f, 0.5f), FVector2D(0.47f, 0.5f), 1.3f);
		for (int32 k = -1; k <= 1; k += 2)
		{
			L(FVector2D(k * 0.2f, -0.65f), FVector2D(k * 0.2f + 0.12f, -0.8f), 1.4f);
			L(FVector2D(k * 0.2f + 0.12f, -0.8f), FVector2D(k * 0.2f, -0.98f), 1.4f);
		}
		break;
	case EPlanetActivity::Laptop:     // open laptop
		Box(-0.78f, -0.8f, 0.78f, 0.35f);
		L(FVector2D(-1.f, 0.55f), FVector2D(1.f, 0.55f), 2.2f);
		L(FVector2D(-0.78f, 0.35f), FVector2D(-1.f, 0.55f)); L(FVector2D(0.78f, 0.35f), FVector2D(1.f, 0.55f));
		for (int32 k = 0; k < 3; ++k) L(FVector2D(-0.55f, -0.55f + k * 0.25f), FVector2D(k == 2 ? 0.05f : 0.55f, -0.55f + k * 0.25f), 1.2f);
		break;
	case EPlanetActivity::Sweep:      // broom
		L(FVector2D(0.75f, -1.f), FVector2D(-0.15f, 0.35f), 2.2f);
		L(FVector2D(-0.45f, 0.15f), FVector2D(0.15f, 0.55f), 2.2f);
		for (int32 k = 0; k < 5; ++k) L(FVector2D(-0.45f + k * 0.15f, 0.15f + k * 0.1f), FVector2D(-0.85f + k * 0.15f, 0.8f + k * 0.08f), 1.3f);
		Dot(FVector2D(0.6f, 0.85f), 0.06f); Dot(FVector2D(0.85f, 0.7f), 0.05f);
		break;
	case EPlanetActivity::Note:       // sticky note with folded corner
		L(FVector2D(-0.8f, -0.8f), FVector2D(0.8f, -0.8f)); L(FVector2D(0.8f, -0.8f), FVector2D(0.8f, 0.35f));
		L(FVector2D(0.8f, 0.35f), FVector2D(0.35f, 0.8f)); L(FVector2D(0.35f, 0.8f), FVector2D(-0.8f, 0.8f)); L(FVector2D(-0.8f, 0.8f), FVector2D(-0.8f, -0.8f));
		L(FVector2D(0.35f, 0.8f), FVector2D(0.35f, 0.35f), 1.3f); L(FVector2D(0.35f, 0.35f), FVector2D(0.8f, 0.35f), 1.3f);
		for (int32 k = 0; k < 3; ++k) L(FVector2D(-0.55f, -0.45f + k * 0.3f), FVector2D(k == 2 ? 0.05f : 0.5f, -0.45f + k * 0.3f), 1.2f);
		break;
	case EPlanetActivity::Watch:      // watch face with strap
	{
		Arc(FVector2D::ZeroVector, 0.62f, 0.f, 360.f, 16);
		Box(-0.32f, -1.f, 0.32f, -0.62f, 1.5f); Box(-0.32f, 0.62f, 0.32f, 1.f, 1.5f);
		const float Mins = GetWorld()->GetTimeSeconds() * 6.f;
		L(FVector2D::ZeroVector, FVector2D(0.f, -0.42f), 1.6f);
		L(FVector2D::ZeroVector, FVector2D(FMath::Sin(FMath::DegreesToRadians(Mins)), -FMath::Cos(FMath::DegreesToRadians(Mins))) * 0.5f, 1.2f);
		break;
	}
	case EPlanetActivity::Stretch:    // figure with arms up
		Dot(FVector2D(0.f, -0.55f), 0.18f);
		L(FVector2D(0.f, -0.35f), FVector2D(0.f, 0.35f));
		L(FVector2D(0.f, -0.25f), FVector2D(-0.45f, -0.95f)); L(FVector2D(0.f, -0.25f), FVector2D(0.45f, -0.95f));
		L(FVector2D(0.f, 0.35f), FVector2D(-0.35f, 1.f)); L(FVector2D(0.f, 0.35f), FVector2D(0.35f, 1.f));
		Arc(FVector2D(0.f, -0.4f), 0.85f, 200.f, 240.f, 3, 1.2f); Arc(FVector2D(0.f, -0.4f), 0.85f, 300.f, 340.f, 3, 1.2f);
		break;
	default: break;
	}
}

void APlanetHUD::DrawCall(const APlanetCharacter* C)
{
	if (C->Activity != EPlanetActivity::Phone || C->CallContact < 0) return;
	const float A = FMath::Clamp(C->ActivityBlend * 2.f, 0.f, 1.f);
	const float W = 250.f * S, H = 92.f * S;
	const float X = Canvas->ClipX - W - 24.f * S, Y = Canvas->ClipY * 0.26f;
	const FLinearColor CC = PlanetDaily::ContactColor(C->CallContact);
	Rect(X, Y, W, H, FLinearColor(0.02f, 0.04f, 0.07f, 0.78f * A));
	Rect(X, Y, 4.f * S, H, FLinearColor(CC.R, CC.G, CC.B, A));
	// Avatar: initial in a circle (pulses while ringing)
	const FVector2D AC(X + 46.f * S, Y + H * 0.5f);
	const float Ring = C->bCallConnected ? 0.f : FMath::Frac(C->ActivityTime * 1.2f);
	if (Ring > 0.f) Canvas->K2_DrawPolygon(nullptr, AC, FVector2D((28.f + 16.f * Ring) * S), 28, FLinearColor(CC.R, CC.G, CC.B, 0.35f * (1.f - Ring) * A));
	Canvas->K2_DrawPolygon(nullptr, AC, FVector2D(26.f * S), 28, FLinearColor(CC.R * 0.75f, CC.G * 0.75f, CC.B * 0.75f, A));
	Text(PlanetDaily::ContactShort(C->CallContact), AC.X, AC.Y - 13.f * S, 17.f, FLinearColor(1.f, 1.f, 1.f, A), true, true);
	const float TX = X + 84.f * S;
	Text(PlanetDaily::ContactName(C->CallContact), TX, Y + 12.f * S, 14.f, FLinearColor(1.f, 1.f, 1.f, A), true);
	const FString Status = C->bCallEnded ? FString(TEXT("通话结束"))
		: C->bCallConnected ? FString::Printf(TEXT("通话中  %02d:%02d"), int32(C->CallSeconds) / 60, int32(C->CallSeconds) % 60)
		: FString(TEXT("正在呼叫……"));
	Text(Status, TX, Y + 38.f * S, 11.f, FLinearColor(0.6f, 0.95f, 0.7f, A));
	Text(TEXT("Esc 挂断"), TX, Y + 60.f * S, 10.f, FLinearColor(1.f, 0.55f, 0.5f, 0.9f * A));

	// Subtitles (bottom, above the bar)
	if (C->bCallConnected && !C->bCallEnded && C->CallLine >= 0)
	{
		const FString Raw = PlanetDaily::Line(C->CallContact, C->CallLine);
		const bool bMe = Raw.StartsWith(TEXT(">"));
		const FString Sub = FString::Printf(TEXT("%s：%s"), bMe ? TEXT("我") : PlanetDaily::ContactName(C->CallContact), bMe ? *Raw.Mid(1) : *Raw);
		const float SA = FMath::Min(1.f, C->CallLineTime * 4.f);
		const FVector2D SS = Measure(Sub, 14.f);
		const float SY = Canvas->ClipY * 0.68f;
		Rect(Canvas->ClipX * 0.5f - SS.X * 0.5f - 14.f * S, SY - 5.f * S, SS.X + 28.f * S, SS.Y + 10.f * S, FLinearColor(0.f, 0.f, 0.f, 0.5f * SA));
		Text(Sub, Canvas->ClipX * 0.5f, SY, 14.f, bMe ? FLinearColor(0.65f, 0.85f, 1.f, SA) : FLinearColor(1.f, 0.96f, 0.85f, SA), false, true);
	}
}

void APlanetHUD::DrawViewfinder(const APlanetCharacter* C)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float M = 36.f * S, Len = 44.f * S;
	const FLinearColor Wt(1.f, 1.f, 1.f, 0.9f), Faint(1.f, 1.f, 1.f, 0.22f);
	auto Ln = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Col, float T) { Canvas->K2_DrawLine(FVector2D(X0, Y0), FVector2D(X1, Y1), T * S, Col); };
	// Corner brackets
	for (int32 sx = 0; sx < 2; ++sx)
	{
		for (int32 sy = 0; sy < 2; ++sy)
		{
			const float X = sx ? W - M : M, Y = sy ? H - M : M;
			const float DX = sx ? -Len : Len, DY = sy ? -Len : Len;
			Ln(X, Y, X + DX, Y, Wt, 2.5f);
			Ln(X, Y, X, Y + DY, Wt, 2.5f);
		}
	}
	// Rule of thirds
	for (int32 k = 1; k < 3; ++k)
	{
		Ln(W * k / 3.f, M, W * k / 3.f, H - M, Faint, 1.f);
		Ln(M, H * k / 3.f, W - M, H * k / 3.f, Faint, 1.f);
	}
	// Focus square
	const float F = 30.f * S, CX = W * 0.5f, CY = H * 0.5f;
	const FLinearColor Focus(0.55f, 1.f, 0.6f, 0.9f);
	for (int32 sx = -1; sx <= 1; sx += 2)
	{
		for (int32 sy = -1; sy <= 1; sy += 2)
		{
			Ln(CX + sx * F, CY + sy * F, CX + sx * F * 0.55f, CY + sy * F, Focus, 1.6f);
			Ln(CX + sx * F, CY + sy * F, CX + sx * F, CY + sy * F * 0.55f, Focus, 1.6f);
		}
	}
	// Info strip: recording dot, focal length, album count, hints
	const float Blink = FMath::Frac(GetWorld()->GetTimeSeconds()) < 0.6f ? 1.f : 0.3f;
	Canvas->K2_DrawPolygon(nullptr, FVector2D(M + 14.f * S, M + 22.f * S), FVector2D(5.f * S), 12, FLinearColor(1.f, 0.3f, 0.25f, Blink));
	Text(TEXT("相机"), M + 26.f * S, M + 13.f * S, 12.f, Wt, true);
	const float MM = 18.f / FMath::Tan(FMath::DegreesToRadians(C->PhotoFOV * 0.5f));   // 35 mm equivalent (36 mm wide frame)
	const FString Focal = FString::Printf(TEXT("%.0f mm  ·  %.1fx"), MM, MM / 26.f);
	const FString Count = FString::Printf(TEXT("今天已拍 %d 张"), C->PhotosToday);
	Text(Focal, W - M - 12.f * S - Measure(Focal, 12.f, true).X, M + 13.f * S, 12.f, Wt, true);
	Text(Count, W - M - 12.f * S - Measure(Count, 10.f).X, M + 33.f * S, 10.f, Soft);
	const FString Hint = TEXT("左键 / 回车 拍照 · 滚轮 变焦 · 右键 / 2 / Esc 收起相机");
	Text(Hint, CX, H - M - 26.f * S, 11.f, Wt, false, true);
}

void APlanetHUD::DrawPhotoThumb(const APlanetCharacter* C)
{
	if (C->ShutterFlash > 0.f) Rect(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(1.f, 1.f, 1.f, 0.85f * C->ShutterFlash * C->ShutterFlash));
	if (C->PhotoThumbTime <= 0.f || !C->PhotoThumb) return;
	const float A = FMath::Min(1.f, C->PhotoThumbTime / 0.4f) * FMath::Min(1.f, (4.f - C->PhotoThumbTime) * 5.f);
	const float TW = 220.f * S;
	const float TH = TW * C->PhotoThumb->GetSizeY() / FMath::Max(1, C->PhotoThumb->GetSizeX());
	const float X = Canvas->ClipX - TW - 30.f * S, Y = Canvas->ClipY - TH - 150.f * S;
	Rect(X - 6.f * S, Y - 6.f * S, TW + 12.f * S, TH + 30.f * S, FLinearColor(0.96f, 0.96f, 0.94f, A));
	FCanvasTileItem Tile(FVector2D(X, Y), C->PhotoThumb->GetResource(), FVector2D(TW, TH), FLinearColor(1.f, 1.f, 1.f, A));
	Tile.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Tile);
	FCanvasTextItem Cap(FVector2D(X + TW * 0.5f, Y + TH + 4.f * S), FText::FromString(FString::Printf(TEXT("已保存 %s"), *C->LastPhotoName)), HudFont(9.5f * S, false), FLinearColor(0.15f, 0.15f, 0.18f, A));
	Cap.bCentreX = true;
	Canvas->DrawItem(Cap);
}

void APlanetHUD::DrawWatch(const APlanetCharacter* C, APlanetWorld* Planet)
{
	if (C->Activity != EPlanetActivity::Watch || !Planet) return;
	const float A = FMath::Clamp(C->ActivityBlend * 1.5f - 0.3f, 0.f, 1.f);
	if (A <= 0.f) return;
	const float W = 300.f * S, H = 420.f * S;
	const float X = Canvas->ClipX - W - 28.f * S, Y = Canvas->ClipY * 0.5f - H * 0.5f - 30.f * S;
	const FLinearColor Face(0.6f, 0.9f, 1.f, A), Dim(0.75f, 0.8f, 0.86f, 0.85f * A), Wt(1.f, 1.f, 1.f, A);
	Rect(X, Y, W, H, FLinearColor(0.02f, 0.03f, 0.05f, 0.85f * A));
	Frame(X, Y, W, H, FLinearColor(0.6f, 0.9f, 1.f, 0.5f * A), 1.5f * S);

	const FDateTime T = Planet->GetClockLocalTime();
	float TY = Y + 14.f * S;
	Text(T.ToString(TEXT("%H:%M")), X + W * 0.5f - 22.f * S, TY, 40.f, Wt, true, true);
	Text(T.ToString(TEXT(":%S")), X + W * 0.5f + 66.f * S, TY + 20.f * S, 18.f, Face, true, true);
	TY += 64.f * S;
	Text(FString::Printf(TEXT("%d月%d日 %s · %s"), T.GetMonth(), T.GetDay(), WeekdayName(T), *Planet->GetClockPlaceName()), X + W * 0.5f, TY, 11.f, Dim, false, true);
	TY += 30.f * S;

	// Schedule: done items dim, the current one highlighted, the next one marked
	Text(TEXT("今日日程"), X + 18.f * S, TY, 11.5f, Face, true);
	TY += 22.f * S;
	const TArray<PlanetDaily::FScheduleItem>& Sch = PlanetDaily::Schedule();
	const int32 NowMin = T.GetHour() * 60 + T.GetMinute();
	int32 Cur = INDEX_NONE;
	for (int32 i = 0; i < Sch.Num(); ++i) if (Sch[i].Minute <= NowMin) Cur = i;
	for (int32 i = 0; i < Sch.Num(); ++i)
	{
		const bool bCur = i == Cur, bNext = i == Cur + 1, bDone = i < Cur;
		if (bCur) Rect(X + 10.f * S, TY - 2.f * S, W - 20.f * S, 19.f * S, FLinearColor(0.6f, 0.9f, 1.f, 0.18f * A));
		const FLinearColor Col = bCur ? Wt : bDone ? FLinearColor(0.5f, 0.53f, 0.58f, A) : Dim;
		Text(FString::Printf(TEXT("%02d:%02d"), Sch[i].Minute / 60, Sch[i].Minute % 60), X + 20.f * S, TY, 10.5f, Col, bCur);
		Text(Sch[i].Text, X + 70.f * S, TY, 10.5f, Col, bCur);
		if (bCur) Text(TEXT("进行中"), X + W - 22.f * S - Measure(TEXT("进行中"), 9.5f).X, TY + 1.f * S, 9.5f, Face);
		if (bNext)
		{
			const int32 In = Sch[i].Minute - NowMin;
			const FString Tag = In >= 60 ? FString::Printf(TEXT("%d 小时 %d 分后"), In / 60, In % 60) : FString::Printf(TEXT("%d 分钟后"), In);
			Text(Tag, X + W - 22.f * S - Measure(Tag, 9.5f).X, TY + 1.f * S, 9.5f, FLinearColor(1.f, 0.85f, 0.4f, A));
		}
		TY += 19.f * S;
	}

	// Today's numbers
	TY += 8.f * S;
	Rect(X + 14.f * S, TY, W - 28.f * S, 1.f * S, FLinearColor(1.f, 1.f, 1.f, 0.2f * A));
	TY += 8.f * S;
	const FString Stats[6] = {
		FString::Printf(TEXT("步数 %d"), FMath::RoundToInt(C->WalkedCm / 70.f)), FString::Printf(TEXT("咖啡 %d 杯"), C->CoffeesToday),
		FString::Printf(TEXT("通话 %d 次"), C->CallsToday), FString::Printf(TEXT("拍照 %d 张"), C->PhotosToday),
		FString::Printf(TEXT("打字 %d 字"), C->TypedToday), FString::Printf(TEXT("打扫 %.1f m²"), C->SweptM2) };
	for (int32 i = 0; i < 6; ++i) Text(Stats[i], X + (i % 2 ? W * 0.5f + 6.f * S : 20.f * S), TY + (i / 2) * 19.f * S, 10.5f, Dim);
}

void APlanetHUD::DrawBackpack(const APlanetCharacter* C)
{
	const int32 N = PlanetActions::BackpackSize;
	const float Cell = 38.f * S, Gap = 4.f * S;
	const float W = 4 * Cell + 3 * Gap;
	// (touch screens: under the minimap, the bottom right is the buttons)
	const float X = Canvas->ClipX - SafeR - W - 24.f * S;
	const float Y = bTouch ? 314.f * S : Canvas->ClipY - 2 * Cell - Gap - 30.f * S;
	const float Fl = C->BackpackFlash / 0.6f;
	const float Mass = C->GetBackpackMass(), Vol = C->GetBackpackVolume();
	const float MF = Mass / PlanetActions::BackpackMaxMass, VF = Vol / PlanetActions::BackpackMaxVolume;
	auto BarCol = [](float F) { return F < 0.6f ? FLinearColor(0.45f, 0.85f, 0.5f) : F < 0.85f ? FLinearColor(1.f, 0.78f, 0.35f) : FLinearColor(1.f, 0.42f, 0.36f); };

	Rect(X - 8.f * S, Y - 84.f * S, W + 16.f * S, 2 * Cell + Gap + 92.f * S, FLinearColor(0.01f, 0.02f, 0.04f, 0.42f + 0.3f * Fl));
	// Load on the explorer and what it does to the pace
	const float K = C->GetLoadSpeedFactor();
	const FString LoadText = FString::Printf(TEXT("负重 %.1f kg · 速度 %.0f%%"), C->GetHeldMass() + Mass, K * 100.f);
	Text(LoadText, X, Y - 80.f * S, 10.5f, K > 0.85f ? Soft : K > 0.65f ? FLinearColor(1.f, 0.8f, 0.45f) : FLinearColor(1.f, 0.5f, 0.42f), true);
	if (C->GetHeldMass() > PlanetActions::NoSprintMass) Text(TEXT("太重了：不能奔跑和冲刺"), X, Y - 64.f * S, 9.5f, FLinearColor(1.f, 0.55f, 0.45f));
	// Backpack: weight and volume bars
	Text(TEXT("背包"), X, Y - 47.f * S, 10.5f, FMath::Lerp(Soft, FLinearColor(1.f, 0.8f, 0.4f), Fl), true);
	const float BX = X + 36.f * S, BW = W - 36.f * S - 70.f * S;
	for (int32 k = 0; k < 2; ++k)
	{
		const float F = k == 0 ? MF : VF;
		const float BY = Y - (k == 0 ? 44.f : 30.f) * S;
		Rect(BX, BY, BW, 7.f * S, FLinearColor(0.05f, 0.07f, 0.1f, 0.9f));
		Rect(BX, BY, BW * FMath::Clamp(F, 0.f, 1.f), 7.f * S, BarCol(F));
		Text(k == 0 ? FString::Printf(TEXT("%.1f/%.0f kg"), Mass, PlanetActions::BackpackMaxMass) : FString::Printf(TEXT("%.0f/%.0f L"), Vol, PlanetActions::BackpackMaxVolume),
			BX + BW + 5.f * S, BY - 4.f * S, 9.f, Soft);
	}
	int32 Count = 0;
	for (const TWeakObjectPtr<APlanetProp>& P : C->Backpack) if (P.IsValid()) ++Count;
	int32 k = 0;
	for (int32 i = 0; i < N; ++i)
	{
		const float CX = X + (i % 4) * (Cell + Gap), CY = Y + (i / 4) * (Cell + Gap);
		const APlanetProp* P = nullptr;
		while (k < C->Backpack.Num() && !C->Backpack[k].IsValid()) ++k;
		if (i < Count && k < C->Backpack.Num()) P = C->Backpack[k++].Get();
		const bool bLast = P && i == Count - 1;
		Rect(CX, CY, Cell, Cell, P ? FLinearColor(0.12f, 0.1f, 0.06f, 0.85f) : FLinearColor(0.03f, 0.05f, 0.09f, 0.6f));
		Frame(CX, CY, Cell, Cell, bLast ? FLinearColor(1.f, 0.78f, 0.38f, 0.95f) : FLinearColor(0.4f, 0.42f, 0.48f, 0.7f), (bLast ? 1.8f : 1.f) * S);
		if (P)
		{
			Text(P->DisplayName.Left(3), CX + Cell * 0.5f, CY + 5.f * S, 9.5f, FLinearColor(1.f, 0.92f, 0.8f), false, true);
			Text(P->GetMass() < 1.f ? FString::Printf(TEXT("%.0fg"), P->GetMass() * 1000.f) : FString::Printf(TEXT("%.1fkg"), P->GetMass()), CX + Cell * 0.5f, CY + 21.f * S, 8.5f, FLinearColor(0.75f, 0.8f, 0.88f), false, true);
		}
	}
}

void APlanetHUD::DrawItemCard(const APlanetCharacter* C)
{
	const APlanetProp* Look = C->GetInspected();
	const APlanetProp* P = Look ? Look : C->GetHeld();
	const bool bHeld = P != nullptr && P == C->GetHeld();
	if (!P) P = Cast<APlanetProp>(C->GetFocus());
	if (!P || P->IsBroken()) return;
	const APlanetProp::FSpec& Sp = P->GetSpec();
	const float M = P->GetMass();
	const FVector D = P->GetSizeCm();
	const float W = 250.f * S;
	// Off to the right while the thing itself fills the middle of the view
	const bool bAside = Look != nullptr;
	const float X = bAside ? Canvas->ClipX - W - 28.f * S : Canvas->ClipX * 0.5f + 46.f * S;
	const float Y0 = bAside ? Canvas->ClipY * 0.3f : Canvas->ClipY * 0.5f - 64.f * S;
	float Y = Y0 + 8.f * S;
	const FLinearColor Dim(0.72f, 0.76f, 0.82f);

	TArray<TPair<FString, FLinearColor>> InfoTags;
	if (M > PlanetActions::MaxLiftMass) InfoTags.Add({ TEXT("太重 · 搬不动，只能推"), FLinearColor(1.f, 0.42f, 0.36f) });
	else if (M >= 6.f) InfoTags.Add({ TEXT("很沉 · 双手抱，走得慢"), FLinearColor(1.f, 0.68f, 0.35f) });
	else if (P->GetHoldRadius() < 9.f && M < 1.5f) InfoTags.Add({ TEXT("单手拿"), FLinearColor(0.5f, 0.9f, 0.55f) });
	else InfoTags.Add({ TEXT("双手拿"), FLinearColor(0.75f, 0.85f, 1.f) });
	InfoTags.Add(P->GetVolumeLiters() > PlanetActions::BackpackMaxVolume ? TPair<FString, FLinearColor>(TEXT("太大，进不了背包"), FLinearColor(1.f, 0.55f, 0.45f))
		: M > PlanetActions::BackpackMaxMass ? TPair<FString, FLinearColor>(TEXT("太重，进不了背包"), FLinearColor(1.f, 0.55f, 0.45f))
		: TPair<FString, FLinearColor>(TEXT("可放进背包"), FLinearColor(1.f, 0.8f, 0.4f)));
	if (P->IsFragile()) InfoTags.Add({ TEXT("易碎"), FLinearColor(1.f, 0.45f, 0.6f) });
	if (Sp.Buoyancy > 1.f) InfoTags.Add({ TEXT("能浮在水上"), FLinearColor(0.5f, 0.8f, 1.f) });
	if (P->HasOpenParts()) InfoTags.Add({ P->IsOpen() ? FString(TEXT("已打开")) : FString::Printf(TEXT("能打开 · Z %s"), *Sp.OpenVerb), FLinearColor(0.55f, 0.95f, 0.8f) });

	// Rows the tags will take, and what is inside once it is open
	int32 TagRows = 1;
	{
		float TX = 12.f * S;
		for (const TPair<FString, FLinearColor>& T : InfoTags)
		{
			const float TW = Measure(T.Key, 9.f).X;
			if (TX + TW + 12.f * S > W - 6.f * S) { TX = 12.f * S; ++TagRows; }
			TX += TW + 16.f * S;
		}
	}
	const TArray<FString> DescLines = Wrap(Sp.Desc, 9.5f, W - 24.f * S);
	const TArray<FString> InsideLines = P->IsOpen() ? Wrap(Sp.Inside, 9.5f, W - 24.f * S) : TArray<FString>();
	const float H = 94.f * S + TagRows * 19.f * S + 6.f * S + DescLines.Num() * 15.f * S + (InsideLines.Num() > 0 ? InsideLines.Num() * 15.f * S + 8.f * S : 0.f) + 8.f * S;
	Rect(X, Y0, W, H, FLinearColor(0.02f, 0.03f, 0.05f, 0.78f));
	Rect(X, Y0, 3.f * S, H, bHeld ? FLinearColor(1.f, 0.8f, 0.4f) : FLinearColor(0.45f, 0.85f, 1.f));
	Text(P->DisplayName, X + 12.f * S, Y, 13.f, FLinearColor::White, true);
	if (bHeld) Text(TEXT("手里"), X + W - 12.f * S - Measure(TEXT("手里"), 9.5f).X, Y + 3.f * S, 9.5f, FLinearColor(1.f, 0.8f, 0.4f));
	Y += 22.f * S;
	Text(Sp.MaterialName.IsEmpty() ? FString(TEXT("—")) : Sp.MaterialName, X + 12.f * S, Y, 10.f, Dim);
	Y += 19.f * S;
	// Weight on a log scale (50 g .. 20 kg)
	const FString WeightText = M < 1.f ? FString::Printf(TEXT("%.0f g"), M * 1000.f) : FString::Printf(TEXT("%.1f kg"), M);
	Text(TEXT("重量"), X + 12.f * S, Y, 10.f, Dim);
	const float F = FMath::Clamp(FMath::Loge(M / 0.05f) / FMath::Loge(20.f / 0.05f), 0.02f, 1.f);
	const float BX = X + 46.f * S, BW = W - 46.f * S - 70.f * S;
	Rect(BX, Y + 4.f * S, BW, 7.f * S, FLinearColor(0.06f, 0.08f, 0.11f, 0.95f));
	Rect(BX, Y + 4.f * S, BW * F, 7.f * S, FMath::Lerp(FLinearColor(0.45f, 0.85f, 0.5f), FLinearColor(1.f, 0.4f, 0.32f), FMath::Clamp((M - 1.f) / 12.f, 0.f, 1.f)));
	Text(WeightText, BX + BW + 6.f * S, Y - 1.f * S, 11.f, FLinearColor::White, true);
	Y += 19.f * S;
	Text(FString::Printf(TEXT("尺寸  %.0f × %.0f × %.0f cm  ·  %.1f L"), D.X, D.Y, D.Z, P->GetVolumeLiters()), X + 12.f * S, Y, 10.f, Dim);
	Y += 21.f * S;
	float TX = X + 12.f * S;
	for (const TPair<FString, FLinearColor>& T : InfoTags)
	{
		const FVector2D TS = Measure(T.Key, 9.f);
		if (TX + TS.X + 12.f * S > X + W - 6.f * S) { TX = X + 12.f * S; Y += 19.f * S; }
		Rect(TX, Y, TS.X + 10.f * S, 16.f * S, FLinearColor(T.Value.R, T.Value.G, T.Value.B, 0.18f));
		Text(T.Key, TX + 5.f * S, Y + 1.5f * S, 9.f, T.Value);
		TX += TS.X + 16.f * S;
	}
	Y += 22.f * S;
	for (const FString& L : DescLines) { Text(L, X + 12.f * S, Y, 9.5f, FLinearColor(0.85f, 0.87f, 0.9f)); Y += 15.f * S; }
	if (InsideLines.Num() > 0)
	{
		Y += 4.f * S;
		Rect(X + 12.f * S, Y, W - 24.f * S, 1.f * S, FLinearColor(0.55f, 0.95f, 0.8f, 0.5f));
		Y += 4.f * S;
		for (const FString& L : InsideLines) { Text(L, X + 12.f * S, Y, 9.5f, FLinearColor(0.7f, 0.98f, 0.85f)); Y += 15.f * S; }
	}
}

TArray<FString> APlanetHUD::Wrap(const FString& Str, float Size, float MaxW) const
{
	TArray<FString> Lines;
	FString Cur;
	for (int32 i = 0; i < Str.Len(); ++i)
	{
		const FString Next = Cur + Str[i];
		if (Cur.Len() > 0 && Measure(Next, Size).X > MaxW)
		{
			Lines.Add(Cur);
			Cur = FString::Chr(Str[i]);
		}
		else Cur = Next;
	}
	if (!Cur.IsEmpty()) Lines.Add(Cur);
	return Lines;
}

void APlanetHUD::DrawBookPage(const APlanetCharacter* C)
{
	const APlanetProp* P = C->GetInspected() ? C->GetInspected() : C->GetHeld();
	if (!P || P->GetSpec().UseKind != EPlanetPropUse::Read || !P->IsOpen() || P->Pages.Num() == 0) return;
	// A sheet of paper on the left with what the open page says
	const float W = 300.f * S, X = 28.f * S;
	const TArray<FString> Lines = Wrap(P->GetPageText(), 12.5f, W - 36.f * S);
	const float H = 58.f * S + Lines.Num() * 21.f * S + 30.f * S;
	const float Y0 = Canvas->ClipY * (C->IsInspecting() ? 0.86f : 0.6f) - H;   // bottom left while the book fills the view
	Rect(X, Y0, W, H, FLinearColor(0.93f, 0.9f, 0.82f, 0.94f));
	Rect(X, Y0, 4.f * S, H, FLinearColor(0.55f, 0.36f, 0.2f, 0.95f));
	const FLinearColor Ink(0.16f, 0.13f, 0.1f), Faint(0.42f, 0.36f, 0.3f);
	Text(FString::Printf(TEXT("《%s》"), *P->DisplayName), X + 18.f * S, Y0 + 12.f * S, 13.f, Ink, true);
	Text(FString::Printf(TEXT("第 %d / %d 页"), P->GetPageIndex() + 1, P->Pages.Num()), X + 18.f * S, Y0 + 33.f * S, 9.5f, Faint);
	float Y = Y0 + 56.f * S;
	for (const FString& L : Lines) { Text(L, X + 18.f * S, Y, 12.5f, Ink); Y += 21.f * S; }
	Text(TEXT("[E] 翻到下一页 · [Z] 合上"), X + 18.f * S, Y + 6.f * S, 9.5f, Faint);
}

void APlanetHUD::DrawActionIcon(int32 Index, const FVector2D& Ctr, float R, const FLinearColor& Col)
{
	auto L = [&](const FVector2D& A, const FVector2D& B, float T = 2.f)
	{
		Canvas->K2_DrawLine(Ctr + A * R, Ctr + B * R, T * S, Col);
	};
	auto Arrow = [&](const FVector2D& A, const FVector2D& B, float T = 2.f)
	{
		L(A, B, T);
		const FVector2D D = (B - A).GetSafeNormal(), N(-D.Y, D.X);
		L(B, B - D * 0.35f + N * 0.25f, T);
		L(B, B - D * 0.35f - N * 0.25f, T);
	};
	auto Bag = [&](float Y0)
	{
		L(FVector2D(-0.7f, Y0), FVector2D(0.7f, Y0)); L(FVector2D(0.7f, Y0), FVector2D(0.6f, 0.95f));
		L(FVector2D(0.6f, 0.95f), FVector2D(-0.6f, 0.95f)); L(FVector2D(-0.6f, 0.95f), FVector2D(-0.7f, Y0));
		L(FVector2D(-0.3f, Y0), FVector2D(-0.25f, Y0 - 0.25f), 1.4f); L(FVector2D(-0.25f, Y0 - 0.25f), FVector2D(0.25f, Y0 - 0.25f), 1.4f); L(FVector2D(0.25f, Y0 - 0.25f), FVector2D(0.3f, Y0), 1.4f);
		L(FVector2D(-0.45f, Y0 + 0.4f), FVector2D(0.45f, Y0 + 0.4f), 1.2f);
	};
	auto Box = [&](float X0, float Y0, float X1, float Y1, float T = 2.f)
	{
		L(FVector2D(X0, Y0), FVector2D(X1, Y0), T); L(FVector2D(X1, Y0), FVector2D(X1, Y1), T);
		L(FVector2D(X1, Y1), FVector2D(X0, Y1), T); L(FVector2D(X0, Y1), FVector2D(X0, Y0), T);
	};
	switch (Index)
	{
	case PlanetActions::Dash:      // running figure with speed lines
		Canvas->K2_DrawPolygon(nullptr, Ctr + FVector2D(0.35f, -0.7f) * R, FVector2D(0.17f * R), 10, Col);
		L(FVector2D(0.25f, -0.45f), FVector2D(0.f, 0.2f));
		L(FVector2D(0.f, 0.2f), FVector2D(0.35f, 0.55f)); L(FVector2D(0.35f, 0.55f), FVector2D(0.2f, 0.95f));
		L(FVector2D(0.f, 0.2f), FVector2D(-0.3f, 0.5f)); L(FVector2D(-0.3f, 0.5f), FVector2D(-0.6f, 0.45f));
		L(FVector2D(0.2f, -0.3f), FVector2D(0.6f, -0.05f)); L(FVector2D(0.2f, -0.3f), FVector2D(-0.2f, -0.2f));
		for (int32 k = 0; k < 3; ++k) L(FVector2D(-1.f, -0.45f + k * 0.3f), FVector2D(-0.55f + k * 0.05f, -0.45f + k * 0.3f), 1.3f);
		break;
	case PlanetActions::PickUp:    // hand lifting a box
		Box(-0.4f, 0.25f, 0.4f, 0.95f);
		Arrow(FVector2D(0.f, 0.1f), FVector2D(0.f, -0.95f));
		L(FVector2D(-0.4f, 0.25f), FVector2D(0.4f, 0.95f), 1.f);
		break;
	case PlanetActions::Stash:     // into the bag
		Bag(-0.05f);
		Arrow(FVector2D(0.f, -1.f), FVector2D(0.f, 0.15f));
		break;
	case PlanetActions::TakeOut:   // out of the bag
		Bag(-0.05f);
		Arrow(FVector2D(0.f, 0.45f), FVector2D(0.f, -1.f));
		break;
	case PlanetActions::PutDown:   // box lowered onto a surface
		L(FVector2D(-1.f, 0.9f), FVector2D(1.f, 0.9f), 2.2f);
		Box(-0.4f, 0.1f, 0.4f, 0.75f);
		Arrow(FVector2D(0.f, -1.f), FVector2D(0.f, -0.15f), 1.6f);
		break;
	case PlanetActions::Throw:     // box flying off along an arc
		for (int32 k = 0; k < 6; ++k)
		{
			const float a = FMath::Lerp(200.f, 300.f, k / 6.f), b = FMath::Lerp(200.f, 300.f, (k + 1) / 6.f);
			if (k % 2 == 0) L(FVector2D(0.2f, 0.7f) + FVector2D(FMath::Cos(FMath::DegreesToRadians(a)), FMath::Sin(FMath::DegreesToRadians(a))) * 1.f,
				FVector2D(0.2f, 0.7f) + FVector2D(FMath::Cos(FMath::DegreesToRadians(b)), FMath::Sin(FMath::DegreesToRadians(b))) * 1.f, 1.4f);
		}
		Box(0.35f, -0.75f, 0.95f, -0.15f);
		L(FVector2D(-0.9f, 0.95f), FVector2D(-0.4f, 0.95f), 1.2f);
		break;
	case PlanetActions::JumpUp:    // figure over an up arrow
		Canvas->K2_DrawPolygon(nullptr, Ctr + FVector2D(0.f, -0.75f) * R, FVector2D(0.17f * R), 10, Col);
		L(FVector2D(0.f, -0.55f), FVector2D(0.f, 0.05f));
		L(FVector2D(0.f, -0.4f), FVector2D(-0.4f, -0.7f)); L(FVector2D(0.f, -0.4f), FVector2D(0.4f, -0.7f));
		L(FVector2D(0.f, 0.05f), FVector2D(-0.3f, 0.35f)); L(FVector2D(0.f, 0.05f), FVector2D(0.3f, 0.35f));
		L(FVector2D(-0.8f, 0.95f), FVector2D(0.8f, 0.95f), 1.4f);
		Arrow(FVector2D(-0.75f, 0.75f), FVector2D(-0.75f, 0.1f), 1.3f);
		break;
	case PlanetActions::Use:       // pointing hand / E key
		Box(-0.75f, -0.75f, 0.75f, 0.75f, 1.6f);
		L(FVector2D(-0.3f, -0.45f), FVector2D(-0.3f, 0.45f)); L(FVector2D(-0.3f, -0.45f), FVector2D(0.3f, -0.45f));
		L(FVector2D(-0.3f, 0.f), FVector2D(0.2f, 0.f)); L(FVector2D(-0.3f, 0.45f), FVector2D(0.3f, 0.45f));
		break;
	default: break;
	}
}

// ------------------------------------------------------------------------------------------
// Star map (M) and the teleport fade
// ------------------------------------------------------------------------------------------

void APlanetHUD::Diamond(const FVector2D& P, float R, const FLinearColor& Fill, const FLinearColor& Edge)
{
	FCanvasNGonItem Outer(P, FVector2D(R + 2.f * S, R + 2.f * S), 4, Edge);
	Outer.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Outer);
	FCanvasNGonItem Inner(P, FVector2D(R, R), 4, Fill);
	Inner.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Inner);
}

void APlanetHUD::DrawIntro(const APlanetCharacter* C)
{
	const float T = C->GetIntro();
	const float Sky = 1.f - FMath::SmoothStep(0.f, 0.14f, T);
	if (Sky > 0.f)
	{
		FLinearColor Col = PlanetLoading::SkyBottom();
		Col.A = Sky;
		Rect(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, Col);
	}
	const float Words = 1.f - FMath::SmoothStep(0.4f, 0.68f, T);
	if (Words <= 0.f) return;
	const float CX = Canvas->ClipX * 0.5f, Y = Canvas->ClipY * 0.14f;
	const FLinearColor Shadow(0.f, 0.f, 0.f, 0.45f * Words);
	Text(TEXT("TINY PLANET"), CX + 2.f * S, Y + 2.f * S, 34.f, Shadow, true, true);
	Text(TEXT("TINY PLANET"), CX, Y, 34.f, FLinearColor(1.f, 0.95f, 0.86f, Words), true, true);
	const FString Name = PlanetUser::GetName();
	if (!Name.IsEmpty())
	{
		const FString Sub = FString::Printf(TEXT("%s 的星球"), *Name);
		Text(Sub, CX + 1.5f * S, Y + 52.f * S + 1.5f * S, 17.f, Shadow, true, true);
		Text(Sub, CX, Y + 52.f * S, 17.f, FLinearColor(1.f, 0.85f, 0.55f, Words), true, true);
	}
	const TCHAR* Hint = bTouch ? TEXT("点一下屏幕跳过") : TEXT("点鼠标或按空格跳过");
	Text(Hint, CX, Canvas->ClipY - 46.f * S, 12.f, FLinearColor(1.f, 1.f, 1.f, 0.6f * Words), false, true);
}

void APlanetHUD::DrawFade(const APlanetCharacter* C)
{
	if (!C || C->GetTeleportFade() <= 0.f) return;
	const float F = C->GetTeleportFade();
	Rect(0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.f, 0.01f, 0.02f, F * F * (3.f - 2.f * F)));
}

bool APlanetHUD::MapHit(const FVector2D& ScreenPos, int32& OutIndex, int32& OutKind) const
{
	for (int32 i = MapHits.Num() - 1; i >= 0; --i)   // panels are drawn last, so they win over globe icons
	{
		if (MapHits[i].Box.IsInside(ScreenPos))
		{
			OutIndex = MapHits[i].Index;
			OutKind = MapHits[i].Kind;
			return true;
		}
	}
	return false;
}

void APlanetHUD::DrawMap(APlanetWorld* Planet, const APlanetCharacter* C)
{
	MapHits.Reset();
	const float A = FMath::Clamp((C->MapTime - 0.3f) / 0.45f, 0.f, 1.f);   // fade the UI in once the camera has pulled out
	auto Al = [&](FLinearColor Col) { Col.A *= A; return Col; };
	float MX = -1.f, MY = -1.f;
	APlanetPlayerController::GetPointer(PlayerOwner, MX, MY);
	const FVector2D Mouse(MX, MY);
	auto In = [&](float X, float Y, float W, float H) { return MX >= X && MX <= X + W && MY >= Y && MY <= Y + H; };

	const FVector Center = Planet->GetPlanetCenter();
	const FVector CamPos = PlayerOwner && PlayerOwner->PlayerCameraManager ? PlayerOwner->PlayerCameraManager->GetCameraLocation() : Center + FVector(0, 0, 1e5f);
	const float CamDist = FVector::Dist(CamPos, Center);
	const FVector CamDir = (CamPos - Center).GetSafeNormal();
	// On the side of the globe facing the camera (over the horizon)
	auto Visible = [&](const FVector& W)
	{
		const FVector N = W - Center;
		return FVector::DotProduct(N.GetSafeNormal(), CamDir) > N.Size() / CamDist + 0.02f;
	};
	auto Proj = [&](const FVector& W) { const FVector P = Canvas->Project(W); return FVector2D(P.X, P.Y); };
	const FVector MeDir = (C->GetActorLocation() - Center).GetSafeNormal();
	auto DistText = [&](const APlanetWaypoint* W)
	{
		const float M = FMath::Acos(FMath::Clamp(FVector::DotProduct(MeDir, (W->GetActorLocation() - Center).GetSafeNormal()), -1.f, 1.f)) * Planet->GetRadius() / 100.f;
		return M < 12.f ? FString(TEXT("你就在这里")) : FString::Printf(TEXT("%.0f 米"), M);
	};
	const FLinearColor LitCol(0.35f, 0.9f, 1.f), DarkCol(0.46f, 0.49f, 0.54f), Edge(0.02f, 0.04f, 0.08f, 0.9f), Grey(0.62f, 0.66f, 0.72f);
	const auto& Wps = C->Waypoints;
	const float T = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	// ---- Title ----
	Text(TEXT("星 图"), Canvas->ClipX * 0.5f, 16.f * S, 20.f, Al(Accent), true, true);
	Text(TEXT("点亮的传送塔之间可以瞬间往返"), Canvas->ClipX * 0.5f, 48.f * S, 10.5f, Al(Soft), false, true);

	// ---- Markers on the globe ----
	for (int32 i = 0; i < Wps.Num(); ++i)
	{
		const APlanetWaypoint* W = Wps[i];
		if (!W || !Visible(W->GetActorLocation())) continue;
		const FVector2D Pt = Proj(W->GetActorLocation() + W->GetUp() * 200.f);
		const bool bSel = C->MapSel == i;
		const bool bHover = FVector2D::Distance(Mouse, Pt) < 16.f * S;
		const float R = (bSel ? 10.f : bHover ? 8.5f : 7.f) * S;
		if (bSel)
		{
			const float Ring = R + (6.f + 2.f * FMath::Sin(T * 4.f)) * S;
			Diamond(Pt, Ring, Al(FLinearColor(1.f, 0.85f, 0.4f, 0.35f)), Al(FLinearColor(1.f, 0.85f, 0.4f, 0.9f)));
		}
		Diamond(Pt, R, Al(W->IsActive() ? LitCol : DarkCol), Al(Edge));
		if (!W->IsActive())
		{
			FCanvasNGonItem Dot(Pt, FVector2D(2.5f * S, 2.5f * S), 8, Al(Edge));
			Canvas->DrawItem(Dot);
		}
		Text(W->GetPlaceName(), Pt.X, Pt.Y + R + 4.f * S, bSel ? 12.f : 10.5f, Al(bSel ? HighlightKey : W->IsActive() ? FLinearColor::White : Grey), bSel, true);
		MapHits.Add({ FBox2D(Pt - FVector2D(16.f * S), Pt + FVector2D(16.f * S)), i, 0 });
	}
	// You (an arrow pointing the way you face)
	if (Visible(C->GetActorLocation()))
	{
		const FVector2D Pt = Proj(C->GetActorLocation());
		FVector2D Dir = Proj(C->GetActorLocation() + C->GetActorForwardVector() * 1200.f) - Pt;
		Dir = Dir.IsNearlyZero() ? FVector2D(0.f, -1.f) : Dir.GetSafeNormal();
		const FVector2D Side(-Dir.Y, Dir.X);
		FCanvasNGonItem Halo(Pt, FVector2D(13.f * S, 13.f * S), 20, Al(FLinearColor(1.f, 0.55f, 0.2f, 0.3f + 0.15f * FMath::Sin(T * 5.f))));
		Halo.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Halo);
		FCanvasTriangleItem Tri(Pt + Dir * 12.f * S, Pt - Dir * 7.f * S + Side * 8.f * S, Pt - Dir * 7.f * S - Side * 8.f * S, Canvas->DefaultTexture ? Canvas->DefaultTexture->GetResource() : nullptr);
		Tri.SetColor(Al(FLinearColor(1.f, 0.6f, 0.25f)));
		Tri.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tri);
		Text(TEXT("你"), Pt.X, Pt.Y - 30.f * S, 11.f, Al(FLinearColor(1.f, 0.75f, 0.45f)), true, true);
	}

	// ---- List of towers (left) ----
	int32 Lit = 0;
	for (const APlanetWaypoint* W : Wps) Lit += W && W->IsActive() ? 1 : 0;
	const float LX = 22.f * S, LY = 86.f * S, LW = 300.f * S, RowH = 46.f * S;
	const float LH = 50.f * S + Wps.Num() * RowH + 8.f * S;
	Rect(LX, LY, LW, LH, Al(FLinearColor(0.015f, 0.025f, 0.05f, 0.84f)));
	Frame(LX, LY, LW, LH, Al(FLinearColor(0.3f, 0.6f, 0.9f, 0.55f)), 1.5f);
	Text(FString::Printf(TEXT("传送塔 · 已点亮 %d / %d"), Lit, Wps.Num()), LX + 16.f * S, LY + 13.f * S, 13.f, Al(Accent), true);
	for (int32 i = 0; i < Wps.Num(); ++i)
	{
		const APlanetWaypoint* W = Wps[i];
		if (!W) continue;
		const float EX = LX + 8.f * S, EY = LY + 46.f * S + i * RowH, EW = LW - 16.f * S, EH = RowH - 4.f * S;
		const bool bSel = C->MapSel == i;
		if (bSel || In(EX, EY, EW, EH)) Rect(EX, EY, EW, EH, Al(bSel ? FLinearColor(0.1f, 0.3f, 0.5f, 0.85f) : FLinearColor(0.2f, 0.25f, 0.35f, 0.7f)));
		if (bSel) Frame(EX, EY, EW, EH, Al(HighlightKey), 1.5f);
		Diamond(FVector2D(EX + 18.f * S, EY + EH * 0.5f), 6.f * S, Al(W->IsActive() ? LitCol : DarkCol), Al(Edge));
		Text(W->GetPlaceName(), EX + 36.f * S, EY + 4.f * S, 12.f, Al(W->IsActive() ? FLinearColor::White : Grey), true);
		const FString Sub = W->IsActive() ? FString::Printf(TEXT("%s · %s"), *W->GetKind(), *DistText(W)) : FString::Printf(TEXT("未点亮 · %s"), *DistText(W));
		Text(Sub, EX + 36.f * S, EY + 23.f * S, 9.5f, Al(FLinearColor(0.68f, 0.72f, 0.78f)));
		MapHits.Add({ FBox2D(FVector2D(EX, EY), FVector2D(EX + EW, EY + EH)), i, 0 });
	}

	// ---- Selected tower (right) ----
	if (Wps.IsValidIndex(C->MapSel) && Wps[C->MapSel])
	{
		const APlanetWaypoint* W = Wps[C->MapSel];
		// on touch screens it starts under the big round buttons of the top right (许愿 / 返回)
		const float PW = 320.f * S, PH = 182.f * S, PX = Canvas->ClipX - PW - 22.f * S, PY = bTouch ? FMath::Max(86.f * S, Canvas->ClipY * 0.18f) : 86.f * S;
		Rect(PX, PY, PW, PH, Al(FLinearColor(0.015f, 0.025f, 0.05f, 0.84f)));
		Frame(PX, PY, PW, PH, Al(FLinearColor(0.3f, 0.6f, 0.9f, 0.55f)), 1.5f);
		Text(W->GetPlaceName(), PX + 18.f * S, PY + 14.f * S, 17.f, Al(FLinearColor::White), true);
		Text(W->GetKind(), PX + 18.f * S, PY + 46.f * S, 11.f, Al(Soft));
		Text(FString::Printf(TEXT("距离：%s（沿地面）"), *DistText(W)), PX + 18.f * S, PY + 68.f * S, 11.f, Al(Soft));
		Text(W->IsActive() ? TEXT("已点亮 · 可以传送") : TEXT("未点亮 · 走到塔旁就能点亮它"), PX + 18.f * S, PY + 90.f * S, 11.f,
			Al(W->IsActive() ? LitCol : FLinearColor(1.f, 0.65f, 0.35f)), true);
		const float BX = PX + 18.f * S, BY = PY + PH - 52.f * S, BW = PW - 36.f * S, BH = 36.f * S;
		const bool bOk = W->IsActive();
		const bool bHover = In(BX, BY, BW, BH);
		Rect(BX, BY, BW, BH, Al(bOk ? (bHover ? FLinearColor(0.2f, 0.6f, 0.9f, 0.95f) : FLinearColor(0.1f, 0.42f, 0.7f, 0.95f)) : FLinearColor(0.18f, 0.2f, 0.24f, 0.9f)));
		if (bOk) Frame(BX, BY, BW, BH, Al(FLinearColor(0.6f, 0.9f, 1.f, 0.8f)), 1.f);
		Text(bOk ? TEXT("传送（Enter）") : TEXT("尚未点亮"), BX + BW * 0.5f, BY + 8.f * S, 13.f, Al(bOk ? FLinearColor::White : Grey), true, true);
		MapHits.Add({ FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + BH)), C->MapSel, 1 });
	}
	// Close
	{
		const float BW = 92.f * S, BH = 30.f * S, BX = Canvas->ClipX - BW - 22.f * S, BY = 30.f * S;
		Rect(BX, BY, BW, BH, Al(In(BX, BY, BW, BH) ? FLinearColor(0.25f, 0.3f, 0.4f, 0.9f) : FLinearColor(0.1f, 0.12f, 0.18f, 0.85f)));
		Text(TEXT("关闭  M"), BX + BW * 0.5f, BY + 6.f * S, 11.5f, Al(FLinearColor::White), false, true);
		MapHits.Add({ FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + BH)), -1, 2 });
	}
	// Help
	const TCHAR* Help = TEXT("拖动 / WASD 转动星球 · 滚轮 缩放 · 点图标或列表选择 · ↑↓ 切换 · Enter 传送 · M / Esc 关闭");
	Text(Help, Canvas->ClipX * 0.5f, Canvas->ClipY - 34.f * S, 10.5f, Al(FLinearColor(0.75f, 0.8f, 0.86f)), false, true);

	// Toast (e.g. "not lit yet") on top of the map
	float TA = 0.f;
	const FString Msg = C->GetToast(TA);
	if (!Msg.IsEmpty())
	{
		const FVector2D Sz = Measure(Msg, 13.f);
		const float BX = Canvas->ClipX * 0.5f - Sz.X * 0.5f - 18.f * S, BY = Canvas->ClipY - 90.f * S;
		Rect(BX, BY, Sz.X + 36.f * S, Sz.Y + 16.f * S, FLinearColor(0.02f, 0.04f, 0.08f, 0.75f * TA));
		Text(Msg, Canvas->ClipX * 0.5f, BY + 8.f * S, 13.f, FLinearColor(1.f, 0.95f, 0.85f, TA), false, true);
	}
}

// ------------------------------------------------------------------------------------------
// The live room (PlanetLive.cpp): the others' names and speech, the chat lines
// ------------------------------------------------------------------------------------------

void APlanetHUD::DrawLive(const APlanetCharacter* C)
{
	if (!C || !PlayerOwner || !PlayerOwner->PlayerCameraManager) return;
	const int32 State = C->GetLiveState();
	if (State == 0) return;
	TArray<APlanetCharacter::FLivePlayer> Players;
	C->GetLivePlayers(Players);
	const FVector Cam = PlayerOwner->PlayerCameraManager->GetCameraLocation();
	UWorld* World = GetWorld();

	// ---- Over their heads: the name (dim when something is in the way), what they just said ----
	for (const APlanetCharacter::FLivePlayer& P : Players)
	{
		FVector2D Sp;
		if (!PlayerOwner->ProjectWorldLocationToScreen(P.Head, Sp, true)) continue;
		if (Sp.X < -200.f || Sp.Y < -200.f || Sp.X > Canvas->ClipX + 200.f || Sp.Y > Canvas->ClipY + 200.f) continue;
		const float Dist = FVector::Dist(Cam, P.Head) / 100.f;
		const float Scale = FMath::GetMappedRangeValueClamped(FVector2f(4.f, 80.f), FVector2f(1.f, 0.6f), Dist);
		bool bSeen = true;
		if (World && !P.bMe)
		{
			FCollisionQueryParams Q(SCENE_QUERY_STAT(LiveTag), false);
			Q.AddIgnoredActor(C);
			if (P.Body) Q.AddIgnoredActor(P.Body);
			FHitResult Hit;
			bSeen = !World->LineTraceSingleByChannel(Hit, Cam, P.Head, ECC_Visibility, Q);
		}
		const float A = bSeen ? 1.f : 0.4f;
		float Y = Sp.Y;
		if (!P.bMe)
		{
			const FString Tag = P.Doing.IsEmpty() || P.Doing == TEXT("站着") ? P.Name : FString::Printf(TEXT("%s · %s"), *P.Name, *P.Doing);
			const float Size = 12.f * Scale;
			const FVector2D Sz = Measure(Tag, Size, true);
			Rect(Sp.X - Sz.X * 0.5f - 7.f * S, Y - Sz.Y - 4.f * S, Sz.X + 14.f * S, Sz.Y + 4.f * S, FLinearColor(0.02f, 0.03f, 0.06f, 0.55f * A));
			Text(Tag, Sp.X, Y - Sz.Y - 2.f * S, Size, FLinearColor(1.f, 0.86f, 0.55f, A), true, true);
			Y -= Sz.Y + 8.f * S;
		}
		if (!P.Bubble.IsEmpty() && P.BubbleAlpha > 0.f)
		{
			FString Said = P.Bubble;
			if (Said.Len() > 28) Said = Said.Left(27) + TEXT("…");
			const float Size = 13.f * Scale;
			const FVector2D Sz = Measure(Said, Size);
			const float BA = P.BubbleAlpha * A;
			const float BW = Sz.X + 20.f * S, BH = Sz.Y + 10.f * S;
			const float BX = Sp.X - BW * 0.5f, BY = Y - BH - 6.f * S;
			Rect(BX, BY, BW, BH, FLinearColor(0.97f, 0.97f, 0.95f, 0.92f * BA));
			// the little tail under the bubble
			FCanvasTriangleItem Tail(FVector2D(Sp.X - 6.f * S, BY + BH), FVector2D(Sp.X + 6.f * S, BY + BH), FVector2D(Sp.X, BY + BH + 7.f * S),
				Canvas->DefaultTexture ? Canvas->DefaultTexture->GetResource() : nullptr);
			Tail.SetColor(FLinearColor(0.97f, 0.97f, 0.95f, 0.92f * BA));
			Tail.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Tail);
			FCanvasTextItem Item(FVector2D(Sp.X, BY + 5.f * S), FText::FromString(Said), PlanetFont::Get(Size * S, false), FLinearColor(0.08f, 0.08f, 0.12f, BA));
			Item.bCentreX = true;
			Canvas->DrawItem(Item);
		}
	}

	// ---- Left side: who is here, then the last chat lines (all of them while the chat bar is open) ----
	const bool bOpen = C->IsLiveChatOpen();
	const double Now = FPlatformTime::Seconds();
	const float X = 22.f * S + SafeL;
	float Y = Canvas->ClipY * (bTouch ? 0.30f : 0.42f);
	int32 Others = 0;
	for (const APlanetCharacter::FLivePlayer& P : Players) Others += P.bMe ? 0 : 1;
	{
		const FLinearColor Dot = State == 2 ? FLinearColor(0.35f, 0.95f, 0.5f) : FLinearColor(1.f, 0.8f, 0.25f);
		Rect(X, Y + 5.f * S, 8.f * S, 8.f * S, Dot);
		const FString Head = State == 2
			? (Others > 0 ? FString::Printf(TEXT("联机中 · 这里还有 %d 个人"), Others) : FString(TEXT("联机中 · 只有你在这里")))
			: FString(TEXT("正在连服务器…"));
		Text(Head, X + 14.f * S, Y, 10.5f, FLinearColor(0.85f, 0.92f, 0.95f, 0.9f));
		Y += 18.f * S;
		if (!C->GetLiveFollow().IsEmpty())
		{
			Text(FString::Printf(TEXT("→ 跟着 %s"), *C->GetLiveFollow()), X + 14.f * S, Y, 10.5f, FLinearColor(1.f, 0.78f, 0.45f, 0.95f));
			Y += 18.f * S;
		}
	}
	const TArray<APlanetCharacter::FLiveChatLine>& Lines = C->GetLiveChat();
	const int32 Show = bOpen ? 12 : 6;
	const int32 First = FMath::Max(0, Lines.Num() - Show);
	for (int32 i = First; i < Lines.Num(); ++i)
	{
		const APlanetCharacter::FLiveChatLine& L = Lines[i];
		const float Age = float(Now - L.Time);
		const float A = bOpen ? 1.f : FMath::Clamp(14.f - Age, 0.f, 1.f);
		if (A <= 0.f) continue;
		FString Line = L.bSystem ? L.Text : FString::Printf(TEXT("%s：%s"), *L.Name, *L.Text);
		if (Line.Len() > 40) Line = Line.Left(39) + TEXT("…");
		const FVector2D Sz = Measure(Line, 12.f);
		Rect(X - 4.f * S, Y - 1.f * S, Sz.X + 12.f * S, Sz.Y + 3.f * S, FLinearColor(0.01f, 0.02f, 0.04f, 0.45f * A));
		const FLinearColor Col = L.bSystem ? FLinearColor(0.7f, 0.8f, 0.85f, A) : L.bMine ? FLinearColor(1.f, 0.86f, 0.55f, A) : FLinearColor(0.95f, 0.96f, 0.98f, A);
		Text(Line, X, Y, 12.f, Col, !L.bSystem && !L.bMine ? false : L.bMine);
		Y += Sz.Y + 4.f * S;
	}
	if (!bOpen && Others > 0 && Lines.Num() == 0)
	{
		Text(bTouch ? TEXT("菜单 → 聊天 说话") : TEXT("回车 或 / 说话"), X, Y, 10.f, FLinearColor(0.8f, 0.85f, 0.9f, 0.7f));
	}
}
