// 调整键位: the player's own layout of the touch controls.
//
// 菜单 → 调整键位 opens an editing screen over the game: every movable control is shown (also the ones that only
// appear now and then, like 上下车 or 下降), a finger drags it anywhere, a tap selects it and two sliders set its size
// and how solid it is. The stick can float (it lands wherever the thumb does, on its side of the screen) or stay
// fixed at its place. 保存 keeps it for this player (Settings.json, "TinyPlanet.Touch"), 取消 goes back to how it was,
// 全部重置 to the default layout.
//
// A position is kept as a distance from the nearer side and the nearer top / bottom, in hundredths of the screen
// height, so a layout made on one phone still sits where it should on a wider or narrower screen.

#include "PlanetPlayerController.h"
#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetUser.h"

namespace
{
	const FName EditIds[] = { "Stick", "Jump", "Dash", "Use", "Down", "Fly", "Near", "God", "More" };
	constexpr float NearHalfX = 16.f, NearHalfY = 3.2f;   // the stand-in for the nearby list (hundredths of the height)
	constexpr float MinScale = 0.6f, MaxScale = 1.6f, MinAlpha = 0.2f;
	const TCHAR* LayoutBase = TEXT("TinyPlanet.Touch");

	bool IsMovable(FName Id)
	{
		for (const FName& E : EditIds) if (E == Id) return true;
		return false;
	}
	FName SlotKey(FName Id) { return Id == "Back" ? FName("More") : Id; }   // 返回 takes the place of 菜单
}

FString APlanetPlayerController::TouchEditName(FName Id)
{
	if (Id == "Stick") return TEXT("摇杆");
	if (Id == "Jump") return TEXT("跳");
	if (Id == "Dash") return TEXT("冲刺");
	if (Id == "Use") return TEXT("上下车");
	if (Id == "Down") return TEXT("下降");
	if (Id == "Fly") return TEXT("飞");
	if (Id == "Near") return TEXT("附近的东西");
	if (Id == "God") return TEXT("许愿");
	if (Id == "More") return TEXT("菜单");
	return Id.ToString();
}

FVector2D APlanetPlayerController::DefaultSpot(FName Id, float& OutRadiusU) const
{
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	const float W = FMath::Max(1, VW), H = FMath::Max(1, VH), U = H / 100.f;
	const float L = SafeInsets.X, R = W - SafeInsets.Y, RX = R - 2.f * U;
	OutRadiusU = 0.f;
	Id = SlotKey(Id);
	if (Id == "Jump") { OutRadiusU = 10.f; return FVector2D(RX - 13.f * U, H - 17.f * U); }
	if (Id == "Use") { OutRadiusU = 7.f; return FVector2D(RX - 33.f * U, H - 10.f * U); }
	if (Id == "Dash") { OutRadiusU = 6.5f; return FVector2D(RX - 11.f * U, H - 40.f * U); }
	if (Id == "Down") { OutRadiusU = 6.5f; return FVector2D(RX - 29.f * U, H - 30.f * U); }
	if (Id == "Fly") { OutRadiusU = 5.5f; return FVector2D(RX - 47.f * U, H - 21.f * U); }
	if (Id == "Stick") { OutRadiusU = 13.f; return FVector2D(L + 24.f * U, H - 24.f * U); }
	if (Id == "Near") return FVector2D(W * 0.63f + NearHalfX * U, H * 0.36f);
	if (Id == "God" || Id == "More")
	{
		// left of the minimap, as PlanetMiniMap.cpp lays it out on touch screens (panel 164 S wide, 14 S from the edge)
		const float HS = FMath::Max(0.8f, H / 900.f);
		const float MiniLeft = R - (164.f + 14.f) * HS;
		const float BR = 5.4f, BY = 2.2f * U + BR * U;
		const float X1 = MiniLeft - 2.2f * U - BR * U;
		OutRadiusU = BR;
		return Id == "More" ? FVector2D(X1, BY) : FVector2D(X1 - 2.f * BR * U - 3.2f * U, BY);
	}
	return FVector2D::ZeroVector;
}

FVector2D APlanetPlayerController::SlotPos(FName Id, const FVector2D& Default) const
{
	const FTouchSlot* S = Slots.Find(SlotKey(Id));
	if (!S || !S->bMoved) return Default;
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	const float W = FMath::Max(1, VW), H = FMath::Max(1, VH), U = H / 100.f;
	const float L = SafeInsets.X, R = W - SafeInsets.Y;
	FVector2D P(S->bRight ? R - S->X * U : L + S->X * U, S->bBottom ? H - S->Y * U : S->Y * U);
	P.X = FMath::Clamp(P.X, L + 3.f * U, R - 3.f * U);
	P.Y = FMath::Clamp(P.Y, 3.f * U, H - 3.f * U);
	return P;
}

