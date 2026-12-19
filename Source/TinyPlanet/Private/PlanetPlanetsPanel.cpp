// 星球 (I, or 菜单 → 星球 on a phone): the player's planets, playing online, visiting other people, the guestbook.
//
//   我的星球  every planet of theirs (go to one, make a new one, rename the one they're on) and the online sign-in
//   拜访      look someone up, ask to visit one of their planets, go once they've said yes
//   申请      who asked to come (yes / no / take a yes back) and what became of their own requests
//   留言簿    the guestbook of the planet they're on (theirs, or the one they're visiting: write in it there)
//
// The planet list lives in PlanetUser (Planets.json), the server's client in PlanetOnline. Going to a planet,
// visiting one or coming home builds the level again (like logging in).

#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetOnline.h"
#include "PlanetPlayerController.h"
#include "PlanetUser.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace PlanetPlanetsDetail
{
	// The look of the user settings: a dark card, see-through buttons, the chosen one in gold
	static const FLinearColor Ink(0.02f, 0.025f, 0.035f);
	static const FLinearColor White(0.95f, 0.96f, 0.98f);
	static const FLinearColor Soft(0.72f, 0.77f, 0.86f);
	static const FLinearColor Plain(1.f, 1.f, 1.f, 0.10f);
	static const FLinearColor Accent(1.f, 0.64f, 0.15f, 1.f);
	static const FLinearColor Gold(1.f, 0.86f, 0.55f);
	static const FLinearColor Good(0.6f, 0.9f, 0.7f);
	static const FLinearColor Bad(1.f, 0.55f, 0.5f);

	static TSharedRef<SWidget> Btn(const FString& Label, TFunction<void()> OnClick, bool bAccent = false, TFunction<bool()> bOn = nullptr)
	{
		return SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
			.ContentPadding(FMargin(0.f))
			.ClickMethod(EButtonClickMethod::MouseDown)
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
				.BorderBackgroundColor_Lambda([bOn, bAccent]() { return (bOn ? bOn() : bAccent) ? Accent : Plain; })
				.Padding(FMargin(14.f, 6.f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
					.ColorAndOpacity_Lambda([bOn, bAccent]() { return FSlateColor((bOn ? bOn() : bAccent) ? Ink : White); })
				]
			];
	}

	static TSharedRef<SWidget> Words(const FString& Text, float Size = 13.f, FLinearColor Color = White, bool bBold = false)
	{
		return SNew(STextBlock)
			.Text(FText::FromString(Text))
			.AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size))
			.ColorAndOpacity(Color);
	}

	static FString StatusWord(const FString& S)
	{
		if (S == TEXT("pending")) return TEXT("等主人同意");
		if (S == TEXT("approved")) return TEXT("主人同意了");
		if (S == TEXT("denied")) return TEXT("主人没同意");
		if (S == TEXT("mine")) return TEXT("你自己的");
		return FString();
	}
}

using namespace PlanetPlanetsDetail;

void APlanetCharacter::TogglePlanets()
{
	if (IsPlanetsOpen()) ClosePlanets();
	else OpenPlanets();
}

void APlanetCharacter::SetPlanetsTab(int32 Tab)
{
	PlanetsTab = FMath::Clamp(Tab, 0, 3);
	PlanetsStatus.Reset();
	if (PlanetsTab == 2) PlanetOnline::Refresh([WeakMe = TWeakObjectPtr<APlanetCharacter>(this)]() { if (WeakMe.IsValid()) WeakMe->bPlanetsDirty = true; });
	if (PlanetsTab == 3) LoadPlanetNotes();
	bPlanetsDirty = true;
}

