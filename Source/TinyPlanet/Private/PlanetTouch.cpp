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
#include "PlanetHUD.h"
#include "PlanetVehicle.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "RenderUtils.h"
#include "InputKeyEventArgs.h"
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
	}

	const float W = VW, H = VH, U = H / 100.f;
	const float L = SafeInsets.X, R = W - SafeInsets.Y;
	StickRadius = 13.f * U;

	const APlanetCharacter* C = Cast<APlanetCharacter>(GetPawn());
	auto Round = [&](FName Id, const FString& Label, const FKey& Key, float X, float Y, float Rad, bool bAccent = false)
	{
		FTouchButton B;
		B.Id = Id; B.Label = Label; B.Key = Key; B.Center = FVector2D(X, Y); B.Radius = Rad * U; B.bAccent = bAccent;
		TouchButtons.Add(B);
	};
	auto Pill = [&](FName Id, const FString& Label, const FKey& Key, float X, float Y, float HalfW, bool bAccent = false)
	{
		FTouchButton B;
		B.Id = Id; B.Label = Label; B.Key = Key; B.Center = FVector2D(X, Y); B.Half = FVector2D(HalfW * U, 3.4f * U); B.bAccent = bAccent;
		TouchButtons.Add(B);
	};

	// ---- Top row ----
	const bool bMap = C && C->IsMapOpen();
	const bool bPanel = C && C->IsClockPanelOpen();
	const bool bBoard = C && C->GetBoard();
	const bool bPhoto = C && C->IsPhotoMode();
	const bool bBusy = bMap || bPanel || bBoard || bPhoto;
	{
		struct FTop { FName Id; const TCHAR* Label; FKey Key; };
		TArray<FTop> Top;
		Top.Add({ "Esc", TEXT("返回"), EKeys::Escape });
		if (!bPanel && !bBoard && !bPhoto) Top.Add({ "Map", bMap ? TEXT("关地图") : TEXT("地图"), EKeys::M });
		if (!bBusy)
		{
			Top.Add({ "View", TEXT("视角"), EKeys::V });
			Top.Add({ "Clock", TEXT("时钟"), EKeys::Tab });
			Top.Add({ "More", bMoreOpen ? TEXT("收起") : TEXT("更多"), FKey() });
		}
		const float PW = 11.f, Gap = 1.4f;
		const float Total = Top.Num() * PW * U + (Top.Num() - 1) * Gap * U;
		float X = W * 0.5f - Total * 0.5f + PW * 0.5f * U;
		for (const FTop& T : Top)
		{
			Pill(T.Id, T.Label, T.Key, X, 5.5f * U, PW * 0.5f, T.Id == "More" && bMoreOpen);
			if (T.Id == "More" && bMoreOpen)
			{
				// The drop-down under "more": two columns
				struct FMore { FName Id; const TCHAR* Label; FKey Key; };
				const FMore Items[] = {
					{ "Home", TEXT("回家"), EKeys::H }, { "Boat", TEXT("去码头"), EKeys::B },
					{ "Plane", TEXT("去飞机"), EKeys::J }, { "Inspect", TEXT("观察"), EKeys::X },
					{ "Open", TEXT("打开/合上"), EKeys::Z }, { "Style", TEXT("画风"), EKeys::P },
					{ "Page", TEXT("生活技能"), EKeys::G }, { "Time", TEXT("按住快进"), EKeys::T },
					{ "MiniIn", TEXT("小地图 +"), EKeys::Equals }, { "MiniOut", TEXT("小地图 −"), EKeys::Hyphen },
				};
				for (int32 i = 0; i < UE_ARRAY_COUNT(Items); ++i)
				{
					const float CX = X + ((i % 2) == 0 ? -1.f : 1.f) * 8.6f * U;
					const float CY = (14.f + (i / 2) * 8.6f) * U;
					Pill(Items[i].Id, Items[i].Label, Items[i].Key, CX, CY, 8.f);
				}
			}
			X += (PW + Gap) * U;
		}
	}
	if (bBusy) bMoreOpen = false;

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
	const FString Noun = V ? V->GetNoun() : FString();
	const bool bPlane = Noun == TEXT("plane"), bBoat = Noun == TEXT("boat");
	FString JumpLabel = TEXT("跳"), UseLabel = TEXT("用"), DashLabel = TEXT("冲");
	if (V)
	{
		JumpLabel = bPlane ? TEXT("拉升") : bBoat ? TEXT("熄火") : TEXT("手刹");
		UseLabel = bPlane ? TEXT("下飞机") : bBoat ? TEXT("下船") : TEXT("下车");
		DashLabel = bPlane ? TEXT("加力") : TEXT("加速");
	}
	else if (C && C->IsSeated()) JumpLabel = TEXT("起身");
	Round("Jump", JumpLabel, EKeys::SpaceBar, RX - 13.f * U, H - 17.f * U, 10.f, true);
	Round("Use", UseLabel, EKeys::E, RX - 33.f * U, H - 10.f * U, 7.f);
	Round("Dash", DashLabel, EKeys::LeftShift, RX - 11.f * U, H - 40.f * U, 6.5f);
	const bool bDown = bPlane || (C && !V && (C->IsFlyingMode() || C->bJetting || C->GlideBlend > 0.3f));
	if (bDown) Round("Down", bPlane ? TEXT("俯冲") : TEXT("降"), EKeys::LeftControl, RX - 29.f * U, H - 30.f * U, 6.5f);
	if (!V)
	{
		Round("Fly", C && C->IsFlyingMode() ? TEXT("落地") : TEXT("飞"), EKeys::F, RX - 47.f * U, H - 21.f * U, 5.5f);
		if (C && C->GetHeld()) Round("Throw", TEXT("扔"), EKeys::RightMouseButton, RX - 44.f * U, H - 37.f * U, 5.5f);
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
	SendAxis(EKeys::MouseX, Delta.X * K);
	SendAxis(EKeys::MouseY, -Delta.Y * K);   // the mouse's Y axis points up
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

		// 1. a button (the most recently added wins where they overlap)
		for (int32 i = TouchButtons.Num() - 1; i >= 0; --i)
		{
			const FTouchButton& B = TouchButtons[i];
			if (!B.Hit(Loc, 1.2f * U)) continue;
			if (B.Id == "More")
			{
				bMoreOpen = !bMoreOpen;
				return true;
			}
			// The key goes with the finger: the layout may change while it is held
			F.Kind = EFinger::Button;
			F.Button = B.Id;
			F.Key = B.Key;
			Fingers.Add(Handle, F);
			if (F.Key.IsValid()) SendKey(F.Key, IE_Pressed);
			return true;
		}
		// 2. a slot of the skill bar: keys 1-8, the page tabs = G
		int32 Slot = INDEX_NONE;
		const APlanetHUD* HUD = Cast<APlanetHUD>(GetHUD());
		if (HUD && HUD->BarHit(Loc, Slot))
		{
			static const FKey SlotKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::G };
			if (Slot >= 0 && Slot < UE_ARRAY_COUNT(SlotKeys))
			{
				SendKey(SlotKeys[Slot], IE_Pressed);
				SendKey(SlotKeys[Slot], IE_Released);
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
			break;
		case EFinger::Pointer:
			PointerPos = Loc;
			PointerFrames = 3;
			SendKey(EKeys::LeftMouseButton, IE_Released);
			break;
		case EFinger::Look:
			// A quick tap = a left click (pick up / put down, the shutter in photo mode)
			if (!F->bMoved && FPlatformTime::Seconds() - F->T0 < 0.3)
			{
				SendKey(EKeys::LeftMouseButton, IE_Pressed);
				SendKey(EKeys::LeftMouseButton, IE_Released);
			}
			PinchDist = 0.f;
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

void APlanetHUD::DrawTouch(const APlanetCharacter* C)
{
	const APlanetPlayerController* PC = Cast<APlanetPlayerController>(PlayerOwner);
	if (!PC || !bTouch || !Canvas) return;
	const float U = Canvas->ClipY / 100.f;

	auto Circle = [&](const FVector2D& P, float Rad, const FLinearColor& Fill, const FLinearColor& Ring, float Thick)
	{
		if (Fill.A > 0.f)
		{
			// a triangle fan in the fill colour
			TArray<FCanvasUVTri> Tris;
			const int32 N = 40;
			for (int32 i = 0; i < N; ++i)
			{
				const float A0 = 2.f * PI * i / N, A1 = 2.f * PI * (i + 1) / N;
				FCanvasUVTri T;
				T.V0_Pos = P;
				T.V1_Pos = P + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Rad;
				T.V2_Pos = P + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Rad;
				T.V0_Color = T.V1_Color = T.V2_Color = Fill;
				Tris.Add(T);
			}
			FCanvasTriangleItem Disc(Tris, GWhiteTexture);
			Disc.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Disc);
		}
		if (Ring.A > 0.f)
		{
			const int32 N = 48;
			for (int32 i = 0; i < N; ++i)
			{
				const float A0 = 2.f * PI * i / N, A1 = 2.f * PI * (i + 1) / N;
				DrawLine(P.X + FMath::Cos(A0) * Rad, P.Y + FMath::Sin(A0) * Rad, P.X + FMath::Cos(A1) * Rad, P.Y + FMath::Sin(A1) * Rad, Ring, Thick);
			}
		}
	};

	// ---- The stick ----
	if (!(C && (C->IsClockPanelOpen() || C->GetBoard() || C->IsPhotoMode())))
	{
		FVector2D O, K;
		float Rad = 0.f;
		if (PC->GetStick(O, K, Rad))
		{
			Circle(O, Rad, FLinearColor(0.f, 0.f, 0.f, 0.22f), FLinearColor(1.f, 1.f, 1.f, 0.55f), 2.f * S);
			Circle(K, Rad * 0.42f, FLinearColor(1.f, 1.f, 1.f, 0.45f), FLinearColor(1.f, 1.f, 1.f, 0.8f), 2.f * S);
		}
		else
		{
			// Where to put the thumb
			const FVector2D Home(SafeL + 24.f * U, Canvas->ClipY - 24.f * U);
			Circle(Home, Rad, FLinearColor(0.f, 0.f, 0.f, 0.12f), FLinearColor(1.f, 1.f, 1.f, 0.28f), 1.5f * S);
			Circle(Home, Rad * 0.42f, FLinearColor(1.f, 1.f, 1.f, 0.16f), FLinearColor(1.f, 1.f, 1.f, 0.35f), 1.5f * S);
		}
	}

	// ---- Buttons ----
	const TArray<APlanetPlayerController::FTouchButton>& Buttons = PC->GetTouchButtons();
	for (int32 i = 0; i < Buttons.Num(); ++i)
	{
		const APlanetPlayerController::FTouchButton& B = Buttons[i];
		const bool bDown = PC->IsTouchButtonDown(i);
		const FLinearColor Fill = bDown ? FLinearColor(1.f, 1.f, 1.f, 0.42f)
			: B.bAccent ? FLinearColor(0.12f, 0.32f, 0.55f, 0.5f) : FLinearColor(0.02f, 0.04f, 0.08f, 0.42f);
		const FLinearColor Ring(1.f, 1.f, 1.f, bDown ? 0.95f : 0.6f);
		const float Size = B.Radius > 0.f ? FMath::Clamp(B.Radius / S * (B.Label.Len() > 2 ? 0.3f : 0.42f), 12.f, 24.f) : 14.f;
		if (B.Radius > 0.f)
		{
			Circle(B.Center, B.Radius, Fill, Ring, 2.f * S);
		}
		else
		{
			Rect(B.Center.X - B.Half.X, B.Center.Y - B.Half.Y, B.Half.X * 2.f, B.Half.Y * 2.f, Fill);
			Frame(B.Center.X - B.Half.X, B.Center.Y - B.Half.Y, B.Half.X * 2.f, B.Half.Y * 2.f, Ring, 1.5f * S);
		}
		const FVector2D Sz = Measure(B.Label, Size, true);
		Text(B.Label, B.Center.X, B.Center.Y - Sz.Y * 0.5f, Size, FLinearColor::White, true, true);
	}
}

bool APlanetHUD::BarHit(const FVector2D& ScreenPos, int32& OutIndex) const
{
	for (const FBarHit& H : BarHits)
	{
		if (H.Box.IsInsideOrOn(ScreenPos)) { OutIndex = H.Index; return true; }
	}
	return false;
}
