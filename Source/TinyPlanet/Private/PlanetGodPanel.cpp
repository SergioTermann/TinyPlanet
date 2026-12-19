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
#include "PlanetRocket.h"
#include "PlanetSkyDeck.h"
#include "Dom/JsonObject.h"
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

	// ---- Directions on the home planet (Dir = unit vector from its centre) ----
	static FVector GodDirFromLatLon(const APlanetWorld* P, double LatDeg, double LonDeg)
	{
		const double La = FMath::DegreesToRadians(LatDeg), Lo = FMath::DegreesToRadians(LonDeg);
		const FVector L(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
		return P->GetActorTransform().TransformVectorNoScale(L).GetSafeNormal();
	}
	static void GodLatLon(const APlanetWorld* P, const FVector& Dir, double& La, double& Lo)
	{
		const FVector L = P->GetActorTransform().InverseTransformVectorNoScale(Dir);
		La = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(L.Z, -1.0, 1.0)));
		Lo = FMath::RadiansToDegrees(FMath::Atan2(L.Y, L.X));
	}
	/**
	 * North and east along the ground at Dir, as the minimap shows them at RefUp (where the player stands), carried
	 * over to Dir along the great circle. The home sits close to the planet's pole, where the pole's own "north"
	 * swings round within a few metres; this keeps "往北" meaning the minimap's N wherever the spot is.
	 */
	static void GodNorthEast(const APlanetWorld* P, const FVector& Dir, FVector& North, FVector& East, const FVector& RefUp = FVector::ZeroVector)
	{
		const FVector Ref = RefUp.IsNearlyZero() ? Dir : RefUp;
		FVector N0 = FVector::VectorPlaneProject(P->GetActorUpVector(), Ref).GetSafeNormal();   // as PlanetMiniMap.cpp
		if (N0.IsNearlyZero()) N0 = FVector::VectorPlaneProject(P->GetActorForwardVector(), Ref).GetSafeNormal();
		if (!Ref.Equals(Dir, 1e-5f)) N0 = FQuat::FindBetweenNormals(Ref, Dir).RotateVector(N0);
		North = FVector::VectorPlaneProject(N0, Dir).GetSafeNormal();
		East = FVector::CrossProduct(North, Dir);
	}
	/** 北 / 东北 / 东 ... for a way along the ground at Dir. */
	static FString GodCompassWord(const APlanetWorld* P, const FVector& Dir, const FVector& Way)
	{
		FVector N, E;
		GodNorthEast(P, Dir, N, E);
		const float Deg = FMath::RadiansToDegrees(FMath::Atan2(float(FVector::DotProduct(Way, E)), float(FVector::DotProduct(Way, N))));
		static const TCHAR* Words[] = { TEXT("北"), TEXT("东北"), TEXT("东"), TEXT("东南"), TEXT("南"), TEXT("西南"), TEXT("西"), TEXT("西北") };
		return Words[(FMath::RoundToInt(FMath::Fmod(Deg + 360.f, 360.f) / 45.f)) % 8];
	}
	static float GodSurfM(const APlanetWorld* P, const FVector& A, const FVector& B)
	{
		return FMath::Acos(FMath::Clamp(float(FVector::DotProduct(A, B)), -1.f, 1.f)) * P->GetRadius() / 100.f;
	}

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
	if (IsPlanetsOpen()) ClosePlanets();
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
	if (PlanetUser::IsVisiting())
	{
		GodLine(FString::Printf(TEXT("你：%s"), *Say));
		GodLine(FString::Printf(TEXT("世界：这是 %s 的星球，在这里许的愿不算数。想说什么，可以在「星球」里给主人留言。"), *PlanetUser::GetVisit().Owner));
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
	PlanetGod::Interpret(Say, GodContext(), GodHistory, bForceOffline,
		[WeakMe, Say](const PlanetGod::FAnswer& A)
		{
			if (APlanetCharacter* Me = WeakMe.Get()) Me->GodRun(Say, A);
		},
		[WeakMe](const FString& Tool, const TSharedPtr<FJsonObject>& Args)
		{
			const APlanetCharacter* Me = WeakMe.Get();
			return Me ? Me->GodTool(Tool, Args) : FString(TEXT("（玩家已经离开）"));
		},
		[WeakMe](const FString& Step)
		{
			if (APlanetCharacter* Me = WeakMe.Get()) Me->GodLine(FString::Printf(TEXT("世界：（%s……）"), *Step));
		},
		GodPlaceNames());
}