float APlanetPlayerController::SlotScale(FName Id) const
{
	const FTouchSlot* S = Slots.Find(SlotKey(Id));
	return S ? S->Scale : 1.f;
}

float APlanetPlayerController::SlotAlpha(FName Id) const
{
	const FTouchSlot* S = Slots.Find(SlotKey(Id));
	return S ? S->Alpha : 1.f;
}

void APlanetPlayerController::SetSlotPos(FName Id, const FVector2D& Center)
{
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	const float W = FMath::Max(1, VW), H = FMath::Max(1, VH), U = H / 100.f;
	const float L = SafeInsets.X, R = W - SafeInsets.Y;
	const FVector2D C(FMath::Clamp(Center.X, L + 3.f * U, R - 3.f * U), FMath::Clamp(Center.Y, 3.f * U, H - 3.f * U));
	FTouchSlot& S = Slots.FindOrAdd(SlotKey(Id));
	S.bMoved = true;
	S.bRight = C.X > (L + R) * 0.5f;
	S.X = (S.bRight ? R - C.X : C.X - L) / U;
	S.bBottom = C.Y > H * 0.5f;
	S.Y = (S.bBottom ? H - C.Y : C.Y) / U;
}

void APlanetPlayerController::LoadTouchSlots()
{
	const FString Who = PlanetUser::GetId();
	if (bSlotsLoaded && Who == SlotsUser) return;
	bSlotsLoaded = true;
	SlotsUser = Who;
	Slots.Reset();
	bStickFixed = false;
	if (bLayoutEdit) { bLayoutEdit = false; EditSel = NAME_None; }   // someone else came in: their layout, not the one on screen
	// "Jump=1,R,13.0,B,17.0,1.00,1.00;Stick=..." : moved, side, x, top/bottom, y, size, opacity
	FString Str;
	if (PlanetUser::GetSetting(LayoutBase, TEXT("Layout"), Str))
	{
		TArray<FString> Items;
		Str.ParseIntoArray(Items, TEXT(";"));
		for (const FString& It : Items)
		{
			FString Id, Rest;
			if (!It.Split(TEXT("="), &Id, &Rest) || !IsMovable(FName(*Id))) continue;
			TArray<FString> F;
			Rest.ParseIntoArray(F, TEXT(","));
			if (F.Num() < 7) continue;
			FTouchSlot S;
			S.bMoved = F[0] == TEXT("1");
			S.bRight = F[1] == TEXT("R");
			S.X = FMath::Clamp(FCString::Atof(*F[2]), 0.f, 400.f);
			S.bBottom = F[3] == TEXT("B");
			S.Y = FMath::Clamp(FCString::Atof(*F[4]), 0.f, 100.f);
			S.Scale = FMath::Clamp(FCString::Atof(*F[5]), MinScale, MaxScale);
			S.Alpha = FMath::Clamp(FCString::Atof(*F[6]), MinAlpha, 1.f);
			Slots.Add(FName(*Id), S);
		}
	}
	FString Fixed;
	if (PlanetUser::GetSetting(LayoutBase, TEXT("FixedStick"), Fixed)) bStickFixed = Fixed == TEXT("1");
}

void APlanetPlayerController::SaveTouchSlots()
{
	TArray<FString> Items;
	for (const TPair<FName, FTouchSlot>& P : Slots)
	{
		const FTouchSlot& S = P.Value;
		Items.Add(FString::Printf(TEXT("%s=%d,%s,%.2f,%s,%.2f,%.2f,%.2f"), *P.Key.ToString(), S.bMoved ? 1 : 0,
			S.bRight ? TEXT("R") : TEXT("L"), S.X, S.bBottom ? TEXT("B") : TEXT("T"), S.Y, S.Scale, S.Alpha));
	}
	PlanetUser::SetSetting(LayoutBase, TEXT("Layout"), FString::Join(Items, TEXT(";")));
	PlanetUser::SetSetting(LayoutBase, TEXT("FixedStick"), bStickFixed ? TEXT("1") : TEXT("0"));
}

void APlanetPlayerController::OpenLayoutEditor()
{
	if (!IsTouchUI() || bLayoutEdit) return;
	LoadTouchSlots();
	// let go of whatever the fingers hold, as lifting them would
	for (const TPair<uint32, FFinger>& F : Fingers)
	{
		if (F.Value.Kind == EFinger::Button && F.Value.Key.IsValid()) SendKey(F.Value.Key, IE_Released);
		if (F.Value.Kind == EFinger::Pointer) SendKey(EKeys::LeftMouseButton, IE_Released);
	}
	Fingers.Reset();
	StickKnob = StickOrigin;
	PinchDist = 0.f;
	bMoreOpen = bQuitAsk = false;
	SavedSlots = Slots;
	bSavedStickFixed = bStickFixed;
	EditSel = NAME_None;
	bLayoutEdit = true;
}