void APlanetCharacter::OpenPlanets()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!PC || !VC || IsPlanetsOpen() || IsLoginOpen()) return;
	if (IsGodOpen()) CloseGod();
	if (IsSettingsOpen()) CloseSettings();
	if (Board.IsValid()) StopWriting();
	if (bClockPanel) ToggleClockPanel();
	if (bMapOpen) ToggleMap();
	PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.5f);
	PlanetsStatus.Reset();
	PlanetsServerText = PlanetOnline::GetServer();
	PlanetsPassword.Reset();

	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	auto Close = [WeakMe]() { if (WeakMe.IsValid()) WeakMe->bPlanetsClose = true; };
	auto Tab = [WeakMe](int32 T) { if (WeakMe.IsValid()) WeakMe->SetPlanetsTab(T); };
	auto IsTab = [WeakMe](int32 T) { return [WeakMe, T]() { return WeakMe.IsValid() && WeakMe->PlanetsTab == T; }; };

	TSharedRef<SWidget> Box = SNew(SBox)
	.HAlign(HAlign_Center)
	.VAlign(bTouch ? VAlign_Top : VAlign_Center)
	.Padding(bTouch ? FMargin(0.f, 96.f, 0.f, 0.f) : FMargin(0.f))
	[
		SNew(SBox)
		.WidthOverride(860.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.009f, 0.012f, 0.021f, 0.95f))
			.Padding(FMargin(18.f))
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				// Title and close
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 10.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([]()
						{
							const PlanetUser::FPlanet P = PlanetUser::CurrentPlanet();
							return FText::FromString(PlanetUser::IsVisiting()
								? FString::Printf(TEXT("星球 · 在 %s 的「%s」做客"), *PlanetUser::GetVisit().Owner, *P.Name)
								: FString::Printf(TEXT("星球 · %s · 现在在「%s」"), *PlanetUser::GetName(), *P.Name));
						})
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 16))
						.ColorAndOpacity(Gold)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Btn(TEXT("关闭"), Close)
					]
				]
				// Tabs
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 12.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Btn(TEXT("我的星球"), [Tab]() { Tab(0); }, false, IsTab(0)) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Btn(TEXT("拜访别人"), [Tab]() { Tab(1); }, false, IsTab(1)) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[
						SNew(SButton)
						.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
						.ContentPadding(FMargin(0.f))
						.ClickMethod(EButtonClickMethod::MouseDown)
						.OnClicked_Lambda([Tab]() { Tab(2); return FReply::Handled(); })
						[
							SNew(SBorder)
							.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
							.BorderBackgroundColor_Lambda([WeakMe]() { return WeakMe.IsValid() && WeakMe->PlanetsTab == 2 ? Accent : Plain; })
							.Padding(FMargin(14.f, 6.f))
							[
								SNew(STextBlock)
								.Text_Lambda([]()
								{
									const int32 N = PlanetOnline::PendingCount();
									return FText::FromString(N > 0 ? FString::Printf(TEXT("申请（%d）"), N) : FString(TEXT("申请")));
								})
								.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
								.ColorAndOpacity_Lambda([WeakMe]() { return FSlateColor(WeakMe.IsValid() && WeakMe->PlanetsTab == 2 ? Ink : White); })
							]
						]
					]
					+ SHorizontalBox::Slot().AutoWidth() [ Btn(TEXT("留言簿"), [Tab]() { Tab(3); }, false, IsTab(3)) ]
				]
				// The tab's content (built again whenever something changes)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox)
					.MaxDesiredHeight(bTouch ? 300.f : 480.f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(PlanetsBody, SVerticalBox)
						]
					]
				]
				// What just happened
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 10.f, 0.f, 0.f))
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
					.Text_Lambda([WeakMe]()
					{
						if (!WeakMe.IsValid()) return FText::GetEmpty();
						if (WeakMe->bPlanetsVisiting) return FText::FromString(TEXT("正在下载星球……"));
						if (PlanetOnline::IsBusy() && WeakMe->PlanetsStatus.IsEmpty()) return FText::FromString(TEXT("……"));
						return FText::FromString(WeakMe->PlanetsStatus);
					})
					.ColorAndOpacity(Good)
				]
			]
		]
	];

	if (bTouch)
	{
		PlanetsRoot = Box;   // taps outside still reach the touch controls ("返回" closes it)
	}
	else
	{
		SAssignNew(PlanetsRoot, SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.35f))
			.OnMouseButtonDown_Lambda([Close](const FGeometry&, const FPointerEvent&) { Close(); return FReply::Handled(); })
		]
		+ SOverlay::Slot()
		[
			Box
		];
	}
	VC->AddViewportWidgetContent(PlanetsRoot.ToSharedRef(), 61);
	bPlanetsClose = false;
	RebuildPlanets();
	PlanetOnline::Refresh([WeakMe]() { if (WeakMe.IsValid()) WeakMe->bPlanetsDirty = true; });

	if (bTouch)
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
	else
	{
		FInputModeUIOnly Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	PC->bShowMouseCursor = true;
}

