// Touch screen controls (iPhone / iPad; on a Mac with -touchui, plus -faketouches to drive them with the mouse).
//
// Nothing here plays the game itself: every on-screen control turns into the same key / mouse / stick events a
// keyboard, mouse or gamepad would send, so all the existing bindings and key checks keep working unchanged.
//   - left side: a floating stick (Gamepad left stick -> walk, drive, turn the star map)
//   - right side: drag = mouse look, pinch = mouse wheel, a quick tap = left click (pick up / put down, shutter)
//   - round buttons for Space / E / Shift / Ctrl / F / right click, a row of pills along the top for the rest
//   - the skill bar slots are buttons too (keys 1-8, G)
//   - while the game shows a cursor (star map, clock panel, writing) a finger is the mouse pointer

#include "PlanetPlayerController.h"
#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetHUD.h"
#include "PlanetVehicle.h"
#include "PlanetInteract.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "RenderUtils.h"
#include "InputKeyEventArgs.h"
#include "InputActionValue.h"
#include "GameFramework/InputSettings.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/IInputInterface.h"
#include "Misc/CommandLine.h"

bool APlanetPlayerController::IsTouchUI()
{
#if PLATFORM_IOS || PLATFORM_ANDROID
	static const bool bOn = !FParse::Param(FCommandLine::Get(), TEXT("notouchui"));
#else
	static const bool bOn = FParse::Param(FCommandLine::Get(), TEXT("touchui"));
#endif
	return bOn;
}

bool APlanetPlayerController::GetPointer(const APlayerController* PC, float& X, float& Y)
{
	if (const APlanetPlayerController* P = Cast<APlanetPlayerController>(PC))
	{
		if (IsTouchUI())
		{
			bool bFinger = P->PointerFrames > 0;
			for (const TPair<uint32, FFinger>& F : P->Fingers) bFinger |= F.Value.Kind == EFinger::Pointer;
			if (bFinger)
			{
				X = P->PointerPos.X;
				Y = P->PointerPos.Y;
				return true;
			}
#if PLATFORM_IOS || PLATFORM_ANDROID
			return false;   // no mouse on a phone
#endif
		}
	}
	return PC && PC->GetMousePosition(X, Y);
}

void APlanetPlayerController::SendKey(const FKey& Key, EInputEvent Event)
{
	FViewport* VP = (GetLocalPlayer() && GetLocalPlayer()->ViewportClient) ? GetLocalPlayer()->ViewportClient->Viewport : nullptr;
	const FInputDeviceId Device = IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(GetPlatformUserId());
	InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.f : 1.f, -1, Device, false, VP));
}

void APlanetPlayerController::SendAxis(const FKey& Key, float Value)
{
	FViewport* VP = (GetLocalPlayer() && GetLocalPlayer()->ViewportClient) ? GetLocalPlayer()->ViewportClient->Viewport : nullptr;
	const FInputDeviceId Device = IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(GetPlatformUserId());
	InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Axis, Value, 1, Device, false, VP));
}

bool APlanetPlayerController::IsTouchButtonDown(int32 Index) const
{
	if (!TouchButtons.IsValidIndex(Index)) return false;
	for (const TPair<uint32, FFinger>& F : Fingers)
	{
		if (F.Value.Kind == EFinger::Button && F.Value.Button == TouchButtons[Index].Id) return true;
	}
	return false;
}

bool APlanetPlayerController::GetStick(FVector2D& OutOrigin, FVector2D& OutKnob, float& OutRadius) const
{
	OutRadius = StickRadius;
	for (const TPair<uint32, FFinger>& F : Fingers)
	{
		if (F.Value.Kind == EFinger::Stick)
		{
			OutOrigin = StickOrigin;
			OutKnob = StickKnob;
			return true;
		}
	}
	return false;
}