void APlanetPlayerController::CloseLayoutEditor(bool bSave)
{
	if (!bLayoutEdit) return;
	bLayoutEdit = false;
	EditSel = NAME_None;
	Fingers.Reset();
	if (bSave) SaveTouchSlots();
	else
	{
		Slots = SavedSlots;
		bStickFixed = bSavedStickFixed;
	}
	if (APlanetCharacter* C = Cast<APlanetCharacter>(GetPawn())) C->Toast(bSave ? TEXT("键位已保存") : TEXT("键位没有改动"));
}

void APlanetPlayerController::ResetTouchLayout()
{
	LoadTouchSlots();
	Slots.Reset();
	bStickFixed = false;
	if (!bLayoutEdit) SaveTouchSlots();
}

void APlanetPlayerController::LayoutEditor(float W, float H, float U, float L, float R)
{
	// ---- Every movable control, where it is now ----
	for (const FName& Id : EditIds)
	{
		float RadU = 0.f;
		const FVector2D Def = DefaultSpot(Id, RadU);
		FTouchButton B;
		B.Id = Id;
		B.Label = Id == "Use" ? TEXT("下车") : Id == "Down" ? TEXT("降") : Id == "God" ? TEXT("许愿") : Id == "More" ? TEXT("菜单") : TouchEditName(Id);
		B.Center = SlotPos(Id, Def);
		B.Alpha = SlotAlpha(Id);
		B.bEdit = true;
		B.bTop = Id == "God" || Id == "More";
		B.bAccent = Id == "Jump";
		if (Id == "Near") B.Half = FVector2D(NearHalfX * U, NearHalfY * U);
		else B.Radius = RadU * U * SlotScale(Id);
		TouchButtons.Add(B);
	}

	// ---- The toolbar: a card along the top, clear of 许愿 / 菜单's default place ----
	float GodRad = 0.f;
	const float GodLeft = DefaultSpot("God", GodRad).X - (GodRad + 2.f) * U;
	const float CardW = FMath::Max(60.f * U, FMath::Min(100.f * U, GodLeft - (L + 2.f * U)));
	const float CardH = 31.f * U, Top = 2.f * U;
	const float CX = FMath::Max(L + 2.f * U + CardW * 0.5f, FMath::Min(W * 0.5f, GodLeft - CardW * 0.5f));
	const float Left = CX - CardW * 0.5f;
	EditCard = FBox2D(FVector2D(Left, Top), FVector2D(Left + CardW, Top + CardH));

	auto Words = [&](FName Id, const FString& Label, float X, float Y)
	{
		FTouchButton B;
		B.Id = Id; B.Label = Label; B.Center = FVector2D(X, Y); B.bHeading = true;
		TouchButtons.Add(B);
	};
	Words("EdTitle", TEXT("调整键位"), CX, Top + 4.6f * U);
	const bool bSel = !EditSel.IsNone();
	Words("EdHint", bSel ? FString::Printf(TEXT("「%s」：拖动换位置，下面调大小和透明度"), *TouchEditName(EditSel))
		: FString(TEXT("拖动任意按钮换位置；点一下选中它，再调大小和透明度")), CX, Top + 9.6f * U);

	// two sliders side by side
	const float Half = CardW * 0.5f;
	const FTouchSlot* Sel = bSel ? Slots.Find(EditSel) : nullptr;
	const float Scale = Sel ? Sel->Scale : 1.f, Alpha = Sel ? Sel->Alpha : 1.f;
	const bool bSizable = bSel && EditSel != "Near";
	for (int32 i = 0; i < 2; ++i)
	{
		const float X = Left + Half * (i + 0.5f);
		FString Label = i == 0 ? (bSizable ? FString::Printf(TEXT("大小 %d%%"), FMath::RoundToInt(Scale * 100.f)) : bSel ? FString(TEXT("大小：这个不能调")) : FString(TEXT("大小")))
			: (bSel ? FString::Printf(TEXT("透明度 %d%%"), FMath::RoundToInt(Alpha * 100.f)) : FString(TEXT("透明度")));
		Words(i == 0 ? FName("EdSizeText") : FName("EdAlphaText"), Label, X, Top + 14.6f * U);
		FTouchButton S;
		S.Id = i == 0 ? FName("EdSize") : FName("EdAlpha");
		S.Center = FVector2D(X, Top + 19.4f * U);
		S.Half = FVector2D(Half * 0.5f - 4.f * U, 2.6f * U);
		S.bSlider = true;
		S.Value = i == 0 ? (bSizable ? (Scale - MinScale) / (MaxScale - MinScale) : -1.f) : (bSel ? (Alpha - MinAlpha) / (1.f - MinAlpha) : -1.f);
		TouchButtons.Add(S);
	}

	// 摇杆 浮动 / 固定, 全部重置, 取消, 保存
	struct FTool { FName Id; FString Label; bool bAccent; };
	const FTool Tools[] = {
		{ "EdStick", bStickFixed ? TEXT("摇杆：固定") : TEXT("摇杆：浮动"), false },
		{ "EdReset", TEXT("全部重置"), false },
		{ "EdCancel", TEXT("取消"), false },
		{ "EdSave", TEXT("保存"), true },
	};
	const float Pad = 3.f * U, Gap = 1.6f * U;
	const float TileHalf = (CardW - 2.f * Pad - 3.f * Gap) / 8.f;
	for (int32 i = 0; i < 4; ++i)
	{
		FTouchButton B;
		B.Id = Tools[i].Id; B.Label = Tools[i].Label; B.bAccent = Tools[i].bAccent;
		B.Center = FVector2D(Left + Pad + TileHalf + i * (2.f * TileHalf + Gap), Top + 26.4f * U);
		B.Half = FVector2D(TileHalf, 3.1f * U);
		B.bMenu = true;
		TouchButtons.Add(B);
	}
}