bool APlanetCharacter::GodResolve(const FGodAction& A, FVector& OutDir, FString& OutWhere) const
{
	if (!GodAnchor(A, OutDir, OutWhere)) return false;
	if (FMath::Abs(A.NorthM) < 0.5 && FMath::Abs(A.EastM) < 0.5) return true;
	const UPlanetMovementComponent* Move = GetPlanetMovement();
	const APlanetWorld* P = Move ? Move->GetHomePlanet() : nullptr;
	if (!P) return true;
	// Directions as on the minimap where you stand (away from home: at the door)
	const bool bAway = IsOnRocket() || (Move->GetPlanet() && Move->GetPlanet() != P);
	const FVector Ref = bAway && P->HasHome() ? (P->GetHomeDoorstep() - P->GetPlanetCenter()).GetSafeNormal() : (GetActorLocation() - P->GetPlanetCenter()).GetSafeNormal();
	FVector N, E;
	GodNorthEast(P, OutDir, N, E, Ref);
	const double Nm = FMath::Clamp(A.NorthM, -400.0, 400.0), Em = FMath::Clamp(A.EastM, -400.0, 400.0);
	OutDir = (OutDir * P->GetRadius() + N * float(Nm) * 100.f + E * float(Em) * 100.f).GetSafeNormal();
	TArray<FString> Parts;
	if (FMath::Abs(Nm) >= 0.5) Parts.Add(FString::Printf(TEXT("往%s %.0f 米"), Nm > 0 ? TEXT("北") : TEXT("南"), FMath::Abs(Nm)));
	if (FMath::Abs(Em) >= 0.5) Parts.Add(FString::Printf(TEXT("往%s %.0f 米"), Em > 0 ? TEXT("东") : TEXT("西"), FMath::Abs(Em)));
	OutWhere += FString::Join(Parts, TEXT("、"));
	return true;
}