void APlanetPlayerController::LayoutTouch()
{
	TouchButtons.Reset();
	MoreCard = FBox2D(ForceInit);
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	if (VW <= 0 || VH <= 0) return;

	// Keep clear of the notch / Dynamic Island: the safe area comes in display pixels
	static int32 LastW = 0, LastH = 0;
	if (VW != LastW || VH != LastH)
	{
		LastW = VW; LastH = VH;
		FDisplayMetrics DM;
		FDisplayMetrics::RebuildDisplayMetrics(DM);
		const float DW = FMath::Max(1, DM.PrimaryDisplayWidth);
		SafeInsets = FVector2D(DM.TitleSafePaddingSize.X / DW * VW, DM.TitleSafePaddingSize.Z / DW * VW);
		UE_LOG(LogTemp, Log, TEXT("[TPTouch] viewport %dx%d display %dx%d safe pad %s -> insets %s"),
			VW, VH, DM.PrimaryDisplayWidth, DM.PrimaryDisplayHeight, *DM.TitleSafePaddingSize.ToString(), *SafeInsets.ToString());
	}

	const float W = VW, H = VH, U = H / 100.f;
	const float L = SafeInsets.X, R = W - SafeInsets.Y;
	StickRadius = 13.f * U;

	const APlanetCharacter* C = Cast<APlanetCharacter>(GetPawn());
	if (C && C->IsLoginOpen()) return;   // the login screen has the taps
	if (C && C->IsIntroPlaying()) return;   // the way in: a tap anywhere skips it
	auto Round = [&](FName Id, const FString& Label, const FKey& Key, float X, float Y, float Rad, bool bAccent = false)
	{
		FTouchButton B;
		B.Id = Id; B.Label = Label; B.Key = Key; B.Center = FVector2D(X, Y); B.Radius = Rad * U; B.bAccent = bAccent;
		TouchButtons.Add(B);
	};
	auto Pill = [&](FName Id, const FString& Label, const FKey& Key, float X, float Y, float HalfW, bool bAccent = false)
	{
		FTouchButton B;
		B.Id = Id; B.Label = Label; B.Key = Key; B.Center = FVector2D(X, Y); B.Half = FVector2D(HalfW * U, 3.0f * U); B.bAccent = bAccent;
		TouchButtons.Add(B);
	};

	// ---- Top right, left of the minimap: two big round buttons, 许愿 and 菜单 (返回 while something is open) ----
	const bool bMap = C && C->IsMapOpen();
	const bool bPanel = C && C->IsClockPanelOpen();
	const bool bBoard = C && C->GetBoard();
	const bool bPhoto = C && C->IsPhotoMode();
	const bool bGod = C && C->IsGodOpen();
	const bool bSettings = C && C->IsSettingsOpen();
	const bool bBusy = bMap || bPanel || bBoard || bPhoto || bGod || bSettings;
	if (bBusy) bMoreOpen = bQuitAsk = false;
	{
		// The minimap's left edge, as PlanetMiniMap.cpp lays it out on touch screens (panel 164 S wide, 14 S from the edge)
		const float HS = FMath::Max(0.8f, H / 900.f);
		const float MiniLeft = R - (164.f + 14.f) * HS;
		const float BR = 5.4f, BY = 2.2f * U + BR * U;
		const float X1 = MiniLeft - 2.2f * U - BR * U;          // next to the minimap: 菜单 / 返回
		const float X0 = X1 - 2.f * BR * U - 3.2f * U;          // then 许愿
		const bool bBack = bBusy || (C && C->IsInspecting());
		if (bBack) Round("Back", TEXT("返回"), EKeys::Escape, X1, BY, BR);
		else Round("More", bMoreOpen ? TEXT("收起") : TEXT("菜单"), FKey(), X1, BY, BR, bMoreOpen);
		TouchButtons.Last().bTop = true;
		// The wish box opens from anywhere (the map, the clock, a board, photo mode, the rocket...)
		if (!bGod)
		{
			Round("God", TEXT("许愿"), EKeys::Y, X0, BY, BR, true);
			TouchButtons.Last().bTop = true;
		}
	}

	// ---- 退出游戏 asks first: the screen dims, a small card with 取消 and 退出 ----
	MoreCard = FBox2D(ForceInit);
	if (bQuitAsk)
	{
		bMoreOpen = false;
		const float CardW = 64.f * U, CardH = 36.f * U;
		const FVector2D Ctr(W * 0.5f, H * 0.5f);
		MoreCard = FBox2D(Ctr - FVector2D(CardW, CardH) * 0.5f, Ctr + FVector2D(CardW, CardH) * 0.5f);
		FTouchButton Title;
		Title.Id = "QuitTitle"; Title.Label = TEXT("退出游戏？"); Title.Center = FVector2D(Ctr.X, Ctr.Y - 11.f * U); Title.bHeading = true;
		TouchButtons.Add(Title);
		FTouchButton Note;
		Note.Id = "QuitNote"; Note.Label = TEXT("星球、备忘录、照片和设置都已经存好了"); Note.Center = FVector2D(Ctr.X, Ctr.Y - 3.5f * U); Note.bHeading = true;
		TouchButtons.Add(Note);
		for (int32 i = 0; i < 2; ++i)
		{
			FTouchButton B;
			B.Id = i == 0 ? FName("QuitNo") : FName("QuitYes");
			B.Label = i == 0 ? TEXT("取消") : TEXT("退出");
			B.Center = FVector2D(Ctr.X + (i == 0 ? -15.f : 15.f) * U, Ctr.Y + 9.f * U);
			B.Half = FVector2D(13.f * U, 5.f * U);
			B.bMenu = true;
			TouchButtons.Add(B);
		}
		return;
	}

	// ---- The menu: the screen dims, one card in the middle, big icon tiles in four named groups ----
	if (bMoreOpen)
	{
		struct FItem { FName Id; const TCHAR* Label; FKey Key; };
		struct FGroup { const TCHAR* Name; TArray<FItem> Items; };
		const bool bMuted = PlanetAudio::IsMuted(this);
		const FGroup Groups[] = {
			{ TEXT("常用"), { { "Map", TEXT("地图"), EKeys::M }, { "View", TEXT("视角"), EKeys::V }, { "Clock", TEXT("时钟"), EKeys::Tab },
				{ "Style", TEXT("画风"), EKeys::P }, { "Inspect", TEXT("观察"), EKeys::X }, { "Time", TEXT("按住快进"), EKeys::T } } },
			{ TEXT("去哪儿"), { { "Home", TEXT("回家"), EKeys::H }, { "Boat", TEXT("码头"), EKeys::B }, { "Plane", TEXT("飞机"), EKeys::J },
				{ "Sky", TEXT("空中平台"), EKeys::K }, { "Rocket", TEXT("火箭站"), EKeys::L } } },
			{ TEXT("其他"), { { "Page", TEXT("生活技能"), EKeys::G }, { "Open", TEXT("打开/合上"), EKeys::Z },
				{ "MiniIn", TEXT("小地图 +"), EKeys::Equals }, { "MiniOut", TEXT("小地图 −"), EKeys::Hyphen } } },
			{ TEXT("我"), { { "Sound", bMuted ? TEXT("开声音") : TEXT("关声音"), EKeys::N }, { "Settings", TEXT("用户设置"), EKeys::O },
				{ "User", TEXT("换人"), EKeys::U }, { "Quit", TEXT("退出游戏"), FKey() } } },
		};
		const int32 Cols = 6;
		const float TileW = 15.f, TileH = 11.f, Gap = 1.2f, Pad = 3.f, HeadH = 4.2f, RowGap = 1.2f;
		const float CardW = (2.f * Pad + Cols * TileW + (Cols - 1) * Gap) * U;
		const float CardH = (2.f * Pad + UE_ARRAY_COUNT(Groups) * (HeadH + TileH) + (UE_ARRAY_COUNT(Groups) - 1) * RowGap) * U;
		const float Left = W * 0.5f - CardW * 0.5f, TopY = FMath::Max(H * 0.5f - CardH * 0.5f + 3.f * U, 15.f * U);
		MoreCard = FBox2D(FVector2D(Left, TopY), FVector2D(Left + CardW, TopY + CardH));
		float Y = TopY + Pad * U;
		for (int32 g = 0; g < UE_ARRAY_COUNT(Groups); ++g)
		{
			FTouchButton Head;
			Head.Id = FName(*FString::Printf(TEXT("MoreHead%d"), g));
			Head.Label = Groups[g].Name;
			Head.Center = FVector2D(Left + (Pad + 0.4f) * U, Y + HeadH * 0.45f * U);
			Head.bHeading = true;
			TouchButtons.Add(Head);
			Y += HeadH * U;
			for (int32 i = 0; i < Groups[g].Items.Num(); ++i)
			{
				const FItem& It = Groups[g].Items[i];
				FTouchButton B;
				B.Id = It.Id; B.Label = It.Label; B.Key = It.Key;
				B.Center = FVector2D(Left + (Pad + TileW * 0.5f + i * (TileW + Gap)) * U, Y + TileH * 0.5f * U);
				B.Half = FVector2D(TileW * 0.5f * U, TileH * 0.5f * U);
				B.bMenu = true;
				B.bAccent = It.Id == "Settings";
				TouchButtons.Add(B);
			}
			Y += (TileH + RowGap) * U;
		}
		return;   // nothing else while the menu is up
	}

	// ---- Right hand cluster ----
	const float RX = R - 2.f * U;
	if (bMap || bPanel)
	{
		Round("Prev", TEXT("上一个"), EKeys::Up, RX - 30.f * U, H - 33.f * U, 7.f);
		Round("Next", TEXT("下一个"), EKeys::Down, RX - 30.f * U, H - 14.f * U, 7.f);
		Round("Enter", bMap ? TEXT("传送") : TEXT("确定"), EKeys::Enter, RX - 12.f * U, H - 22.f * U, 9.f, true);
		return;
	}
	if (bBoard)
	{
		if (C->GetBoard()->IsTyped()) return;   // typing: the text box has the keys, "返回" / 写完 end it
		const TCHAR* Pens[] = { TEXT("笔 1"), TEXT("笔 2"), TEXT("笔 3"), TEXT("笔 4") };
		const FKey PenKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
		for (int32 i = 0; i < 4; ++i) Pill(FName(*FString::Printf(TEXT("Pen%d"), i)), Pens[i], PenKeys[i], RX - 8.f * U, (24.f + i * 9.f) * U, 6.f);
		Round("Erase", TEXT("按住擦"), EKeys::RightMouseButton, RX - 10.f * U, H - 26.f * U, 7.5f);
		Round("Clear", TEXT("清空"), EKeys::C, RX - 27.f * U, H - 13.f * U, 6.f);
		return;
	}
	if (bPhoto)
	{
		Round("Shutter", TEXT("拍照"), EKeys::Enter, RX - 12.f * U, H * 0.5f, 9.f, true);
		return;
	}

	const APlanetVehicle* V = C ? C->GetDrivenVehicle() : nullptr;

	// ---- Nearby: what is in reach and what you can do with it, without aiming ----
	if (C && !V)
	{
		const bool bSeated = C->IsSeated();
		const float X0 = W * 0.63f;
		const float RowH = 8.4f * U;
		float Y = H * 0.36f;
		int32 Row = 0;
		auto Name = [&](const FString& Text)
		{
			FTouchButton B;
			B.Id = FName(*FString::Printf(TEXT("Name%d"), Row)); B.Label = Text; B.bLabel = true;
			B.Center = FVector2D(X0 - 1.6f * U, Y);
			TouchButtons.Add(B);
		};
		float X = X0;
		auto Chip = [&](const TCHAR* Id, const FString& Label, const FKey& Key, APlanetInteractable* Target, bool bPin, bool bPrimary)
		{
			if (Label.IsEmpty()) return;
			const float Half = 1.1f * Label.Len() + 2.2f;
			FTouchButton B;
			B.Id = FName(*FString::Printf(TEXT("%s%d"), Id, Row)); B.Label = Label; B.Key = Key;
			B.Center = FVector2D(X + Half * U, Y); B.Half = FVector2D(Half * U, 3.2f * U);
			B.bChip = true; B.bAccent = bPrimary; B.bPin = bPin; B.Target = Target;
			TouchButtons.Add(B);
			X += (2.f * Half + 1.2f) * U;
		};
		auto NextRow = [&]() { Y += RowH; X = X0; ++Row; };

		if (APlanetProp* Look = C->GetInspected())
		{
			Name(Look->DisplayName);
			Chip(TEXT("Done"), TEXT("看完了"), EKeys::X, nullptr, false, true);
			if (C->IsInspectingInHand())
			{
				Chip(TEXT("Use"), Look->GetUsePrompt(C), EKeys::E, nullptr, false, false);
				Chip(TEXT("Open"), Look->GetOpenPrompt(), EKeys::Z, Look, true, false);
				Chip(TEXT("Drop"), TEXT("放下"), EKeys::LeftMouseButton, nullptr, false, false);
			}
			NextRow();
		}
		else if (APlanetProp* Held = C->GetHeld())
		{
			Name(Held->DisplayName);
			Chip(TEXT("Use"), Held->GetUsePrompt(C), EKeys::E, nullptr, false, true);
			Chip(TEXT("Drop"), TEXT("放下"), EKeys::LeftMouseButton, nullptr, false, false);
			Chip(TEXT("Throw"), TEXT("扔"), EKeys::RightMouseButton, nullptr, false, false);
			Chip(TEXT("Look"), TEXT("观察"), EKeys::X, nullptr, false, false);
			Chip(TEXT("Open"), Held->GetOpenPrompt(), EKeys::Z, Held, true, false);
			NextRow();
		}
		else
		{
			TArray<APlanetInteractable*> Near;
			C->GatherNearby(Near, 3);
			for (APlanetInteractable* I : Near)
			{
				APlanetProp* P = Cast<APlanetProp>(I);
				Name(I->DisplayName);
				Chip(TEXT("Use"), I->GetUsePrompt(C), EKeys::E, I, true, true);
				// seated: only what you can do from the seat (no picking up or looking closely)
				if (P && P->CanCarry() && !bSeated) Chip(TEXT("Grab"), TEXT("拿起"), EKeys::LeftMouseButton, I, true, I->GetUsePrompt(C).IsEmpty());
				if (P) Chip(TEXT("Open"), P->GetOpenPrompt(), EKeys::Z, I, true, false);
				if (P && !bSeated) Chip(TEXT("Look"), TEXT("观察"), EKeys::X, I, true, false);
				NextRow();
			}
			if (const APlanetVehicle* Car = bSeated ? nullptr : C->GetEnterableVehicle())
			{
				Name(Car->GetDisplayName());
				Chip(TEXT("Drive"), Car->GetEnterVerb(), EKeys::E, nullptr, true, true);
				NextRow();
			}
		}
	}

	FString JumpLabel = TEXT("跳"), UseLabel = TEXT("用"), DashLabel = TEXT("冲");
	if (V)
	{
		JumpLabel = V->GetJumpLabel();
		UseLabel = V->GetExitVerb();
		DashLabel = V->GetBoostLabel();
	}
	else if (C && C->IsSeated()) JumpLabel = TEXT("起身");
	Round("Jump", JumpLabel, EKeys::SpaceBar, RX - 13.f * U, H - 17.f * U, 10.f, true);
	if (V) Round("Use", UseLabel, EKeys::E, RX - 33.f * U, H - 10.f * U, 7.f);   // on foot the "nearby" list has the actions
	Round("Dash", DashLabel, EKeys::LeftShift, RX - 11.f * U, H - 40.f * U, 6.5f);
	const TCHAR* VDown = V ? V->GetDownLabel() : nullptr;
	const bool bDown = VDown || (C && !V && (C->IsFlyingMode() || C->bJetting || C->GlideBlend > 0.3f));
	if (bDown) Round("Down", VDown ? VDown : TEXT("降"), EKeys::LeftControl, RX - 29.f * U, H - 30.f * U, 6.5f);
	if (!V)
	{
		Round("Fly", C && C->IsFlyingMode() ? TEXT("落地") : TEXT("飞"), EKeys::F, RX - 47.f * U, H - 21.f * U, 5.5f);
	}
}

