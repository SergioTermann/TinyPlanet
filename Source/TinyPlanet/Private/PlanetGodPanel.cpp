// The wish box (Y / the 许愿 button, from anywhere): what you say goes to PlanetGod::Interpret, and the edits that come back
// are pinned to the places you meant (where you look, where you stand, a named place...) and carried out
// by the planet (PlanetGodWorld.cpp).

#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetClock.h"
#include "PlanetGod.h"
#include "PlanetInteract.h"
#include "PlanetMovementComponent.h"
#include "PlanetPlayerController.h"
#include "PlanetWaypoint.h"
#include "PlanetWorld.h"
#include "PlanetUser.h"
#include "Components/CapsuleComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace PlanetGodPanelDetail
{
	static FString Meters(float Cm) { return FString::Printf(TEXT("%.0f 米"), Cm / 100.f); }

	static TSharedRef<SWidget> Button(const TCHAR* Label, TFunction<void()> OnClick, bool bAccent = false)
	{
		return SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
			.ContentPadding(FMargin(0.f))
			.ClickMethod(EButtonClickMethod::MouseDown)   // acts on the press: no mouse capture needed
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
				.BorderBackgroundColor(bAccent ? FLinearColor(1.f, 0.82f, 0.42f, 1.f) : FLinearColor(0.92f, 0.93f, 0.95f, 1.f))
				.Padding(FMargin(20.f, 6.f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
					.ColorAndOpacity(FLinearColor(0.02f, 0.025f, 0.035f))
				]
			];
	}
}

using namespace PlanetGodPanelDetail;

void APlanetCharacter::GodLine(const FString& Line)
{
	GodLines.Add(Line);
	if (GodLines.Num() > 40) GodLines.RemoveAt(0, GodLines.Num() - 40);
	UE_LOG(LogTemp, Log, TEXT("[God] %s"), *Line);
}

void APlanetCharacter::ToggleGod()
{
	if (IsGodOpen()) CloseGod();
	else OpenGod();
}