bool APlanetCharacter::GodAnchor(const FGodAction& A, FVector& OutDir, FString& OutWhere) const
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
		OutDir = GodDirFromLatLon(P, A.Lat, A.Lon);
		OutWhere = FString::Printf(TEXT("纬度 %.1f°、经度 %.1f°"), A.Lat, A.Lon);
		return true;
	}
	if (W == TEXT("place") && !A.Place.IsEmpty())
	{
		const FString& N = A.Place;
		// A place the player named comes first: "家后面的小花园" is theirs, not 家
		if (const PlanetGod::FSavedPlace* Sp = PlanetGod::FindPlace(N))
		{
			OutDir = GodDirFromLatLon(P, Sp->Lat, Sp->Lon);
			OutWhere = FString::Printf(TEXT("「%s」"), *Sp->Name);
			return true;
		}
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
		if (N.Contains(TEXT("火箭")) && P->GetRocketStation())
		{
			// Beside the pad, on the side towards you
			const FVector St = P->GetRocketStation()->GetActorLocation();
			const FVector SUp = (St - Ctr).GetSafeNormal();
			FVector Away = FVector::VectorPlaneProject(Me - St, SUp).GetSafeNormal();
			if (Away.IsNearlyZero()) Away = FVector::VectorPlaneProject(FVector::ForwardVector, SUp).GetSafeNormal();
			OutDir = (St + Away * 2400.f - Ctr).GetSafeNormal();
			OutWhere = TEXT("火箭站旁边");
			return true;
		}
		if ((N.Contains(TEXT("空中平台")) || N.Contains(TEXT("升降台")) || N.Contains(TEXT("光柱"))) && P->GetSkyDeck())
		{
			const FVector Pad = P->GetSkyDeck()->GetPadGround();
			const FVector PUp = (Pad - Ctr).GetSafeNormal();
			FVector Away = FVector::VectorPlaneProject(Me - Pad, PUp).GetSafeNormal();
			if (Away.IsNearlyZero()) Away = FVector::VectorPlaneProject(FVector::ForwardVector, PUp).GetSafeNormal();
			OutDir = (Pad + Away * 1400.f - Ctr).GetSafeNormal();
			OutWhere = TEXT("空中平台的光圈旁边");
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
		// A thing by its name: the nearest one of that name on this planet (an exact name beats a partial one)
		const APlanetInteractable* Best = nullptr;
		float BestScore = TNumericLimits<float>::Max();
		for (TActorIterator<APlanetInteractable> It(GetWorld()); It; ++It)
		{
			const FString& Name = It->DisplayName;
			if (Name.IsEmpty() || !(N.Contains(Name) || Name.Contains(N))) continue;
			if ((It->GetActorLocation() - Ctr).Size() > P->GetRadius() * 1.5f) continue;   // another planet's
			const float Score = Dist((It->GetActorLocation() - Ctr).GetSafeNormal()) + (Name == N ? 0.f : 1e7f);
			if (Score < BestScore) { BestScore = Score; Best = *It; }
		}
		if (Best)
		{
			OutDir = (Best->GetActorLocation() - Ctr).GetSafeNormal();
			OutWhere = FString::Printf(TEXT("%s旁边"), *Best->DisplayName);
			return true;
		}
		// Something wished for before ("之前种的松林"): where that wish went
		const TArray<APlanetWorld::FGodEdit>& Edits = P->GetGodEdits();
		for (int32 i = Edits.Num() - 1; i >= 0; --i)
		{
			if (Edits[i].Said.IsEmpty() || !(Edits[i].Said.Contains(N) || (N.Len() >= 2 && N.Contains(Edits[i].Said)))) continue;
			OutDir = Edits[i].Dir;
			OutWhere = FString::Printf(TEXT("之前「%s」的地方"), *Edits[i].Said.Left(16));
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
		if (Act.Op == TEXT("unmark"))
		{
			bOther = true;
			Done.Add(PlanetGod::RemovePlace(Act.Kind) ? FString::Printf(TEXT("忘掉了「%s」"), *Act.Kind) : FString::Printf(TEXT("没有叫「%s」的地方"), *Act.Kind));
			continue;
		}
		if (Act.Op == TEXT("mark"))
		{
			const FString Name = Act.Kind.TrimStartAndEnd().Left(24);
			if (Name.IsEmpty()) continue;
			bOther = true;
			if (bAway && Act.Where != TEXT("place") && Act.Where != TEXT("latlon"))
			{
				Done.Add(TEXT("名字只能起在你自己的星球上（回家再起）"));
				continue;
			}
			FVector Dir;
			FString Where;
			if (!GodResolve(Act, Dir, Where)) continue;
			double La = 0.0, Lo = 0.0;
			GodLatLon(P, Dir, La, Lo);
			PlanetGod::SetPlace(Name, La, Lo);
			Done.Add(FString::Printf(TEXT("记住了：%s叫「%s」"), *Where, *Name));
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

TArray<FString> APlanetCharacter::GodPlaceNames() const
{
	TArray<FString> Names;
	for (const PlanetGod::FSavedPlace& Sp : PlanetGod::GetPlaces()) Names.Add(Sp.Name);
	for (TActorIterator<APlanetWaypoint> It(GetWorld()); It; ++It) if (!It->GetPlaceName().IsEmpty()) Names.AddUnique(It->GetPlaceName());
	Names.Append({ TEXT("家门口"), TEXT("码头"), TEXT("火箭站"), TEXT("空中平台") });
	return Names;
}

FString APlanetCharacter::GodTool(const FString& Tool, const TSharedPtr<FJsonObject>& Args) const
{
	const UPlanetMovementComponent* Move = GetPlanetMovement();
	const APlanetWorld* P = Move ? Move->GetHomePlanet() : nullptr;
	if (!P || !Args.IsValid()) return TEXT("（查不了：玩家的星球还没准备好）");
	const FVector Ctr = P->GetPlanetCenter();
	const FVector Up = (GetActorLocation() - Ctr).GetSafeNormal();
	const bool bAway = IsOnRocket() || (Move->GetPlanet() && Move->GetPlanet() != P);
	auto OnPlanet = [&](const FVector& W) { return (W - Ctr).Size() < P->GetRadius() * 1.5f; };
	// "离你 23 米，在你东北方" (from the player; away from home, from the door instead)
	const FVector From = bAway && P->HasHome() ? (P->GetHomeDoorstep() - Ctr).GetSafeNormal() : Up;
	auto FromYou = [&](const FVector& D)
	{
		const float M = GodSurfM(P, From, D);
		if (M < 3.f) return FString(bAway ? TEXT("就在家门口") : TEXT("就在你身边"));
		return FString::Printf(TEXT("离%s %.0f 米，在%s%s方"), bAway ? TEXT("家门口") : TEXT("你"), M, bAway ? TEXT("家门口") : TEXT("你"),
			*GodCompassWord(P, From, FVector::VectorPlaneProject(D - From, From).GetSafeNormal()));
	};

	if (Tool == TEXT("search") || Tool == TEXT("find"))
	{
		FString Q;
		Args->TryGetStringField(TEXT("query"), Q);
		if (Q.IsEmpty()) Args->TryGetStringField(TEXT("name"), Q);
		Q.TrimStartAndEndInline();
		auto Match = [&](const FString& Name) { return !Name.IsEmpty() && (Q.IsEmpty() || Name.Contains(Q) || (Name.Len() >= 2 && Q.Contains(Name))); };
		struct FHit { FString Name, Type; FVector Dir; int32 Count = 1; };
		TArray<FHit> Hits;
		auto AddHit = [&](const FString& Name, const TCHAR* Type, const FVector& Dir)
		{
			// The same name many times (chairs, lamps): the nearest one, and how many there are
			if (FHit* Old = Hits.FindByPredicate([&](const FHit& H) { return H.Name == Name && H.Type == Type; }))
			{
				++Old->Count;
				if (GodSurfM(P, From, Dir) < GodSurfM(P, From, Old->Dir)) Old->Dir = Dir;
				return;
			}
			Hits.Add({ Name, Type, Dir });
		};
		for (const PlanetGod::FSavedPlace& Sp : PlanetGod::GetPlaces()) if (Match(Sp.Name)) AddHit(Sp.Name, TEXT("玩家起的地名"), GodDirFromLatLon(P, Sp.Lat, Sp.Lon));
		if (P->HasHome() && (Match(TEXT("家门口")) || Match(TEXT("别墅")))) AddHit(TEXT("家门口"), TEXT("地名"), (P->GetHomeDoorstep() - Ctr).GetSafeNormal());
		FVector Dock, Facing;
		if (Match(TEXT("码头")) && P->GetDockSpot(Dock, Facing)) AddHit(TEXT("码头"), TEXT("地名"), (Dock - Ctr).GetSafeNormal());
		if (Match(TEXT("火箭站")) && P->GetRocketStation()) AddHit(TEXT("火箭站"), TEXT("地名"), (P->GetRocketStation()->GetActorLocation() - Ctr).GetSafeNormal());
		if (Match(TEXT("空中平台")) && P->GetSkyDeck()) AddHit(TEXT("空中平台"), TEXT("地名"), (P->GetSkyDeck()->GetPadGround() - Ctr).GetSafeNormal());
		for (TActorIterator<APlanetWaypoint> It(GetWorld()); It; ++It)
		{
			if (OnPlanet(It->GetActorLocation()) && Match(It->GetPlaceName())) AddHit(It->GetPlaceName(), TEXT("传送塔"), (It->GetActorLocation() - Ctr).GetSafeNormal());
		}
		if (!Q.IsEmpty())
		{
			for (TActorIterator<APlanetInteractable> It(GetWorld()); It; ++It)
			{
				if (!OnPlanet(It->GetActorLocation()) || !Match(It->DisplayName) || Cast<APlanetWaypoint>(*It)) continue;
				AddHit(It->DisplayName, TEXT("东西"), (It->GetActorLocation() - Ctr).GetSafeNormal());
			}
			int32 LastBatch = -1;
			const TArray<APlanetWorld::FGodEdit>& Edits = P->GetGodEdits();
			for (int32 i = Edits.Num() - 1; i >= 0; --i)
			{
				if (Edits[i].Batch == LastBatch || !Edits[i].Said.Contains(Q)) continue;
				LastBatch = Edits[i].Batch;
				AddHit(Edits[i].Said.Left(30), TEXT("之前许的愿"), Edits[i].Dir);
			}
		}
		if (Hits.Num() == 0) return FString::Printf(TEXT("玩家的星球上没找到叫「%s」的地方或东西。"), *Q);
		Hits.Sort([&](const FHit& A, const FHit& B) { return GodSurfM(P, From, A.Dir) < GodSurfM(P, From, B.Dir); });
		TArray<FString> Lines;
		for (int32 i = 0; i < Hits.Num() && i < 8; ++i)
		{
			const FHit& H = Hits[i];
			double La = 0.0, Lo = 0.0;
			GodLatLon(P, H.Dir, La, Lo);
			const FString Many = H.Count > 1 ? FString::Printf(TEXT("（共 %d 个，这是最近的）"), H.Count) : FString();
			const FString Use = H.Type == FString(TEXT("之前许的愿"))
				? FString::Printf(TEXT("用 where=latlon, lat=%.3f, lon=%.3f"), La, Lo)
				: FString::Printf(TEXT("用 where=place, place=%s"), *H.Name);
			Lines.Add(FString::Printf(TEXT("- %s（%s）%s：%s，纬度 %.3f°，经度 %.3f°。%s"), *H.Name, *H.Type, *Many, *FromYou(H.Dir), La, Lo, *Use));
		}
		if (Hits.Num() > 8) Lines.Add(FString::Printf(TEXT("……还有 %d 个更远的"), Hits.Num() - 8));
		return FString::Join(Lines, TEXT("\n"));
	}

	if (Tool == TEXT("look"))
	{
		FGodAction A;
		PlanetGod::ReadWhere(Args, A);
		double RadiusM = 10.0;
		Args->TryGetNumberField(TEXT("radius_m"), RadiusM);
		RadiusM = FMath::Clamp(RadiusM, 2.0, 60.0);
		if (bAway && A.Where != TEXT("place") && A.Where != TEXT("latlon")) return TEXT("玩家不在自己的星球上，只能看家里的地名或经纬度。");
		FVector Dir;
		FString Where;
		if (!GodResolve(A, Dir, Where)) return TEXT("找不到这个地点。");
		double La = 0.0, Lo = 0.0;
		GodLatLon(P, Dir, La, Lo);
		TArray<FString> Lines;
		Lines.Add(FString::Printf(TEXT("地点：%s，%s，纬度 %.3f°，经度 %.3f°。"), *Where, *FromYou(Dir), La, Lo));
		const float H = P->GetGroundHeight(Ctr + Dir * P->GetRadius());
		const APlanetWorld::FGodCount N = P->GodCount(Dir, float(RadiusM) * 100.f);
		if (H < 0.f) Lines.Add(FString::Printf(TEXT("地面：在水里，水深 %.1f 米（树、石头、东西放不下，会挪到附近岸上；可以堆山把它填起来）。"), -H / 100.f));
		else Lines.Add(FString::Printf(TEXT("地面：陆地，海拔 %.1f 米，%s。"), H / 100.f, N.Slope > 0.45f ? TEXT("很陡") : N.Slope > 0.2f ? TEXT("有点坡") : TEXT("平地")));
		TArray<FString> Has;
		if (N.Trees) Has.Add(FString::Printf(TEXT("树 %d 棵"), N.Trees));
		if (N.Bushes) Has.Add(FString::Printf(TEXT("灌木 %d 丛"), N.Bushes));
		if (N.Rocks) Has.Add(FString::Printf(TEXT("石头 %d 块"), N.Rocks));
		if (N.Flowers) Has.Add(FString::Printf(TEXT("花 %d 朵"), N.Flowers));
		if (N.Made) Has.Add(FString::Printf(TEXT("之前造的东西 %d 个"), N.Made));
		if (N.Lamps) Has.Add(FString::Printf(TEXT("路灯 %d 盏"), N.Lamps));
		TMap<FString, int32> Named;
		for (TActorIterator<APlanetInteractable> It(GetWorld()); It; ++It)
		{
			if (It->DisplayName.IsEmpty() || !OnPlanet(It->GetActorLocation())) continue;
			if (GodSurfM(P, Dir, (It->GetActorLocation() - Ctr).GetSafeNormal()) < RadiusM) Named.FindOrAdd(It->DisplayName)++;
		}
		Named.ValueSort([](int32 A2, int32 B2) { return A2 > B2; });
		int32 Shown = 0;
		for (const TPair<FString, int32>& KV : Named)
		{
			if (++Shown > 8) break;
			Has.Add(KV.Value > 1 ? FString::Printf(TEXT("%s %d 个"), *KV.Key, KV.Value) : KV.Key);
		}
		Lines.Add(FString::Printf(TEXT("%.0f 米内：%s。"), RadiusM, Has.Num() ? *FString::Join(Has, TEXT("、")) : TEXT("空地，什么也没有")));
		if (N.bNearHome) Lines.Add(TEXT("挨着别墅：树和东西放不下，地形也不能改，会自动往外挪。"));
		if (N.bNearDock) Lines.Add(TEXT("挨着码头：东西会自动往外挪。"));
		for (const PlanetGod::FSavedPlace& Sp : PlanetGod::GetPlaces())
		{
			const float M = GodSurfM(P, Dir, GodDirFromLatLon(P, Sp.Lat, Sp.Lon));
			if (M < RadiusM + 20.0) Lines.Add(FString::Printf(TEXT("离玩家起名的「%s」%.0f 米。"), *Sp.Name, M));
		}
		return FString::Join(Lines, TEXT("\n"));
	}
	return FString::Printf(TEXT("没有「%s」这个查询，只有 search 和 look。"), *Tool);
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
	{
		FVector O, D;
		GetAim(O, D);
		FVector Fwd = FVector::VectorPlaneProject(D, Up).GetSafeNormal();
		if (Fwd.IsNearlyZero()) Fwd = FVector::VectorPlaneProject(GetActorForwardVector(), Up).GetSafeNormal();
		L.Add(FString::Printf(TEXT("玩家：纬度 %.2f°，经度 %.2f°，%s，面朝%s%s。"), La, Lo, *Ground(Up), *GodCompassWord(P, Up, Fwd), DrivenCar ? TEXT("，正在驾驶") : TEXT("")));
	}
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
	if (const APlanetRocketStation* St = P->GetRocketStation()) Places.Add(FString::Printf(TEXT("火箭站（%.0f 米）"), Dist(St->GetActorLocation())));
	if (const APlanetSkyDeck* Deck = P->GetSkyDeck()) Places.Add(FString::Printf(TEXT("空中平台（%.0f 米）"), Dist(Deck->GetPadGround())));
	L.Add(TEXT("地名（place 可以用）：") + FString::Join(Places, TEXT("；")));
	{
		TArray<FString> Mine;
		for (const PlanetGod::FSavedPlace& Sp : PlanetGod::GetPlaces())
		{
			const FVector D = GodDirFromLatLon(P, Sp.Lat, Sp.Lon);
			Mine.Add(FString::Printf(TEXT("%s（%.0f 米，在玩家%s方）"), *Sp.Name, GodSurfM(P, Up, D), *GodCompassWord(P, Up, FVector::VectorPlaneProject(D - Up, Up).GetSafeNormal())));
		}
		if (Mine.Num()) L.Add(TEXT("玩家起过名字的地方（place 可以用）：") + FString::Join(Mine, TEXT("；")));
	}
	L.Add(TEXT("星球上还有很多叫得出名字的东西（秋千、长椅、备忘屏、灯、车……），不在上面的名字用 search 找。"));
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