void APlanetPlayerController::TouchLook(const FVector2D& Delta)
{
	// Like the mouse: a drag the width of the screen turns the view about 180 deg
	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	if (VW <= 0) return;
	const UInputSettings* IS = GetDefault<UInputSettings>();
	const float Scale = IS && IS->bEnableLegacyInputScales ? 2.5f : 1.f;
	const float K = 190.f / VW / Scale;
	// Straight into the character's look handler with the value the mouse mapping would produce
	// (the mapping negates the mouse's upward Y, so a finger moving down gives +Y here). Simulated
	// MouseX/MouseY events don't work for this: UPlayerInput smooths mouse axes by their sample
	// rate, and with no real mouse on a phone the synthetic deltas are smoothed away to nothing.
	const FVector2D Value(Delta.X * K, Delta.Y * K);
	if (APlanetCharacter* C = Cast<APlanetCharacter>(GetPawn()))
	{
		C->Look(FInputActionValue(Value));
	}
	else
	{
		AddYawInput(Value.X);
		AddPitchInput(Value.Y);
	}
}

bool APlanetPlayerController::InputTouch(const FInputDeviceId DeviceId, uint32 Handle, ETouchType::Type Type, const FVector2D& Loc,
	float Force, uint32 TouchpadIndex, const uint64 Timestamp)
{
	if (!IsTouchUI()) return Super::InputTouch(DeviceId, Handle, Type, Loc, Force, TouchpadIndex, Timestamp);

	int32 VW = 0, VH = 0;
	GetViewportSize(VW, VH);
	const float U = FMath::Max(1, VH) / 100.f;
	const APlanetCharacter* C = Cast<APlanetCharacter>(GetPawn());

	if (Type == ETouchType::Began)
	{
		FFinger F;
		F.Start = F.Last = Loc;
		F.T0 = FPlatformTime::Seconds();

		// 0. the way in: a tap skips it
		if (APlanetCharacter* Me = Cast<APlanetCharacter>(GetPawn()); Me && Me->IsIntroPlaying())
		{
			Me->SkipIntro();
			return true;
		}
		// 1. a button (the most recently added wins where they overlap)
		for (int32 i = TouchButtons.Num() - 1; i >= 0; --i)
		{
			const FTouchButton& B = TouchButtons[i];
			if (!B.Hit(Loc, 1.2f * U)) continue;
			if (B.Id == "More")
			{
				bMoreOpen = !bMoreOpen;
				bQuitAsk = false;
				return true;
			}
			if (B.Id == "Quit" || B.Id == "QuitNo")
			{
				bMoreOpen = false;
				bQuitAsk = B.Id == "Quit";
				PlanetAudio::Play2D(this, TEXT("Click"), 0.25f);
				return true;
			}
			if (B.Id == "QuitYes")
			{
				bQuitAsk = false;
				PlanetAudio::Play2D(this, TEXT("Click"), 0.25f);
				if (APlanetCharacter* Me = Cast<APlanetCharacter>(GetPawn())) Me->ExitGame();
				return true;
			}
			// The key goes with the finger: the layout may change while it is held
			F.Kind = EFinger::Button;
			F.Button = B.Id;
			F.Key = B.Key;
			Fingers.Add(Handle, F);
			if (B.bPin)
			{
				if (APlanetCharacter* PC = Cast<APlanetCharacter>(GetPawn())) PC->PinFocus(B.Target.Get());
			}
			if (F.Key.IsValid()) SendKey(F.Key, IE_Pressed);
			if (F.Key != EKeys::SpaceBar) PlanetAudio::Play2D(this, TEXT("Click"), 0.25f);
			return true;
		}
		// The menu is up: a tap on the card between its tiles does nothing, a tap anywhere else closes it (and goes no further)
		if (bMoreOpen || bQuitAsk)
		{
			if (!(MoreCard.bIsValid && MoreCard.IsInsideOrOn(Loc))) bMoreOpen = bQuitAsk = false;
			return true;
		}
		// 2. a slot of the skill bar: keys 1-8, the page tabs = G; the minimap = M (opens the big map)
		int32 Slot = INDEX_NONE;
		const APlanetHUD* HUD = Cast<APlanetHUD>(GetHUD());
		if (HUD && HUD->BarHit(Loc, Slot))
		{
			static const FKey SlotKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::G, EKeys::M };
			if (Slot >= 0 && Slot < UE_ARRAY_COUNT(SlotKeys))
			{
				SendKey(SlotKeys[Slot], IE_Pressed);
				SendKey(SlotKeys[Slot], IE_Released);
				PlanetAudio::Play2D(this, TEXT("Click"), 0.25f, 1.15f);
			}
			return true;
		}
		bMoreOpen = false;

		const bool bCursor = bShowMouseCursor;
		const bool bMap = C && C->IsMapOpen();
		const bool bStickZone = Loc.X < SafeInsets.X + VW * 0.4f && Loc.Y > VH * 0.3f;
		bool bStickBusy = false;
		for (const TPair<uint32, FFinger>& O : Fingers) bStickBusy |= O.Value.Kind == EFinger::Stick;
		if (bStickZone && !bStickBusy && (!bCursor || bMap))
		{
			F.Kind = EFinger::Stick;
			StickOrigin = StickKnob = Loc;
		}
		else if (bCursor)
		{
			bool bPointerBusy = false;
			for (const TPair<uint32, FFinger>& O : Fingers) bPointerBusy |= O.Value.Kind == EFinger::Pointer;
			if (bPointerBusy) return true;
			F.Kind = EFinger::Pointer;
			PointerPos = Loc;
			PointerFrames = 0;
			SendKey(EKeys::LeftMouseButton, IE_Pressed);
		}
		else
		{
			F.Kind = EFinger::Look;
		}
		Fingers.Add(Handle, F);
		return true;
	}

	FFinger* F = Fingers.Find(Handle);
	if (!F) return true;

	if (Type == ETouchType::Moved || Type == ETouchType::FirstMove || Type == ETouchType::Stationary || Type == ETouchType::ForceChanged)
	{
		const FVector2D Delta = Loc - F->Last;
		if (FVector2D::Distance(Loc, F->Start) > 2.f * U) F->bMoved = true;
		switch (F->Kind)
		{
		case EFinger::Stick:
		{
			FVector2D D = Loc - StickOrigin;
			if (D.Size() > StickRadius) D = D.GetSafeNormal() * StickRadius;
			StickKnob = StickOrigin + D;
			break;
		}
		case EFinger::Pointer:
			PointerPos = Loc;
			break;
		case EFinger::Look:
		{
			// Two fingers on the view: pinch = zoom (one wheel notch per 12 % change), no turning
			const FFinger* Other = nullptr;
			for (const TPair<uint32, FFinger>& O : Fingers)
			{
				if (O.Key != Handle && O.Value.Kind == EFinger::Look) { Other = &O.Value; break; }
			}
			if (Other)
			{
				const float Dist = FVector2D::Distance(Loc, Other->Last);
				if (PinchDist <= 0.f) PinchDist = Dist;
				const float Ratio = Dist / FMath::Max(PinchDist, 1.f);
				if (Ratio > 1.12f || Ratio < 0.89f)
				{
					SendAxis(EKeys::MouseWheelAxis, Ratio > 1.f ? 1.f : -1.f);
					PinchDist = Dist;
				}
				F->bMoved = true;
			}
			else if (!Delta.IsNearlyZero())
			{
				TouchLook(Delta);
			}
			break;
		}
		default:
			break;
		}
		F->Last = Loc;
		return true;
	}

	if (Type == ETouchType::Ended)
	{
		switch (F->Kind)
		{
		case EFinger::Button:
			if (F->Key.IsValid()) SendKey(F->Key, IE_Released);
			// one-shot entries of the "more" list close it (holding "fast forward" keeps it open until let go)
			if (F->Button != "MiniIn" && F->Button != "MiniOut") bMoreOpen = false;
			break;
		case EFinger::Stick:
			StickKnob = StickOrigin;
			// The stick takes the lower left wherever it's touched: a quick tap there without moving can still be a tap on a board
			if (!F->bMoved && FPlatformTime::Seconds() - F->T0 < 0.35)
			{
				if (APlanetCharacter* Me = Cast<APlanetCharacter>(GetPawn()))
				{
					if (Me->ClickBoardAt(Loc.X, Loc.Y)) PlanetAudio::Play2D(this, TEXT("Click"), 0.25f);
				}
			}
			break;
		case EFinger::Pointer:
			PointerPos = Loc;
			PointerFrames = 3;
			SendKey(EKeys::LeftMouseButton, IE_Released);
			break;
		case EFinger::Look:
			// Picking up and putting down are buttons of the "nearby" list; a quick tap on a board starts writing on it
			PinchDist = 0.f;
			if (!F->bMoved && FPlatformTime::Seconds() - F->T0 < 0.35)
			{
				if (APlanetCharacter* Me = Cast<APlanetCharacter>(GetPawn()))
				{
					if (Me->ClickBoardAt(Loc.X, Loc.Y)) PlanetAudio::Play2D(this, TEXT("Click"), 0.25f);
				}
			}
			break;
		}
		Fingers.Remove(Handle);
		return true;
	}
	return true;
}