bool APlanetPlayerController::EditTouch(uint32 Handle, ETouchType::Type Type, const FVector2D& Loc)
{
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	const float U = FMath::Max(1, VH) / 100.f;

	auto Slide = [&](const FTouchButton& B, float X)
	{
		if (EditSel.IsNone()) return;
		const float T = FMath::Clamp((X - (B.Center.X - B.Half.X)) / FMath::Max(2.f * B.Half.X, 1.f), 0.f, 1.f);
		FTouchSlot& S = Slots.FindOrAdd(EditSel);
		if (B.Id == "EdSize" && EditSel != "Near") S.Scale = FMath::GridSnap(MinScale + T * (MaxScale - MinScale), 0.05f);
		if (B.Id == "EdAlpha") S.Alpha = FMath::GridSnap(MinAlpha + T * (1.f - MinAlpha), 0.05f);
	};

	if (Type == ETouchType::Began)
	{
		FFinger F;
		F.Start = F.Last = Loc;
		F.T0 = FPlatformTime::Seconds();
		// 1. the toolbar
		for (const FTouchButton& B : TouchButtons)
		{
			if (B.bEdit || B.bHeading || !B.Hit(Loc, 0.8f * U)) continue;
			if (B.bSlider)
			{
				if (B.Value < 0.f) return true;
				F.Kind = EFinger::EditSlider;
				F.Button = B.Id;
				Fingers.Add(Handle, F);
				Slide(B, Loc.X);
				return true;
			}
			PlanetAudio::Play2D(this, TEXT("Click"), 0.25f);
			if (B.Id == "EdSave") CloseLayoutEditor(true);
			else if (B.Id == "EdCancel") CloseLayoutEditor(false);
			else if (B.Id == "EdReset") { ResetTouchLayout(); EditSel = NAME_None; }
			else if (B.Id == "EdStick") bStickFixed = !bStickFixed;
			return true;
		}
		// 2. a control: pick it up (the one drawn on top first)
		for (int32 i = TouchButtons.Num() - 1; i >= 0; --i)
		{
			const FTouchButton& B = TouchButtons[i];
			if (!B.bEdit || !B.Hit(Loc, 1.2f * U)) continue;
			EditSel = B.Id;
			F.Kind = EFinger::EditDrag;
			F.Button = B.Id;
			F.Grab = B.Center - Loc;
			Fingers.Add(Handle, F);
			PlanetAudio::Play2D(this, TEXT("Click"), 0.2f, 1.1f);
			return true;
		}
		// 3. the card between its controls does nothing; anywhere else lets go of the selection
		if (!(EditCard.bIsValid && EditCard.IsInsideOrOn(Loc))) EditSel = NAME_None;
		return true;
	}

	FFinger* F = Fingers.Find(Handle);
	if (!F) return true;
	if (Type == ETouchType::Moved || Type == ETouchType::FirstMove || Type == ETouchType::Stationary || Type == ETouchType::ForceChanged)
	{
		if (FVector2D::Distance(Loc, F->Start) > 1.f * U) F->bMoved = true;
		if (F->Kind == EFinger::EditDrag && F->bMoved) SetSlotPos(F->Button, Loc + F->Grab);
		else if (F->Kind == EFinger::EditSlider)
		{
			for (const FTouchButton& B : TouchButtons) if (B.Id == F->Button) { Slide(B, Loc.X); break; }
		}
		F->Last = Loc;
		return true;
	}
	if (Type == ETouchType::Ended)
	{
		// it lands where the finger lifts
		if (F->Kind == EFinger::EditDrag && F->bMoved) SetSlotPos(F->Button, Loc + F->Grab);
		Fingers.Remove(Handle);
	}
	return true;
}