void APlanetCharacter::ClosePlanets()
{
	bPlanetsClose = false;
	if (!PlanetsRoot.IsValid()) return;
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) VC->RemoveViewportWidgetContent(PlanetsRoot.ToSharedRef());
	PlanetsRoot.Reset();
	PlanetsBody.Reset();
	PlanetsPassword.Reset();
	PlanetAudio::Play2D(this, TEXT("UIClose"), 0.4f);
	SetCursorMode(IsPanelOpen());
}

void APlanetCharacter::TickPlanets()
{
	if (!IsPlanetsOpen()) return;
	if (bPlanetsClose) { ClosePlanets(); return; }
	if (bPlanetsDirty) RebuildPlanets();
}

void APlanetCharacter::LoadPlanetNotes()
{
	if (!PlanetOnline::IsSignedIn()) { PlanetsNotes.Reset(); return; }
	FString Owner, Pid;
	if (PlanetUser::IsVisiting()) { Owner = PlanetUser::GetVisit().Owner; Pid = PlanetUser::GetVisit().Pid; }
	else { Owner = PlanetUser::GetName(); Pid = PlanetUser::CurrentPlanet().Id; }
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const FString For = Owner + TEXT("/") + Pid;
	PlanetOnline::GetNotes(Owner, Pid, [WeakMe, For](bool bOk, const FString& Why, const TArray<PlanetOnline::FNote>& Notes)
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me) return;
		Me->PlanetsNotesFor = For;
		if (bOk) Me->PlanetsNotes = Notes;
		else
		{
			Me->PlanetsNotes.Reset();
			// a planet that was never uploaded has no guestbook yet: say so plainly
			Me->PlanetsStatus = Why.Contains(TEXT("没有这颗星球")) ? FString(TEXT("这颗星球还没传到服务器（联机后一会儿就传上去了）。")) : Why;
		}
		Me->bPlanetsDirty = true;
	});
}

bool APlanetCharacter::GoToPlanet(const FString& Id)
{
	if (ReloadAt > 0.0) return false;
	const bool bWasVisiting = PlanetUser::IsVisiting();
	if (!bWasVisiting && PlanetUser::CurrentPlanet().Id == Id) return false;
	if (!PlanetUser::SetCurrentPlanet(Id)) return false;
	if (Board.IsValid()) StopWriting();
	PlanetUser::SetNote(FString::Printf(TEXT("到了「%s」"), *PlanetUser::CurrentPlanet().Name));
	ReloadAt = FPlatformTime::Seconds() + 0.2;   // (TickLogin builds the level again)
	bPlanetsClose = true;
	return true;
}

void APlanetCharacter::LeaveVisit()
{
	if (!PlanetUser::IsVisiting() || ReloadAt > 0.0) return;
	PlanetUser::EndVisit();
	PlanetUser::SetNote(FString::Printf(TEXT("回到了你的「%s」"), *PlanetUser::CurrentPlanet().Name));
	ReloadAt = FPlatformTime::Seconds() + 0.2;
	bPlanetsClose = true;
}

void APlanetCharacter::VisitPlanet(const FString& Owner, const FString& Pid)
{
	if (bPlanetsVisiting || ReloadAt > 0.0) return;
	bPlanetsVisiting = true;
	PlanetsStatus.Reset();
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	PlanetOnline::Download(Owner, Pid, [WeakMe](bool bOk, const FString& Why, const PlanetUser::FVisit& V)
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me) return;
		Me->bPlanetsVisiting = false;
		if (!bOk) { Me->PlanetsStatus = Why; Me->bPlanetsDirty = true; return; }
		if (Me->Board.IsValid()) Me->StopWriting();
		PlanetUser::BeginVisit(V);
		PlanetUser::SetNote(FString::Printf(TEXT("欢迎来到 %s 的「%s」。这里只能看看，不能许愿；想说什么，在「星球 → 留言簿」给主人留言。"), *V.Owner, *V.Name));
		Me->ReloadAt = FPlatformTime::Seconds() + 0.2;
		Me->bPlanetsClose = true;
	});
}