void APlanetPlayerController::PlayerTick(float DeltaTime)
{
	if (IsTouchUI())
	{
#if PLATFORM_IOS || PLATFORM_ANDROID
		// Development builds draw renderer warnings in red over the HUD; keep the phone screen clean
		GAreScreenMessagesEnabled = false;
#endif
		LayoutTouch();

		// The stick, every frame like a real gamepad
		bool bStick = false;
		for (const TPair<uint32, FFinger>& F : Fingers) bStick |= F.Value.Kind == EFinger::Stick;
		if (bStick || bStickSent)
		{
			const FVector2D D = bStick ? (StickKnob - StickOrigin) / FMath::Max(StickRadius, 1.f) : FVector2D::ZeroVector;
			// a small dead zone, then full range
			const float Len = D.Size();
			const FVector2D Out = Len < 0.12f ? FVector2D::ZeroVector : D.GetSafeNormal() * FMath::Min(1.f, (Len - 0.12f) / 0.88f);
			SendAxis(EKeys::Gamepad_LeftX, Out.X);
			SendAxis(EKeys::Gamepad_LeftY, -Out.Y);
			bStickSent = bStick;
		}
		if (PointerFrames > 0) --PointerFrames;
	}
	Super::PlayerTick(DeltaTime);
}

// ---------------------------------------------------------------- HUD

// ---- Touch controls: frosted glass, vector icons ----------------------------------------------------

namespace TouchArt
{
	// sRGB in, the canvas's linear colour out
	static FLinearColor Col(uint8 R, uint8 G, uint8 B, float A)
	{
		FLinearColor L = FLinearColor(FColor(R, G, B));
		L.A = A;
		return L;
	}

	// An outline point with its outward normal, so a shape can be grown, shrunk or feathered exactly
	struct FTouchEdge { FVector2D P, N; };

	// Rounded rectangle (a circle when HalfW == HalfH == Corner), counter-clockwise from the right
	static void RoundRect(const FVector2D& C, float HalfW, float HalfH, float Corner, TArray<FTouchEdge>& Out)
	{
		Out.Reset();
		Corner = FMath::Min(Corner, FMath::Min(HalfW, HalfH));
		const int32 Seg = FMath::Clamp(FMath::RoundToInt(Corner * 0.6f), 8, 24);
		const FVector2D Centres[4] = {
			FVector2D(C.X + HalfW - Corner, C.Y + HalfH - Corner), FVector2D(C.X - HalfW + Corner, C.Y + HalfH - Corner),
			FVector2D(C.X - HalfW + Corner, C.Y - HalfH + Corner), FVector2D(C.X + HalfW - Corner, C.Y - HalfH + Corner) };
		for (int32 q = 0; q < 4; ++q)
		{
			for (int32 i = 0; i <= Seg; ++i)
			{
				const float A = (q * 0.5f + 0.5f * i / Seg) * PI;
				const FVector2D N(FMath::Cos(A), FMath::Sin(A));
				Out.Add({ Centres[q] + N * Corner, N });
			}
		}
	}

	struct FPainter
	{
		UCanvas* Canvas;
		TArray<FCanvasUVTri> Tris;