void APlanetCharacter::OpenGod()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!PC || !VC || IsGodOpen()) return;
	if (IsSettingsOpen()) CloseSettings();
	if (Board.IsValid()) StopWriting();
	if (bClockPanel) ToggleClockPanel();
	if (bMapOpen) ToggleMap();
	PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.5f);
	if (GodLines.Num() == 0)
	{
		GodLine(PlanetGod::HasApiKey()
			? TEXT("世界：我在听。想让这里变成什么样？")
			: PlanetGod::GetProvider() == EGodProvider::Offline
				? TEXT("世界：我在听。（用户设置里选了不用大模型，现在只认得简单的说法）")
				: FString::Printf(TEXT("世界：我在听。（还没有%s的钥匙，现在只认得简单的说法；在用户设置（%s）里填好钥匙，我就能听懂更多）"),
					*PlanetGod::GetProviderName(), APlanetPlayerController::IsTouchUI() ? TEXT("右上角 菜单 → 用户设置") : TEXT("按 O")));
	}

	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	auto Send = [WeakMe]()
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me || !Me->GodInput.IsValid()) return;
		const FString T = Me->GodInput->GetText().ToString().TrimStartAndEnd();
		if (T.IsEmpty()) return;
		Me->GodPending = T;   // said on the next tick, outside the widget's own handler
		Me->GodInput->SetText(FText::GetEmpty());
	};
	const FString Hint = bTouch
		? TEXT("说点什么（键盘上的麦克风可以直接说话）：在我前面种一片松树 / 把这里堆成小山 / 挖个湖 / 变成傍晚 / 撤销")
		: TEXT("说点什么：在我前面种一片松树 / 把这里堆成小山 / 挖个湖 / 变成傍晚 / 撤销 · Enter 发送 · Esc 收起");

	TSharedRef<SWidget> Box = SNew(SBox)
	.HAlign(HAlign_Center)
	.VAlign(bTouch ? VAlign_Top : VAlign_Bottom)
	.Padding(bTouch ? FMargin(0.f, 110.f, 0.f, 0.f) : FMargin(0.f, 0.f, 0.f, 24.f))
	[
		SNew(SBox)
		.WidthOverride(900.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.03f, 0.04f, 0.09f, 0.86f))
			.Padding(FMargin(12.f))
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(2.f, 0.f, 2.f, 8.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([WeakMe]()
						{
							const APlanetCharacter* Me = WeakMe.Get();
							const FString Who = PlanetGod::HasApiKey() ? FString::Printf(TEXT("%s（%s）在听"), *PlanetGod::GetProviderName(), *PlanetGod::GetModel()) : FString(TEXT("离线：只认简单的说法"));
							return FText::FromString(FString::Printf(TEXT("许愿 · %s · %s%s"), *PlanetUser::GetName(), *Who, Me && Me->bGodBusy ? TEXT(" · 世界在想……") : TEXT("")));
						})
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
						.ColorAndOpacity(FLinearColor(1.f, 0.86f, 0.55f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						Button(TEXT("收起"), [WeakMe]() { if (WeakMe.IsValid()) WeakMe->bGodClose = true; })
					]
				]
				// The last few lines of the conversation
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(4.f, 0.f, 4.f, 8.f))
				[
					SNew(SBox)
					.MinDesiredHeight(96.f)
					.MaxDesiredHeight(170.f)
					.VAlign(VAlign_Bottom)
					[
						SNew(STextBlock)
						.AutoWrapText(true)
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
						.ColorAndOpacity(FLinearColor(0.88f, 0.92f, 0.98f))
						.Text_Lambda([WeakMe]()
						{
							const APlanetCharacter* Me = WeakMe.Get();
							if (!Me) return FText::GetEmpty();
							const int32 From = FMath::Max(0, Me->GodLines.Num() - 5);
							TArray<FString> Last;
							for (int32 i = From; i < Me->GodLines.Num(); ++i) Last.Add(Me->GodLines[i]);
							return FText::FromString(FString::Join(Last, TEXT("\n")));
						})
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SAssignNew(GodInput, SEditableTextBox)
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15))
						.HintText(FText::FromString(Hint))
						.ClearKeyboardFocusOnCommit(false)
						.OnTextCommitted_Lambda([Send](const FText&, ETextCommit::Type How) { if (How == ETextCommit::OnEnter) Send(); })
						.OnKeyDownHandler_Lambda([WeakMe](const FGeometry&, const FKeyEvent& E)
						{
							if (E.GetKey() != EKeys::Escape) return FReply::Unhandled();
							if (WeakMe.IsValid()) WeakMe->bGodClose = true;
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(10.f, 0.f, 0.f, 0.f))
					[
						Button(TEXT("说"), Send, true)
					]
				]
			]
		]
	];

	if (bTouch)
	{
		GodRoot = Box;   // taps outside the box still reach the touch controls ("返回" closes it)
	}
	else
	{
		// A click outside the box closes it (the game has no input while you type)
		SAssignNew(GodRoot, SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("NoBrush")))
			.OnMouseButtonDown_Lambda([WeakMe](const FGeometry&, const FPointerEvent&)
			{
				if (WeakMe.IsValid()) WeakMe->bGodClose = true;
				return FReply::Handled();
			})
		]
		+ SOverlay::Slot()
		[
			Box
		];
	}
	VC->AddViewportWidgetContent(GodRoot.ToSharedRef(), 60);
	bGodClose = false;

	if (bTouch)
	{
		FInputModeGameAndUI Mode;
		Mode.SetWidgetToFocus(GodInput);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
	else
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(GodInput);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	PC->bShowMouseCursor = true;
}

void APlanetCharacter::CloseGod()
{
	bGodClose = false;
	if (!GodRoot.IsValid()) return;
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) VC->RemoveViewportWidgetContent(GodRoot.ToSharedRef());
	GodRoot.Reset();
	GodInput.Reset();
	PlanetAudio::Play2D(this, TEXT("UIClose"), 0.4f);
	SetCursorMode(IsPanelOpen());
}

void APlanetCharacter::TickGod()
{
	if (!GodPending.IsEmpty())
	{
		const FString Say = MoveTemp(GodPending);
		GodPending.Reset();
		GodSay(Say);
	}
	if (!IsGodOpen()) return;
	if (bGodClose) { CloseGod(); return; }
	// Desktop: keep the keys in the box (a click on the backdrop closes it instead)
	if (!APlanetPlayerController::IsTouchUI() && GodInput.IsValid() && FSlateApplication::IsInitialized() && !GodInput->HasKeyboardFocus()
		&& FSlateApplication::Get().GetActiveTopLevelWindow().IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(GodInput, EFocusCause::SetDirectly);
	}
}

// ------------------------------------------------------------------------------------------
// Saying something
// ------------------------------------------------------------------------------------------