void APlanetCharacter::RebuildPlanets()
{
	bPlanetsDirty = false;
	if (!PlanetsBody.IsValid()) return;
	PlanetsBody->ClearChildren();
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	auto Status = [WeakMe](const FString& S) { if (WeakMe.IsValid()) { WeakMe->PlanetsStatus = S; WeakMe->bPlanetsDirty = true; } };
	auto Dirty = [WeakMe]() { if (WeakMe.IsValid()) WeakMe->bPlanetsDirty = true; };

	// A text box that keeps what is typed in one of the panel's strings (so building the panel again keeps it)
	auto Field = [WeakMe](FString APlanetCharacter::* Member, const TCHAR* Hint, bool bPassword = false) -> TSharedRef<SWidget>
	{
		const APlanetCharacter* Me = WeakMe.Get();
		return SNew(SEditableTextBox)
			.Text(FText::FromString(Me ? Me->*Member : FString()))
			.HintText(FText::FromString(Hint))
			.IsPassword(bPassword)
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14))
			.OnTextChanged_Lambda([WeakMe, Member](const FText& T) { if (APlanetCharacter* M = WeakMe.Get()) M->*Member = T.ToString(); });
	};
	auto Add = [this](const TSharedRef<SWidget>& W, float Below = 8.f)
	{
		PlanetsBody->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, Below))[ W ];
	};
	// One line: words on the left, buttons on the right
	auto Row = [](const FString& Text, FLinearColor Color, TArray<TSharedRef<SWidget>> Buttons) -> TSharedRef<SWidget>
	{
		TSharedRef<SHorizontalBox> H = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 10.f, 0.f)) [ Words(Text, 14.f, Color) ];
		for (const TSharedRef<SWidget>& B : Buttons) H->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(6.f, 0.f, 0.f, 0.f))[ B ];
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(1.f, 1.f, 1.f, 0.04f))
			.Padding(FMargin(10.f, 6.f))
			[ H ];
	};
	auto NeedOnline = [&Add]()
	{
		Add(Words(TEXT("要先联机：在「我的星球」最下面填服务器地址和联机密码。"), 14.f, Soft));
	};
	const bool bOnline = PlanetOnline::IsSignedIn();
	const bool bVisiting = PlanetUser::IsVisiting();

	if (bVisiting)
	{
		const PlanetUser::FVisit V = PlanetUser::GetVisit();
		Add(Row(FString::Printf(TEXT("你在 %s 的「%s」做客：只能看看，不能许愿，也不能在板子上写字。"), *V.Owner, *V.Name), Gold,
			{ Btn(TEXT("回家"), [WeakMe]() { if (WeakMe.IsValid()) WeakMe->LeaveVisit(); }, true) }), 12.f);
	}

	if (PlanetsTab == 0)
	{
		// ---- My planets ----
		Add(Words(TEXT("我的星球"), 14.f, Gold, true), 6.f);
		const PlanetUser::FPlanet Cur = PlanetUser::CurrentPlanet();
		for (const PlanetUser::FPlanet& P : PlanetUser::GetPlanets())
		{
			const bool bHere = !bVisiting && P.Id == Cur.Id;
			const FString Id = P.Id;
			TArray<TSharedRef<SWidget>> Btns;
			if (!bHere) Btns.Add(Btn(TEXT("去这颗"), [WeakMe, Id]() { if (WeakMe.IsValid()) WeakMe->GoToPlanet(Id); }, true));
			Add(Row(FString::Printf(TEXT("%s%s  · #%d%s"), bHere ? TEXT("● ") : TEXT(""), *P.Name, P.Seed, bHere ? TEXT("  （你在这儿）") : TEXT("")),
				bHere ? Gold : White, Btns), 4.f);
		}
		Add(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Field(&APlanetCharacter::PlanetsNewName, TEXT("星球的名字，比如：海边小岛")) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
			[
				Btn(TEXT("新建星球"), [WeakMe, Status]()
				{
					APlanetCharacter* Me = WeakMe.Get();
					if (!Me) return;
					PlanetUser::FPlanet P;
					FString Why;
					if (!PlanetUser::AddPlanet(Me->PlanetsNewName, P, Why)) { Status(Why); return; }
					Me->PlanetsNewName.Reset();
					Status(FString::Printf(TEXT("「%s」长出来了（#%d）。点「去这颗」过去。"), *P.Name, P.Seed));
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Btn(TEXT("给现在这颗改名"), [WeakMe, Status]()
				{
					APlanetCharacter* Me = WeakMe.Get();
					if (!Me) return;
					if (PlanetUser::IsVisiting()) { Status(TEXT("这是别人的星球，不能改名。")); return; }
					FString Why;
					if (!PlanetUser::RenamePlanet(PlanetUser::CurrentPlanet().Id, Me->PlanetsNewName, Why)) { Status(Why); return; }
					Me->PlanetsNewName.Reset();
					Status(FString::Printf(TEXT("改名叫「%s」了。"), *PlanetUser::CurrentPlanet().Name));
				})
			], 16.f);

		// ---- Online ----
		Add(Words(TEXT("联机"), 14.f, Gold, true), 4.f);
		Add(Words(bOnline
			? FString::Printf(TEXT("%s。你的星球列表（名字、种子和许愿改过的地方）会传到服务器；别人只看得到星球的名字，要来得先申请，你同意了才行。备忘录、照片和设置不会上传。"), *PlanetOnline::GetStatus())
			: FString(TEXT("联机后，你的星球会出现在服务器上：别人能申请来拜访，你也能去别人的星球。名字就是你现在的名字，再设一个联机密码（至少 4 位）。服务器在你的电脑上运行（python3 Server/tinyplanet_server.py），手机要填电脑的局域网地址。")),
			12.5f, Soft), 6.f);
		if (!bOnline && !PlanetOnline::GetStatus().IsEmpty()) Add(Words(PlanetOnline::GetStatus(), 12.5f, Bad), 6.f);
		Add(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Field(&APlanetCharacter::PlanetsServerText, TEXT("服务器地址，比如 http://192.168.1.5:8790")) ]
			+ SHorizontalBox::Slot().FillWidth(0.6f).Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Field(&APlanetCharacter::PlanetsPassword, TEXT("联机密码"), true) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
			[
				Btn(bOnline ? TEXT("重新登录") : TEXT("联机"), [WeakMe, Status]()
				{
					APlanetCharacter* Me = WeakMe.Get();
					if (!Me) return;
					FString Why;
					if (!PlanetOnline::SetServer(Me->PlanetsServerText, Why)) { Status(Why); return; }
					Me->PlanetsServerText = PlanetOnline::GetServer();
					const FString Pass = Me->PlanetsPassword;
					Me->PlanetsPassword.Reset();
					if (Pass.Len() < 4) { Status(TEXT("联机密码至少 4 位。")); return; }
					Status(TEXT("正在联机……"));
					PlanetOnline::SignIn(Pass, true, [Status](const PlanetOnline::FResult& R)
					{
						Status(R.bOk ? PlanetOnline::GetStatus() + TEXT("。星球列表正在传上去。") : R.Error);
						if (R.bOk) PlanetOnline::UploadAll();
					});
				}, !bOnline)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Btn(TEXT("断开"), [Status]() { PlanetOnline::SignOut(); Status(TEXT("断开了。星球都还在这台设备上。")); })
			]);
	}
	else if (PlanetsTab == 1)
	{
		// ---- Visit someone ----
		if (!bOnline) { NeedOnline(); return; }
		Add(Words(TEXT("找一个人，看看他们有哪些星球；想去哪颗就申请，主人同意了才能去。"), 13.f, Soft), 6.f);
		auto Find = [WeakMe, Status]()
		{
			APlanetCharacter* Me = WeakMe.Get();
			if (!Me) return;
			PlanetOnline::FindPlayer(Me->PlanetsWho, [WeakMe, Status](bool bOk, const FString& Why, const FString& Owner, const TArray<PlanetOnline::FTheirPlanet>& List)
			{
				APlanetCharacter* M = WeakMe.Get();
				if (!M) return;
				M->PlanetsFoundOwner = bOk ? Owner : FString();
				M->PlanetsFound = List;
				Status(bOk ? (List.Num() ? FString() : FString::Printf(TEXT("%s 还没有传上来的星球。"), *Owner)) : Why);
			});
		};
		Add(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Field(&APlanetCharacter::PlanetsWho, TEXT("对方的名字")) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Btn(TEXT("找"), Find, true) ], 6.f);
		Add(Field(&APlanetCharacter::PlanetsMessage, TEXT("想对主人说的话（申请时一起发过去，可以不写）")), 10.f);
		if (!PlanetsFoundOwner.IsEmpty())
		{
			Add(Words(FString::Printf(TEXT("%s 的星球"), *PlanetsFoundOwner), 14.f, Gold, true), 4.f);
			const FString Owner = PlanetsFoundOwner;
			for (const PlanetOnline::FTheirPlanet& P : PlanetsFound)
			{
				const FString Pid = P.Pid;
				const int32 Vid = P.VisitId;
				auto Ask = [WeakMe, Status, Owner, Pid, Find]()
				{
					APlanetCharacter* Me = WeakMe.Get();
					if (!Me) return;
					PlanetOnline::RequestVisit(Owner, Pid, Me->PlanetsMessage, [Status, Find](const PlanetOnline::FResult& R)
					{
						Status(R.bOk ? FString(TEXT("申请发出去了，等主人同意。")) : R.Error);
						Find();
					});
				};
				TArray<TSharedRef<SWidget>> Btns;
				if (P.Status == TEXT("approved")) Btns.Add(Btn(TEXT("去拜访"), [WeakMe, Owner, Pid]() { if (WeakMe.IsValid()) WeakMe->VisitPlanet(Owner, Pid); }, true));
				else if (P.Status == TEXT("pending")) Btns.Add(Btn(TEXT("撤回"), [Status, Vid, Find]()
				{
					PlanetOnline::Decide(Vid, TEXT("cancel"), [Status, Find](const PlanetOnline::FResult& R) { Status(R.bOk ? FString(TEXT("撤回了。")) : R.Error); Find(); });
				}));
				else if (P.Status != TEXT("mine")) Btns.Add(Btn(P.Status == TEXT("denied") ? TEXT("再申请") : TEXT("申请拜访"), Ask, true));
				const FString Word = StatusWord(P.Status);
				Add(Row(Word.IsEmpty() ? P.Name : FString::Printf(TEXT("%s  · %s"), *P.Name, *Word), White, Btns), 4.f);
			}
		}
		// Every planet someone has said yes to
		bool bHead = false;
		for (const PlanetOnline::FRequest& R : PlanetOnline::Outgoing())
		{
			if (R.Status != TEXT("approved")) continue;
			if (!bHead) { Add(Words(TEXT("可以去的星球"), 14.f, Gold, true), 4.f); bHead = true; }
			const FString Owner = R.Who, Pid = R.Pid;
			Add(Row(FString::Printf(TEXT("%s 的「%s」"), *R.Who, *R.Planet), White,
				{ Btn(TEXT("去拜访"), [WeakMe, Owner, Pid]() { if (WeakMe.IsValid()) WeakMe->VisitPlanet(Owner, Pid); }, true) }), 4.f);
		}
	}
	else if (PlanetsTab == 2)
	{
		// ---- Requests ----
		if (!bOnline) { NeedOnline(); return; }
		auto Answer = [Status](int32 Vid, const TCHAR* Action, const FString& Done)
		{
			PlanetOnline::Decide(Vid, Action, [Status, Done](const PlanetOnline::FResult& R) { Status(R.bOk ? Done : R.Error); });
		};
		Add(Words(TEXT("想来你星球的人"), 14.f, Gold, true), 4.f);
		int32 N = 0;
		for (const PlanetOnline::FRequest& R : PlanetOnline::Incoming())
		{
			const int32 Vid = R.Id;
			const FString Who = R.Who, Planet = R.Planet;
			if (R.Status == TEXT("pending"))
			{
				Add(Row(FString::Printf(TEXT("%s 想去你的「%s」%s"), *R.Who, *R.Planet, R.Message.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("：%s"), *R.Message)), White,
					{ Btn(TEXT("同意"), [Answer, Vid, Who, Planet]() { Answer(Vid, TEXT("approve"), FString::Printf(TEXT("同意了：%s 可以来「%s」了。"), *Who, *Planet)); }, true),
					  Btn(TEXT("拒绝"), [Answer, Vid]() { Answer(Vid, TEXT("deny"), TEXT("拒绝了。")); }) }), 4.f);
			}
			else if (R.Status == TEXT("approved"))
			{
				Add(Row(FString::Printf(TEXT("%s 可以来你的「%s」"), *R.Who, *R.Planet), Soft,
					{ Btn(TEXT("不让来了"), [Answer, Vid, Who]() { Answer(Vid, TEXT("revoke"), FString::Printf(TEXT("%s 不能再来了。"), *Who)); }) }), 4.f);
			}
			else continue;
			++N;
		}
		if (N == 0) Add(Words(TEXT("还没有人申请。"), 13.f, Soft), 8.f);
		Add(Words(TEXT("你发出的申请"), 14.f, Gold, true), 4.f);
		if (PlanetOnline::Outgoing().Num() == 0) Add(Words(TEXT("还没申请过（在「拜访别人」里找人）。"), 13.f, Soft));
		for (const PlanetOnline::FRequest& R : PlanetOnline::Outgoing())
		{
			const FString Owner = R.Who, Pid = R.Pid;
			const int32 Vid = R.Id;
			TArray<TSharedRef<SWidget>> Btns;
			if (R.Status == TEXT("approved")) Btns.Add(Btn(TEXT("去拜访"), [WeakMe, Owner, Pid]() { if (WeakMe.IsValid()) WeakMe->VisitPlanet(Owner, Pid); }, true));
			if (R.Status == TEXT("pending")) Btns.Add(Btn(TEXT("撤回"), [Answer, Vid]() { Answer(Vid, TEXT("cancel"), TEXT("撤回了。")); }));
			Add(Row(FString::Printf(TEXT("%s 的「%s」 · %s"), *R.Who, *R.Planet, *StatusWord(R.Status)), White, Btns), 4.f);
		}
		Add(Btn(TEXT("刷新"), [Dirty]() { PlanetOnline::Refresh(Dirty); }), 0.f);
	}
	else
	{
		// ---- Guestbook ----
		if (!bOnline) { NeedOnline(); return; }
		const FString Of = bVisiting ? FString::Printf(TEXT("%s 的「%s」"), *PlanetUser::GetVisit().Owner, *PlanetUser::CurrentPlanet().Name)
			: FString::Printf(TEXT("你的「%s」"), *PlanetUser::CurrentPlanet().Name);
		Add(Words(FString::Printf(TEXT("%s的留言簿"), *Of), 14.f, Gold, true), 6.f);
		if (bVisiting)
		{
			Add(SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 8.f, 0.f)) [ Field(&APlanetCharacter::PlanetsNoteText, TEXT("给主人留一句话（最多 300 字）")) ]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Btn(TEXT("留言"), [WeakMe, Status]()
					{
						APlanetCharacter* Me = WeakMe.Get();
						if (!Me) return;
						const PlanetUser::FVisit V = PlanetUser::GetVisit();
						const FString Text = Me->PlanetsNoteText.TrimStartAndEnd();
						if (Text.IsEmpty()) { Status(TEXT("先写点什么。")); return; }
						PlanetOnline::AddNote(V.Owner, V.Pid, Text, [WeakMe, Status](const PlanetOnline::FResult& R)
						{
							if (APlanetCharacter* M = WeakMe.Get())
							{
								if (R.bOk) M->PlanetsNoteText.Reset();
								M->LoadPlanetNotes();
							}
							Status(R.bOk ? FString(TEXT("留好了，主人下次上线会看到。")) : R.Error);
						});
					}, true)
				], 10.f);
		}
		if (PlanetsNotes.Num() == 0) Add(Words(TEXT("还没有留言。"), 13.f, Soft), 8.f);
		for (const PlanetOnline::FNote& N : PlanetsNotes)
		{
			const FString When = FDateTime::FromUnixTimestamp(int64(N.Created)).ToString(TEXT("%Y-%m-%d %H:%M"));
			Add(Row(FString::Printf(TEXT("%s：%s"), *N.Author, *N.Text), White, { Words(When + TEXT(" UTC"), 11.f, Soft) }), 4.f);
		}
		Add(Btn(TEXT("刷新"), [WeakMe]() { if (WeakMe.IsValid()) WeakMe->LoadPlanetNotes(); }), 0.f);
	}
}