		void Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC)
		{
			FCanvasUVTri T;
			T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C;
			T.V0_Color = CA; T.V1_Color = CB; T.V2_Color = CC;
			Tris.Add(T);
		}
		void Flush()
		{
			if (Tris.Num() == 0) return;
			FCanvasTriangleItem Item(Tris, GWhiteTexture);
			Item.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Item);
			Tris.Reset();
		}
		// Fill with a vertical gradient (Top -> Bottom) and a feathered 1 px edge
		void Fill(const TArray<FTouchEdge>& E, const FVector2D& C, float HalfH, const FLinearColor& Top, const FLinearColor& Bottom, float Grow = 0.f)
		{
			auto At = [&](float Y) { return FMath::Lerp(Top, Bottom, FMath::Clamp((Y - (C.Y - HalfH)) / FMath::Max(2.f * HalfH, 1.f), 0.f, 1.f)); };
			const FLinearColor Mid = At(C.Y);
			for (int32 i = 0; i < E.Num(); ++i)
			{
				const FTouchEdge& A = E[i]; const FTouchEdge& B = E[(i + 1) % E.Num()];
				const FVector2D PA = A.P + A.N * Grow, PB = B.P + B.N * Grow;
				Tri(C, PA, PB, Mid, At(PA.Y), At(PB.Y));
				// feather: 1 px fade to transparent
				FLinearColor CA = At(PA.Y), CB = At(PB.Y), ZA = CA, ZB = CB; ZA.A = 0.f; ZB.A = 0.f;
				const FVector2D QA = PA + A.N * 1.2f, QB = PB + B.N * 1.2f;
				Tri(PA, QA, QB, CA, ZA, ZB);
				Tri(PA, QB, PB, CA, ZB, CB);
			}
		}
		// A band between two offsets of the outline, colour In -> Out across it
		void Band(const TArray<FTouchEdge>& E, float D0, float D1, const FLinearColor& In, const FLinearColor& Out, float MinY = -1e9f, float MaxY = 1e9f)
		{
			for (int32 i = 0; i < E.Num(); ++i)
			{
				const FTouchEdge& A = E[i]; const FTouchEdge& B = E[(i + 1) % E.Num()];
				if (A.P.Y < MinY || A.P.Y > MaxY || B.P.Y < MinY || B.P.Y > MaxY) continue;
				const FVector2D A0 = A.P + A.N * D0, A1 = A.P + A.N * D1, B0 = B.P + B.N * D0, B1 = B.P + B.N * D1;
				Tri(A0, A1, B1, In, Out, Out);
				Tri(A0, B1, B0, In, Out, In);
			}
		}
		// A hairline: solid core with soft sides
		void Stroke(const TArray<FTouchEdge>& E, float Width, const FLinearColor& Color, float MinY = -1e9f, float MaxY = 1e9f)
		{
			FLinearColor Z = Color; Z.A = 0.f;
			const float H = Width * 0.5f;
			Band(E, -H, H * 0.f, Color, Color, MinY, MaxY);
			Band(E, 0.f, H, Color, Color, MinY, MaxY);
			Band(E, H, H + 1.f, Color, Z, MinY, MaxY);
			Band(E, -H, -H - 1.f, Color, Z, MinY, MaxY);
		}
		// Soft drop shadow under a shape
		void Shadow(const TArray<FTouchEdge>& E, const FVector2D& Offset, float Blur, float Alpha)
		{
			TArray<FTouchEdge> Moved = E;
			for (FTouchEdge& M : Moved) M.P += Offset;
			const FLinearColor In(0.f, 0.f, 0.f, Alpha), Out(0.f, 0.f, 0.f, 0.f);
			Band(Moved, -Blur * 0.5f, Blur, In, Out);
		}
		// A round-capped thick polyline (icons)
		void Line(const TArray<FVector2D>& P, float W, const FLinearColor& Color)
		{
			const float H = W * 0.5f;
			for (int32 i = 0; i + 1 < P.Num(); ++i)
			{
				const FVector2D D = (P[i + 1] - P[i]).GetSafeNormal();
				const FVector2D N(-D.Y, D.X);
				Tri(P[i] + N * H, P[i + 1] + N * H, P[i + 1] - N * H, Color, Color, Color);
				Tri(P[i] + N * H, P[i + 1] - N * H, P[i] - N * H, Color, Color, Color);
			}
			for (const FVector2D& Q : P) Dot(Q, H, Color, 10);
		}
		void Dot(const FVector2D& C, float R, const FLinearColor& Color, int32 N = 20)
		{
			for (int32 i = 0; i < N; ++i)
			{
				const float A0 = 2.f * PI * i / N, A1 = 2.f * PI * (i + 1) / N;
				Tri(C, C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * R, C + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * R, Color, Color, Color);
			}
		}
		void Arc(const FVector2D& C, float R, float A0, float A1, float W, const FLinearColor& Color)
		{
			TArray<FVector2D> P;
			const int32 N = 16;
			for (int32 i = 0; i <= N; ++i)
			{
				const float A = FMath::Lerp(A0, A1, float(i) / N);
				P.Add(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
			}
			Line(P, W, Color);
		}
	};

	// Vector icons in a box of half-size S around C; false if the button has no icon (label only)
	static bool Icon(FPainter& P, FName Id, const FString& Label, const FVector2D& C, float S, const FLinearColor& Col)
	{
		const float W = FMath::Max(2.f, S * 0.2f);
		auto V = [&](float X, float Y) { return C + FVector2D(X, Y) * S; };
		auto Chevron = [&](float Y, bool bUp) { const float D = bUp ? 1.f : -1.f; P.Line({ V(-0.62f, Y + 0.34f * D), V(0.f, Y - 0.3f * D), V(0.62f, Y + 0.34f * D) }, W, Col); };
		if (Id == "Jump")
		{
			if (Label == TEXT("手刹") || Label == TEXT("熄火"))
			{
				P.Arc(C, S * 0.72f, PI * 0.72f, PI * 2.28f, W, Col);   // a stop ring
				P.Line({ V(0.f, -0.95f), V(0.f, -0.15f) }, W, Col);
				return true;
			}
			if (Label == TEXT("起身")) { Chevron(0.05f, true); P.Line({ V(-0.62f, 0.62f), V(0.62f, 0.62f) }, W, Col); return true; }
			Chevron(-0.28f, true); Chevron(0.32f, true);           // jump / climb
			return true;
		}
		if (Id == "Down") { Chevron(-0.28f, false); Chevron(0.32f, false); return true; }
		if (Id == "Dash")
		{
			P.Line({ V(-0.7f, -0.62f), V(-0.08f, 0.f), V(-0.7f, 0.62f) }, W, Col);
			P.Line({ V(0.f, -0.62f), V(0.62f, 0.f), V(0.f, 0.62f) }, W, Col);
			return true;
		}
		if (Id == "Fly")
		{
			if (Label == TEXT("落地")) { Chevron(-0.05f, false); P.Line({ V(-0.7f, 0.62f), V(0.7f, 0.62f) }, W, Col); return true; }
			// a bird in flight: two wings, an M
			P.Line({ V(-0.95f, 0.05f), V(-0.68f, -0.32f), V(-0.4f, -0.38f), V(-0.16f, -0.12f), V(0.f, 0.2f) }, W, Col);
			P.Line({ V(0.f, 0.2f), V(0.16f, -0.12f), V(0.4f, -0.38f), V(0.68f, -0.32f), V(0.95f, 0.05f) }, W, Col);
			return true;
		}
		if (Id == "Use")
		{
			if (Label.StartsWith(TEXT("下")))
			{
				// out of the door: a bracket and an arrow leaving it
				P.Line({ V(-0.05f, -0.72f), V(-0.72f, -0.72f), V(-0.72f, 0.72f), V(-0.05f, 0.72f) }, W, Col);
				P.Line({ V(-0.25f, 0.f), V(0.78f, 0.f) }, W, Col);
				P.Line({ V(0.42f, -0.36f), V(0.78f, 0.f), V(0.42f, 0.36f) }, W, Col);
				return true;
			}
			// a hand reaching: an open ring around a dot
			P.Arc(C, S * 0.72f, 0.f, 2.f * PI, W, Col);
			P.Dot(C, S * 0.24f, Col);
			return true;
		}
		if (Id == "Throw")
		{
			P.Arc(V(0.f, 0.6f), S * 0.85f, PI * 1.05f, PI * 1.85f, W, Col);
			const FVector2D Tip = V(0.f, 0.6f) + FVector2D(FMath::Cos(PI * 1.85f), FMath::Sin(PI * 1.85f)) * S * 0.85f;
			P.Line({ Tip + FVector2D(-0.42f, -0.12f) * S, Tip, Tip + FVector2D(-0.02f, 0.42f) * S }, W, Col);
			return true;
		}
		if (Id == "Prev") { Chevron(0.f, true); return true; }
		if (Id == "Next") { Chevron(0.f, false); return true; }
		if (Id == "Enter") { P.Line({ V(-0.62f, 0.02f), V(-0.15f, 0.48f), V(0.66f, -0.45f) }, W, Col); return true; }
		if (Id == "Shutter") { P.Arc(C, S * 0.7f, 0.f, 2.f * PI, W, Col); P.Dot(C, S * 0.42f, Col); return true; }
		// ---- The round buttons of the top right ----
		if (Id == "More")
		{
			if (Label == TEXT("收起")) { P.Line({ V(-0.6f, -0.6f), V(0.6f, 0.6f) }, W, Col); P.Line({ V(-0.6f, 0.6f), V(0.6f, -0.6f) }, W, Col); return true; }
			for (int32 i = -1; i <= 1; ++i) P.Line({ V(-0.72f, i * 0.48f), V(0.72f, i * 0.48f) }, W, Col);
			return true;
		}
		if (Id == "Back")
		{
			P.Line({ V(0.75f, 0.f), V(-0.7f, 0.f) }, W, Col);
			P.Line({ V(-0.18f, -0.52f), V(-0.7f, 0.f), V(-0.18f, 0.52f) }, W, Col);
			return true;
		}
		if (Id == "God")
		{
			// a four-pointed sparkle and a small one
			auto Star = [&](const FVector2D& O, float R, float Inner)
			{
				for (int32 k = 0; k < 4; ++k)
				{
					const float A = k * HALF_PI - HALF_PI;
					const FVector2D Tip = O + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
					const FVector2D L0 = O + FVector2D(FMath::Cos(A - PI * 0.25f), FMath::Sin(A - PI * 0.25f)) * Inner;
					const FVector2D L1 = O + FVector2D(FMath::Cos(A + PI * 0.25f), FMath::Sin(A + PI * 0.25f)) * Inner;
					P.Tri(O, L0, Tip, Col, Col, Col);
					P.Tri(O, Tip, L1, Col, Col, Col);
				}
			};
			Star(V(-0.12f, 0.1f), S * 0.85f, S * 0.2f);
			Star(V(0.62f, -0.58f), S * 0.36f, S * 0.09f);
			return true;
		}
		// ---- The tiles of the menu ----
		if (Id == "Map")
		{
			P.Line({ V(-0.9f, -0.62f), V(-0.3f, -0.82f), V(0.3f, -0.62f), V(0.9f, -0.82f), V(0.9f, 0.62f), V(0.3f, 0.82f), V(-0.3f, 0.62f), V(-0.9f, 0.82f), V(-0.9f, -0.62f) }, W, Col);
			P.Line({ V(-0.3f, -0.82f), V(-0.3f, 0.62f) }, W, Col);
			P.Line({ V(0.3f, -0.62f), V(0.3f, 0.82f) }, W, Col);
			return true;
		}
		if (Id == "View")
		{
			// a camera
			P.Line({ V(-0.88f, -0.42f), V(-0.36f, -0.42f), V(-0.2f, -0.7f), V(0.2f, -0.7f), V(0.36f, -0.42f), V(0.88f, -0.42f), V(0.88f, 0.7f), V(-0.88f, 0.7f), V(-0.88f, -0.42f) }, W, Col);
			P.Arc(V(0.f, 0.12f), S * 0.34f, 0.f, 2.f * PI, W, Col);
			return true;
		}
		if (Id == "Clock")
		{
			P.Arc(C, S * 0.82f, 0.f, 2.f * PI, W, Col);
			P.Line({ V(0.f, -0.5f), V(0.f, 0.f), V(0.38f, 0.2f) }, W, Col);
			return true;
		}
		if (Id == "Style")
		{
			// a paint brush and its stroke
			P.Line({ V(0.78f, -0.8f), V(0.08f, -0.1f) }, W, Col);
			P.Line({ V(-0.06f, 0.04f), V(-0.42f, 0.4f) }, W * 2.4f, Col);
			P.Line({ V(-0.42f, 0.4f), V(-0.72f, 0.74f) }, W * 1.2f, Col);
			return true;
		}
		if (Id == "Inspect")
		{
			// an eye
			const float A = 0.6435f;   // asin(0.6): the lids meet at x = +-0.8
			P.Arc(V(0.f, 0.6f), S, PI + A, 2.f * PI - A, W, Col);
			P.Arc(V(0.f, -0.6f), S, A, PI - A, W, Col);
			P.Dot(C, S * 0.24f, Col);
			return true;
		}
		if (Id == "Time")
		{
			P.Line({ V(-0.88f, -0.6f), V(0.f, 0.f), V(-0.88f, 0.6f), V(-0.88f, -0.6f) }, W, Col);
			P.Line({ V(0.f, -0.6f), V(0.88f, 0.f), V(0.f, 0.6f), V(0.f, -0.6f) }, W, Col);
			return true;
		}
		if (Id == "Home")
		{
			P.Line({ V(-0.9f, 0.02f), V(0.f, -0.8f), V(0.9f, 0.02f) }, W, Col);
			P.Line({ V(-0.6f, -0.22f), V(-0.6f, 0.78f), V(0.6f, 0.78f), V(0.6f, -0.22f) }, W, Col);
			P.Line({ V(-0.18f, 0.78f), V(-0.18f, 0.32f), V(0.18f, 0.32f), V(0.18f, 0.78f) }, W, Col);
			return true;
		}
		if (Id == "Boat")
		{
			P.Line({ V(-0.92f, 0.22f), V(0.92f, 0.22f), V(0.55f, 0.7f), V(-0.55f, 0.7f), V(-0.92f, 0.22f) }, W, Col);
			P.Line({ V(0.f, 0.22f), V(0.f, -0.86f) }, W, Col);
			P.Line({ V(0.f, -0.72f), V(0.62f, 0.04f), V(0.f, 0.04f) }, W, Col);
			return true;
		}
		if (Id == "Plane")
		{
			P.Line({ V(0.f, -0.9f), V(0.f, 0.78f) }, W, Col);
			P.Line({ V(-0.92f, 0.16f), V(0.f, -0.24f), V(0.92f, 0.16f) }, W, Col);
			P.Line({ V(-0.36f, 0.84f), V(0.f, 0.64f), V(0.36f, 0.84f) }, W, Col);
			return true;
		}
		if (Id == "Sky")
		{
			// a floating slab with an arrow up to it
			P.Line({ V(-0.9f, -0.62f), V(0.9f, -0.62f), V(0.58f, -0.28f), V(-0.58f, -0.28f), V(-0.9f, -0.62f) }, W, Col);
			P.Line({ V(0.f, 0.9f), V(0.f, 0.02f) }, W, Col);
			P.Line({ V(-0.34f, 0.34f), V(0.f, 0.f), V(0.34f, 0.34f) }, W, Col);
			return true;
		}
		if (Id == "Rocket")
		{
			P.Line({ V(0.f, -0.92f), V(0.3f, -0.48f), V(0.3f, 0.44f), V(-0.3f, 0.44f), V(-0.3f, -0.48f), V(0.f, -0.92f) }, W, Col);
			P.Line({ V(0.3f, 0.06f), V(0.62f, 0.56f), V(0.3f, 0.44f) }, W, Col);
			P.Line({ V(-0.3f, 0.06f), V(-0.62f, 0.56f), V(-0.3f, 0.44f) }, W, Col);
			P.Line({ V(-0.12f, 0.64f), V(0.f, 0.9f), V(0.12f, 0.64f) }, W, Col);
			P.Dot(V(0.f, -0.18f), S * 0.13f, Col);
			return true;
		}
		if (Id == "Page")
		{
			// an open book
			P.Line({ V(0.f, -0.55f), V(-0.88f, -0.76f), V(-0.88f, 0.6f), V(0.f, 0.8f), V(0.88f, 0.6f), V(0.88f, -0.76f), V(0.f, -0.55f), V(0.f, 0.8f) }, W, Col);
			return true;
		}
		if (Id == "Open")
		{
			// a door ajar
			P.Line({ V(-0.62f, 0.86f), V(-0.62f, -0.86f), V(0.62f, -0.86f), V(0.62f, 0.86f) }, W, Col);
			P.Line({ V(-0.62f, -0.86f), V(0.18f, -0.62f), V(0.18f, 0.98f), V(-0.62f, 0.86f) }, W, Col);
			P.Dot(V(0.f, 0.1f), S * 0.1f, Col);
			return true;
		}
		if (Id == "MiniIn" || Id == "MiniOut")
		{
			P.Arc(V(-0.16f, -0.16f), S * 0.6f, 0.f, 2.f * PI, W, Col);
			P.Line({ V(0.28f, 0.28f), V(0.82f, 0.82f) }, W * 1.2f, Col);
			P.Line({ V(-0.44f, -0.16f), V(0.12f, -0.16f) }, W * 0.85f, Col);
			if (Id == "MiniIn") P.Line({ V(-0.16f, -0.44f), V(-0.16f, 0.12f) }, W * 0.85f, Col);
			return true;
		}
		if (Id == "Sound")
		{
			P.Line({ V(-0.88f, -0.3f), V(-0.46f, -0.3f), V(0.04f, -0.76f), V(0.04f, 0.76f), V(-0.46f, 0.3f), V(-0.88f, 0.3f), V(-0.88f, -0.3f) }, W, Col);
			if (Label == TEXT("开声音"))   // it is off now: a cross
			{
				P.Line({ V(0.4f, -0.28f), V(0.9f, 0.28f) }, W, Col);
				P.Line({ V(0.4f, 0.28f), V(0.9f, -0.28f) }, W, Col);
			}
			else
			{
				P.Arc(V(0.04f, 0.f), S * 0.42f, -PI * 0.28f, PI * 0.28f, W, Col);
				P.Arc(V(0.04f, 0.f), S * 0.8f, -PI * 0.28f, PI * 0.28f, W, Col);
			}
			return true;
		}
		if (Id == "Settings")
		{
			// a gear
			P.Arc(C, S * 0.52f, 0.f, 2.f * PI, W, Col);
			P.Dot(C, S * 0.16f, Col);
			for (int32 k = 0; k < 6; ++k)
			{
				const FVector2D D(FMath::Cos(k * PI / 3.f), FMath::Sin(k * PI / 3.f));
				P.Line({ C + D * S * 0.6f, C + D * S * 0.88f }, W * 1.7f, Col);
			}
			return true;
		}
		if (Id == "Quit")
		{
			// a power sign
			P.Arc(C, S * 0.72f, -PI * 0.5f + 0.75f, PI * 1.5f - 0.75f, W, Col);
			P.Line({ V(0.f, -0.92f), V(0.f, -0.12f) }, W, Col);
			return true;
		}
		if (Id == "User")
		{
			// a person and a turn-around arrow
			P.Arc(V(-0.18f, -0.42f), S * 0.3f, 0.f, 2.f * PI, W, Col);
			P.Arc(V(-0.18f, 0.86f), S * 0.68f, PI * 1.08f, PI * 1.92f, W, Col);
			P.Arc(V(0.5f, 0.f), S * 0.34f, -PI * 0.6f, PI * 0.5f, W * 0.85f, Col);
			const FVector2D T = V(0.5f, 0.f) + FVector2D(FMath::Cos(PI * 0.5f), FMath::Sin(PI * 0.5f)) * S * 0.34f;
			P.Line({ T + FVector2D(0.22f, -0.2f) * S, T, T + FVector2D(0.24f, 0.18f) * S }, W * 0.85f, Col);
			return true;
		}
		return false;
	}
}