void APlanetCharacter::GodSay(const FString& InSay, bool bForceOffline)
{
	const FString Say = InSay.TrimStartAndEnd();
	if (Say.IsEmpty()) return;
	// The key: kept in the game settings on this device only, never shown again
	if (PlanetGod::LooksLikeKey(Say))
	{
		PlanetGod::SetApiKey(Say);
		GodLine(FString::Printf(TEXT("世界：钥匙收好了（%s，%s）。现在我能听懂你更多的话。"), *PlanetGod::GetProviderName(), *PlanetGod::GetModel()));
		return;
	}
	if (Say == TEXT("清除钥匙") || Say == TEXT("删除钥匙") || Say == TEXT("忘掉钥匙"))
	{
		PlanetGod::SetApiKey(FString());
		GodLine(PlanetGod::HasApiKey() ? TEXT("世界：存的钥匙删了（环境变量里还有一把）。") : TEXT("世界：钥匙删了，我只认得简单的说法了。"));
		return;
	}
	if (bGodBusy)
	{
		GodLine(TEXT("世界：（还在想上一句，等一下）"));
		return;
	}
	GodLine(FString::Printf(TEXT("你：%s"), *Say));
	bGodBusy = true;
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	PlanetGod::Interpret(Say, GodContext(), GodHistory, bForceOffline, [WeakMe, Say](const PlanetGod::FAnswer& A)
	{
		if (APlanetCharacter* Me = WeakMe.Get()) Me->GodRun(Say, A);
	});
}

bool APlanetCharacter::GodResolve(const FGodAction& A, FVector& OutDir, FString& OutWhere) const
{
	const UPlanetMovementComponent* Move = GetPlanetMovement();
	const APlanetWorld* P = Move ? Move->GetHomePlanet() : nullptr;
	if (!P) return false;
	const FVector Ctr = P->GetPlanetCenter();
	const FVector Me = GetActorLocation();
	const FVector Up = (Me - Ctr).GetSafeNormal();
	FVector O, D;
	GetAim(O, D);
	FVector Fwd = FVector::VectorPlaneProject(D, Up).GetSafeNormal();
	if (Fwd.IsNearlyZero()) Fwd = FVector::VectorPlaneProject(GetActorForwardVector(), Up).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(Up, Fwd);
	auto Dist = [&](const FVector& Dir) { return FMath::Acos(FMath::Clamp(float(FVector::DotProduct(Dir, Up)), -1.f, 1.f)) * P->GetRadius(); };

	auto Look = [&]() -> bool
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetGodLook), false, this);
		FHitResult Hit;
		FVector At;
		if (GetWorld()->LineTraceSingleByChannel(Hit, O, O + D * 40000.f, ECC_Visibility, Q)) At = Hit.ImpactPoint;
		else
		{
			// Past everything: where the view meets the sea-level sphere, else 20 m ahead
			const FVector L = O - Ctr;
			const float B = FVector::DotProduct(L, D), C = L.SizeSquared() - FMath::Square(P->GetRadius());
			const float Disc = B * B - C;
			At = Disc > 0.f && -B - FMath::Sqrt(Disc) > 0.f ? O + D * (-B - FMath::Sqrt(Disc)) : Me + Fwd * 2000.f;
		}
		OutDir = (At - Ctr).GetSafeNormal();
		// Too close to be what you meant ("over there" at your feet): a few steps out
		if (Dist(OutDir) < 300.f) OutDir = (Me + Fwd * 500.f - Ctr).GetSafeNormal();
		OutWhere = FString::Printf(TEXT("你看着的地方（%s外）"), *Meters(Dist(OutDir)));
		return true;
	};

	const FString& W = A.Where;
	if (W == TEXT("here"))
	{
		OutDir = Up;
		OutWhere = TEXT("你脚下");
		return true;
	}
	if (W == TEXT("offset"))
	{
		OutDir = (Me + Fwd * float(A.ForwardM) * 100.f + Right * float(A.RightM) * 100.f - Ctr).GetSafeNormal();
		TArray<FString> Parts;
		if (A.ForwardM > 0.5) Parts.Add(FString::Printf(TEXT("前方 %.0f 米"), A.ForwardM));
		if (A.ForwardM < -0.5) Parts.Add(FString::Printf(TEXT("身后 %.0f 米"), -A.ForwardM));
		if (A.RightM > 0.5) Parts.Add(FString::Printf(TEXT("右边 %.0f 米"), A.RightM));
		if (A.RightM < -0.5) Parts.Add(FString::Printf(TEXT("左边 %.0f 米"), -A.RightM));
		OutWhere = Parts.Num() ? TEXT("你") + FString::Join(Parts, TEXT("、")) : FString(TEXT("你身边"));
		return true;
	}
	if (W == TEXT("latlon"))
	{
		const double La = FMath::DegreesToRadians(A.Lat), Lo = FMath::DegreesToRadians(A.Lon);
		const FVector L(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
		OutDir = P->GetActorTransform().TransformVectorNoScale(L).GetSafeNormal();
		OutWhere = FString::Printf(TEXT("纬度 %.1f°、经度 %.1f°"), A.Lat, A.Lon);
		return true;
	}
	if (W == TEXT("place") && !A.Place.IsEmpty())
	{
		const FString& N = A.Place;
		if (N.Contains(TEXT("家")) || N.Contains(TEXT("别墅")) || N.Equals(TEXT("home"), ESearchCase::IgnoreCase))
		{
			// In front of the door, out where there is room
			const FVector Door = P->GetHomeDoorstep();
			const FVector DUp = (Door - Ctr).GetSafeNormal();
			const FVector Out = FVector::VectorPlaneProject(Door - P->GetHomeLocation(), DUp).GetSafeNormal();
			OutDir = (Door + Out * 1600.f - Ctr).GetSafeNormal();
			OutWhere = TEXT("家门口");
			return true;
		}
		FVector Pos, Facing;
		if ((N.Contains(TEXT("码头")) || N.Equals(TEXT("dock"), ESearchCase::IgnoreCase)) && P->GetDockSpot(Pos, Facing))
		{
			OutDir = (Pos - Ctr).GetSafeNormal();
			OutWhere = TEXT("码头边");
			return true;
		}
		for (TActorIterator<APlanetWaypoint> It(GetWorld()); It; ++It)
		{
			const FString& Name = It->GetPlaceName();
			if (Name.IsEmpty() || !(N.Contains(Name) || Name.Contains(N) || N == It->GetId())) continue;
			// Beside the tower, not on it
			const FVector T = It->GetActorLocation();
			const FVector TUp = (T - Ctr).GetSafeNormal();
			const FVector Away = FVector::VectorPlaneProject(Me - T, TUp).GetSafeNormal();
			OutDir = (T + (Away.IsNearlyZero() ? FVector::VectorPlaneProject(FVector::ForwardVector, TUp).GetSafeNormal() : Away) * 2500.f - Ctr).GetSafeNormal();
			OutWhere = FString::Printf(TEXT("「%s」旁边"), *Name);
			return true;
		}
		for (TActorIterator<APlanetInteractable> It(GetWorld()); It; ++It)
		{
			if (It->DisplayName.IsEmpty() || !(N.Contains(It->DisplayName) || It->DisplayName.Contains(N))) continue;
			OutDir = (It->GetActorLocation() - Ctr).GetSafeNormal();
			OutWhere = FString::Printf(TEXT("%s旁边"), *It->DisplayName);
			return true;
		}
		// A place I don't know: where you look
	}
	return Look();
}