void APlanetHUD::DrawTouch(const APlanetCharacter* C)
{
	using namespace TouchArt;
	const APlanetPlayerController* PC = Cast<APlanetPlayerController>(PlayerOwner);
	if (!PC || !bTouch || !Canvas) return;
	const float U = Canvas->ClipY / 100.f;
	FPainter P{ Canvas };
	TArray<FTouchEdge> E;

	// Flat and quiet: see-through dark discs, a thin white ring, white glyphs
	const FLinearColor Base = Col(0, 0, 0, 0.30f), BaseDown = Col(255, 255, 255, 0.30f);
	const FLinearColor Ring = Col(255, 255, 255, 0.55f), RingDown = Col(255, 255, 255, 0.95f);
	const FLinearColor Ink = Col(255, 255, 255, 0.96f), Dark = Col(22, 26, 34, 1.f);
	const FLinearColor ChipLight = Col(255, 255, 255, 0.92f), ChipLightDown = Col(214, 220, 230, 0.95f);

	// ---- The stick ----
	if (!PC->IsMoreOpen() && !PC->GetMoreCard().bIsValid && !(C && (C->IsClockPanelOpen() || C->GetBoard() || C->IsPhotoMode())))
	{
		FVector2D O, K;
		float Rad = 0.f;
		const bool bHeld = PC->GetStick(O, K, Rad);
		if (!bHeld) O = K = FVector2D(SafeL + 24.f * U, Canvas->ClipY - 24.f * U);
		const float A = bHeld ? 1.f : 0.65f;
		RoundRect(O, Rad, Rad, Rad, E);
		P.Fill(E, O, Rad, Col(0, 0, 0, 0.16f * A), Col(0, 0, 0, 0.16f * A));
		P.Stroke(E, 1.5f * S, Col(255, 255, 255, 0.42f * A));
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector2D D(FMath::Cos(i * HALF_PI), FMath::Sin(i * HALF_PI));
			const FVector2D T(-D.Y, D.X);
			const FVector2D Tip = O + D * Rad * 0.84f;
			P.Line({ Tip - D * 2.4f * S + T * 2.8f * S, Tip, Tip - D * 2.4f * S - T * 2.8f * S }, 1.6f * S, Col(255, 255, 255, 0.45f * A));
		}
		const float KR = Rad * 0.38f;
		RoundRect(K, KR, KR, KR, E);
		P.Fill(E, K, KR, Col(255, 255, 255, 0.55f * A), Col(255, 255, 255, 0.55f * A));
		P.Stroke(E, 1.5f * S, Col(255, 255, 255, 0.85f * A));
		P.Flush();
	}

	// ---- The menu: the whole screen dims, one solid card in the middle ----
	const FBox2D& Card = PC->GetMoreCard();
	if (Card.bIsValid)
	{
		const FVector2D Full(Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f);
		RoundRect(Full, Full.X + 4.f, Full.Y + 4.f, 0.f, E);
		P.Fill(E, Full, Full.Y, Col(0, 0, 0, 0.58f), Col(0, 0, 0, 0.58f));
		const FVector2D Ctr = Card.GetCenter(), Ext = Card.GetExtent();
		RoundRect(Ctr, Ext.X, Ext.Y, 3.f * U, E);
		P.Shadow(E, FVector2D(0.f, 0.8f * U), 3.f * U, 0.5f);
		P.Fill(E, Ctr, Ext.Y, Col(30, 36, 50, 0.98f), Col(18, 22, 32, 0.98f));
		P.Stroke(E, 1.2f * S, Col(255, 255, 255, 0.12f));
		P.Flush();
	}

	// ---- Buttons, names and the actions next to them ----
	const TArray<APlanetPlayerController::FTouchButton>& Buttons = PC->GetTouchButtons();
	for (int32 i = 0; i < Buttons.Num(); ++i)
	{
		const APlanetPlayerController::FTouchButton& B = Buttons[i];
		if (B.bHeading && (B.Id == "QuitTitle" || B.Id == "QuitNote"))
		{
			const bool bTitle = B.Id == "QuitTitle";
			const float Size = bTitle ? 21.f : 13.f;
			const FVector2D Sz = Measure(B.Label, Size, bTitle);
			Text(B.Label, B.Center.X, B.Center.Y - Sz.Y * 0.5f, Size, bTitle ? Ink : Col(200, 208, 222, 0.9f), bTitle, true);
			continue;
		}
		if (B.bHeading)
		{
			const FVector2D Sz = Measure(B.Label, 12.f, true);
			Text(B.Label, B.Center.X, B.Center.Y - Sz.Y * 0.5f, 12.f, Col(255, 206, 128, 0.95f), true);
			continue;
		}
		if (B.bTop)
		{
			// a big solid disc with a line icon and its name under it; 许愿 in gold, an open menu gold with a dark ×
			const bool bTopDown = PC->IsTouchButtonDown(i);
			const bool bOpen = B.Id == "More" && B.bAccent;
			const bool bWish = B.Id == "God";
			const FLinearColor Gold = Col(255, 209, 107, 1.f);
			RoundRect(B.Center, B.Radius, B.Radius, B.Radius, E);
			P.Shadow(E, FVector2D(0.f, 0.4f * U), 1.4f * U, 0.35f);
			const FLinearColor F = bOpen ? Gold : bTopDown ? Col(70, 78, 96, 0.96f) : Col(26, 31, 43, 0.9f);
			P.Fill(E, B.Center, B.Radius, F, F);
			P.Stroke(E, 1.6f * S, bOpen ? Col(255, 236, 190, 1.f) : bWish ? Col(255, 209, 107, 0.85f) : Col(255, 255, 255, bTopDown ? 0.9f : 0.32f));
			Icon(P, B.Id, B.Label, B.Center, B.Radius * 0.42f, bOpen ? Dark : bWish ? Gold : Ink);
			P.Flush();
			const float LY = B.Center.Y + B.Radius + 0.5f * U;
			Text(B.Label, B.Center.X + 1.f * S, LY + 1.f * S, 11.5f, Col(0, 0, 0, 0.7f), true, true);
			Text(B.Label, B.Center.X, LY, 11.5f, bWish ? Gold : Ink, true, true);
			continue;
		}
		if (B.bMenu)
		{
			// a tile: the icon above, the name under it; 用户设置 in gold
			const bool bTileDown = PC->IsTouchButtonDown(i);
			RoundRect(B.Center, B.Half.X, B.Half.Y, 1.8f * U, E);
			const bool bDanger = B.Id == "QuitYes";
			const FLinearColor F = bDanger ? (bTileDown ? Col(255, 130, 116, 1.f) : Col(226, 84, 72, 0.97f))
				: B.bAccent ? (bTileDown ? Col(255, 232, 170, 1.f) : Col(255, 209, 107, 0.97f)) : bTileDown ? Col(255, 255, 255, 0.30f) : Col(255, 255, 255, 0.07f);
			P.Fill(E, B.Center, B.Half.Y, F, F);
			if (!B.bAccent && !bDanger) P.Stroke(E, 1.f * S, Col(255, 255, 255, bTileDown ? 0.8f : 0.16f));
			const FLinearColor Glyph = B.bAccent ? Dark : Ink;
			const bool bIcon = Icon(P, B.Id, B.Label, FVector2D(B.Center.X, B.Center.Y - B.Half.Y * 0.26f), B.Half.Y * 0.4f, Glyph);
			P.Flush();
			if (bIcon) Text(B.Label, B.Center.X, B.Center.Y + B.Half.Y * 0.32f, 14.f, Glyph, true, true);
			else Text(B.Label, B.Center.X, B.Center.Y - Measure(B.Label, 17.f, true).Y * 0.5f, 17.f, Glyph, true, true);
			continue;
		}
		if (B.bLabel)
		{
			// a dark strip behind the row (the name and its actions), so it reads on a bright floor
			const float NameW = Measure(B.Label, 12.5f, true).X;
			float Right = B.Center.X;
			float HalfH = 3.2f * U;
			for (int32 j = i + 1; j < Buttons.Num() && Buttons[j].bChip && FMath::IsNearlyEqual(Buttons[j].Center.Y, B.Center.Y, 1.f); ++j)
			{
				Right = Buttons[j].Center.X + Buttons[j].Half.X;
				HalfH = Buttons[j].Half.Y;
			}
			const float Left = B.Center.X - NameW - 2.4f * U;
			const float StripH = HalfH + 0.7f * U;
			RoundRect(FVector2D((Left + Right + 0.7f * U) * 0.5f, B.Center.Y), (Right + 0.7f * U - Left) * 0.5f, StripH, StripH, E);
			P.Fill(E, B.Center, StripH, Col(0, 0, 0, 0.42f), Col(0, 0, 0, 0.42f));
			P.Flush();
			// a name in the nearby list: right-aligned, ending just before its first action
			const float Size = 12.5f;
			const FVector2D Sz = Measure(B.Label, Size, true);
			Text(B.Label, B.Center.X - Sz.X + 1.f * S, B.Center.Y - Sz.Y * 0.5f + 1.f * S, Size, Col(0, 0, 0, 0.6f), true);
			Text(B.Label, B.Center.X - Sz.X, B.Center.Y - Sz.Y * 0.5f, Size, Ink, true);
			continue;
		}
		const bool bDown = PC->IsTouchButtonDown(i);
		const bool bRound = B.Radius > 0.f;
		const float HalfW = bRound ? B.Radius : B.Half.X;
		const float HalfH = bRound ? B.Radius : B.Half.Y;
		RoundRect(B.Center, HalfW, HalfH, HalfH, E);

		FLinearColor TextCol = Ink;
		if (B.bChip && B.bAccent)
		{
			// the main thing to do with it: a light chip
			P.Fill(E, B.Center, HalfH, bDown ? ChipLightDown : ChipLight, bDown ? ChipLightDown : ChipLight);
			TextCol = Dark;
		}
		else
		{
			const FLinearColor F = bDown ? BaseDown : (B.bAccent ? Col(255, 255, 255, 0.14f) : Base);
			P.Fill(E, B.Center, HalfH, F, F);
			P.Stroke(E, (bRound ? 1.6f : 1.2f) * S, bDown ? RingDown : Ring);
		}

		if (bRound && Icon(P, B.Id, B.Label, B.Center, HalfW * 0.36f, Ink))
		{
			P.Flush();
			continue;
		}
		P.Flush();
		const float Size = bRound ? FMath::Clamp(HalfW / S * (B.Label.Len() > 2 ? 0.3f : 0.4f), 12.f, 22.f) : (B.bChip ? 12.5f : 13.f);
		const FVector2D Sz = Measure(B.Label, Size, true);
		Text(B.Label, B.Center.X, B.Center.Y - Sz.Y * 0.5f, Size, TextCol, true, true);
	}
}