void APlanetCharacter::GodRun(const FString& Said, const PlanetGod::FAnswer& A)
{
	bGodBusy = false;
	if (!A.bOk)
	{
		GodLine(TEXT("世界：") + A.Reply);
		Toast(A.Reply);
		return;
	}
	UPlanetMovementComponent* Move = GetPlanetMovement();
	APlanetWorld* P = Move ? Move->GetHomePlanet() : nullptr;
	if (!P) return;
	// On another planet (or on the way there) "here / ahead" is not on yours: only named places and lat/lon reach home
	const APlanetWorld* Here = Move->GetPlanet();
	const bool bAway = IsOnRocket() || (Here && Here != P);

	const int32 Batch = P->GodNewBatch();
	TArray<FString> Done;
	bool bEdited = false, bGround = false, bTried = false, bOther = false;
	for (const FGodAction& Act : A.Actions)
	{
		if (Act.Op == TEXT("undo"))
		{
			const int32 N = P->GodUndo();
			Done.Add(N > 0 ? TEXT("收回了上一次的改动") : TEXT("没有可以撤销的改动"));
			bOther = true;
			bGround |= N > 0;
			continue;
		}
		if (Act.Op == TEXT("time"))
		{
			if (Act.Hour < 0.0 || Act.Hour > 24.0) continue;
			// A city where it is that time right now
			const TArray<FPlanetCity>& Cities = PlanetClock::Cities();
			const FDateTime Utc = FDateTime::UtcNow();
			int32 Best = INDEX_NONE;
			float BestD = 99.f;
			for (int32 i = 0; i < Cities.Num(); ++i)
			{
				const FDateTime L = PlanetClock::LocalTime(Cities[i], Utc);
				const float H = L.GetHour() + L.GetMinute() / 60.f;
				const float Dist = FMath::Abs(FMath::Fmod(H - float(Act.Hour) + 36.f, 24.f) - 12.f);   // hours apart, round the clock
				if (Dist < BestD) { BestD = Dist; Best = i; }
			}
			if (Best == INDEX_NONE) continue;
			P->SetClockCity(Best);
			bOther = true;
			const FDateTime L = PlanetClock::LocalTime(Cities[Best], Utc);
			Done.Add(FString::Printf(TEXT("时钟切到了%s，当地 %02d:%02d"), Cities[Best].Name, L.GetHour(), L.GetMinute()));
			continue;
		}
		if (Act.Op == TEXT("style"))
		{
			const bool bToon = Act.Kind != TEXT("real");
			P->SetToonStyle(bToon);
			bOther = true;
			Done.Add(bToon ? TEXT("画风：卡通") : TEXT("画风：写实"));
			continue;
		}
		if (Act.Op != TEXT("place") && Act.Op != TEXT("remove") && Act.Op != TEXT("terrain")) continue;

		if (bAway && Act.Where != TEXT("place") && Act.Where != TEXT("latlon"))
		{
			bTried = true;
			Done.Add(TEXT("这里不是你的星球，地面、花草只听你自己星球上的愿望（回家再许，或者说家里某个地方的名字）"));
			continue;
		}
		APlanetWorld::FGodEdit E;
		FString Where;
		if (!GodResolve(Act, E.Dir, Where)) continue;
		E.Batch = Batch;
		E.Op = Act.Op;
		E.Kind = Act.Kind;
		E.Color = Act.Color;
		E.Said = Said;
		E.Size = float(FMath::Clamp(Act.Size <= 0.0 ? 1.0 : Act.Size, 0.3, 4.0));
		E.Count = FMath::Clamp(Act.Count, 1, 40);
		E.Seed = FMath::Rand();
		E.RadiusCm = float(FMath::Max(0.0, Act.RadiusM)) * 100.f;
		if (Act.Op == TEXT("terrain"))
		{
			double H = FMath::Clamp(Act.HeightM, -20.0, 25.0);
			if (FMath::IsNearlyZero(H)) H = Act.Kind == TEXT("hill") ? 8.0 : -5.0;
			if (Act.Kind == TEXT("hill")) H = FMath::Abs(H);
			else if (Act.Kind == TEXT("lake") || Act.Kind == TEXT("pit")) H = -FMath::Abs(H);
			E.HeightCm = float(H) * 100.f;
			E.RadiusCm = FMath::Clamp(E.RadiusCm > 0.f ? E.RadiusCm : (H > 0.0 ? 1800.f : 1500.f), 300.f, 8000.f);
		}
		FString Out;
		bTried = true;
		const bool bOk = P->GodApply(E, Out);
		Done.Add(bOk ? FString::Printf(TEXT("%s：%s"), *Where, *Out) : Out);
		bEdited |= bOk;
		bGround |= bOk && Act.Op == TEXT("terrain");
	}
	if (bEdited) P->GodSave();

	// The ground moved under you: stand on it, not in it
	if (bGround && !DrivenCar && !bAway)
	{
		const FVector Ctr = P->GetPlanetCenter();
		const FVector Up = (GetActorLocation() - Ctr).GetSafeNormal();
		const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Ground = P->GetSurfacePoint(Up);
		if ((GetActorLocation() - Ctr).Size() - HalfH < (Ground - Ctr).Size() - 5.f) SetActorLocation(Ground + Up * (HalfH + 5.f), false, nullptr, ETeleportType::TeleportPhysics);
	}

	// Nothing could be done: say so instead of a cheerful "好"
	FString Reply = A.Reply.IsEmpty() ? FString(TEXT("好。")) : A.Reply;
	if (!bEdited && bTried && !bOther) Reply = TEXT("这次没改成。");
	GodLine(FString::Printf(TEXT("世界：%s%s"), *Reply, Done.Num() ? *FString::Printf(TEXT("（%s）"), *FString::Join(Done, TEXT("；"))) : TEXT("")));
	Toast(Reply);
	if (bEdited || Done.Num()) PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.45f, 0.8f);
	GodHistory.Add({ Said, Reply });
	if (GodHistory.Num() > 6) GodHistory.RemoveAt(0);
}