void APlanetHUD::DrawLogoMark(float X, float Y, float Size)
{
	using namespace TouchArt;
	if (!Canvas) return;
	FPainter P{ Canvas };
	TArray<FTouchEdge> E;
	const FVector2D C(X, Y);
	const float R = Size * 0.36f;
	const float Tilt = FMath::DegreesToRadians(-16.f), RA = Size * 0.56f, RB = Size * 0.15f;
	auto Ring = [&](float A0, float A1, const FLinearColor& Color)
	{
		TArray<FVector2D> Pts;
		for (int32 i = 0; i <= 24; ++i)
		{
			const float A = FMath::Lerp(A0, A1, i / 24.f);
			const FVector2D Q(RA * FMath::Cos(A), RB * FMath::Sin(A));
			Pts.Add(C + FVector2D(Q.X * FMath::Cos(Tilt) - Q.Y * FMath::Sin(Tilt), Q.X * FMath::Sin(Tilt) + Q.Y * FMath::Cos(Tilt)));
		}
		P.Line(Pts, FMath::Max(1.5f, Size * 0.07f), Color);
	};
	Ring(PI, 2.f * PI, Col(238, 214, 190, 0.85f));                 // behind the planet
	RoundRect(C, R, R, R, E);
	P.Shadow(E, FVector2D(0.f, Size * 0.05f), Size * 0.18f, 0.3f);
	P.Fill(E, C, R, Col(140, 212, 112, 1.f), Col(30, 96, 176, 1.f)); // land on top, sea below
	P.Band(E, -1.f, -Size * 0.08f, Col(255, 236, 200, 0.45f), Col(255, 236, 200, 0.f), -1e9f, Y - R * 0.2f);
	Ring(0.f, PI, Col(252, 236, 214, 1.f));                        // in front
	P.Flush();
}

bool APlanetHUD::BarHit(const FVector2D& ScreenPos, int32& OutIndex) const
{
	for (const FBarHit& H : BarHits)
	{
		if (H.Box.IsInsideOrOn(ScreenPos)) { OutIndex = H.Index; return true; }
	}
	return false;
}