FString APlanetCharacter::GodContext() const
{
	const UPlanetMovementComponent* Move = GetPlanetMovement();
	const APlanetWorld* P = Move ? Move->GetHomePlanet() : nullptr;
	if (!P) return FString();
	const FVector Ctr = P->GetPlanetCenter();
	const FVector Me = GetActorLocation();
	const FVector Up = (Me - Ctr).GetSafeNormal();
	auto LatLon = [P](const FVector& Dir, double& La, double& Lo)
	{
		const FVector L = P->GetActorTransform().InverseTransformVectorNoScale(Dir);
		La = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(L.Z, -1.0, 1.0)));
		Lo = FMath::RadiansToDegrees(FMath::Atan2(L.Y, L.X));
	};
	auto Dist = [&](const FVector& WorldPos) { return FMath::Acos(FMath::Clamp(float(FVector::DotProduct((WorldPos - Ctr).GetSafeNormal(), Up)), -1.f, 1.f)) * P->GetRadius() / 100.f; };
	auto Ground = [P](const FVector& Dir) { const float H = P->GetGroundHeight(P->GetPlanetCenter() + Dir * P->GetRadius()); return H >= 0.f ? FString::Printf(TEXT("陆地，海拔 %.1f 米"), H / 100.f) : FString::Printf(TEXT("水里，水深 %.1f 米"), -H / 100.f); };

	TArray<FString> L;
	if (IsOnRocket() || (Move->GetPlanet() && Move->GetPlanet() != P))
	{
		L.Add(TEXT("玩家现在不在自己的星球上（在火箭里或别的星球上）：where=look/here/offset 改不了任何地方，只有 where=place（家里的地名）或 latlon 能改他自己的星球；时间、画风照常。"));
	}
	double La = 0, Lo = 0;
	LatLon(Up, La, Lo);
	L.Add(FString::Printf(TEXT("玩家：纬度 %.2f°，经度 %.2f°，%s%s。"), La, Lo, *Ground(Up), DrivenCar ? TEXT("，正在驾驶") : TEXT("")));
	{
		FGodAction Look;
		FVector Dir;
		FString Where;
		if (GodResolve(Look, Dir, Where)) L.Add(FString::Printf(TEXT("准星对着：%s，%s。"), *Where, *Ground(Dir)));
	}
	TArray<FString> Places;
	if (P->HasHome()) Places.Add(FString::Printf(TEXT("家门口（%.0f 米）"), Dist(P->GetHomeDoorstep())));
	FVector Dock, Facing;
	if (P->GetDockSpot(Dock, Facing)) Places.Add(FString::Printf(TEXT("码头（%.0f 米）"), Dist(Dock)));
	for (TActorIterator<APlanetWaypoint> It(GetWorld()); It; ++It)
	{
		if ((It->GetActorLocation() - Ctr).Size() > P->GetRadius() * 1.5f || It->GetPlaceName().IsEmpty()) continue;
		Places.Add(FString::Printf(TEXT("%s（%.0f 米）"), *It->GetPlaceName(), Dist(It->GetActorLocation())));
	}
	L.Add(TEXT("地名（place 可以用）：") + FString::Join(Places, TEXT("；")));
	{
		const FDateTime Local = FDateTime::UtcNow() + FTimespan::FromHours(P->GetClockUtcOffset());
		L.Add(FString::Printf(TEXT("时间：%s %02d:%02d；画风：%s。"), *P->GetClockPlaceName(), Local.GetHour(), Local.GetMinute(), P->IsToonStyle() ? TEXT("卡通") : TEXT("写实")));
	}
	const TArray<APlanetWorld::FGodEdit>& Edits = P->GetGodEdits();
	if (Edits.Num() > 0)
	{
		TArray<FString> Recent;
		int32 LastBatch = -1;
		for (int32 i = Edits.Num() - 1; i >= 0 && Recent.Num() < 5; --i)
		{
			if (Edits[i].Batch == LastBatch || Edits[i].Said.IsEmpty()) continue;
			LastBatch = Edits[i].Batch;
			Recent.Add(FString::Printf(TEXT("「%s」（离玩家 %.0f 米）"), *Edits[i].Said, Dist(Ctr + Edits[i].Dir * P->GetRadius())));
		}
		L.Add(FString::Printf(TEXT("之前让世界做过：%s。"), *FString::Join(Recent, TEXT("、"))));
	}
	return FString::Join(L, TEXT("\n"));
}
