// The user settings (O, or 菜单 → 用户设置 on a phone): every player has their own. Which model understands the wishes
// (硅基流动 / Claude / none), the key and the model name, a connection test, and the sound, the look and switching
// user. The model settings live in Saved/Users/<id>/AiSettings.json (PlanetGod.cpp), on this device only.

#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetGod.h"
#include "PlanetMovementComponent.h"
#include "PlanetPlayerController.h"
#include "PlanetUser.h"
#include "PlanetWorld.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace PlanetSettingsDetail
{
	// Same look as the touch "more" card: a dark card, see-through tiles with white text, the chosen one in gold
	static const FLinearColor SetInk(0.02f, 0.025f, 0.035f);
	static const FLinearColor SetWhite(0.95f, 0.96f, 0.98f);
	static const FLinearColor SetPlain(1.f, 1.f, 1.f, 0.10f);
	static const FLinearColor SetAccent(1.f, 0.64f, 0.15f, 1.f);
	static const FLinearColor SetCardBg(0.009f, 0.012f, 0.021f, 0.95f);

	/** A flat button; bOn (when given) lights it up as the chosen one. */
	static TSharedRef<SWidget> Btn(const FString& Label, TFunction<void()> OnClick, TFunction<bool()> bOn = nullptr, bool bAccent = false)
	{
		return SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
			.ContentPadding(FMargin(0.f))
			.ClickMethod(EButtonClickMethod::MouseDown)
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
				.BorderBackgroundColor_Lambda([bOn, bAccent]() { return (bOn ? bOn() : bAccent) ? SetAccent : SetPlain; })
				.Padding(FMargin(16.f, 7.f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
					.ColorAndOpacity_Lambda([bOn, bAccent]() { return FSlateColor((bOn ? bOn() : bAccent) ? SetInk : SetWhite); })
				]
			];
	}

	/** Same, with a label that changes (声音：开 / 关 ...). */
	static TSharedRef<SWidget> BtnDyn(TFunction<FString()> Label, TFunction<void()> OnClick)
	{
		return SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
			.ContentPadding(FMargin(0.f))
			.ClickMethod(EButtonClickMethod::MouseDown)
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
				.BorderBackgroundColor(SetPlain)
				.Padding(FMargin(16.f, 7.f))
				[
					SNew(STextBlock)
					.Text_Lambda([Label]() { return FText::FromString(Label()); })
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
					.ColorAndOpacity(SetWhite)
				]
			];
	}

	static TSharedRef<SWidget> Caption(const TCHAR* Text, float Size = 13.f, FLinearColor Color = FLinearColor(1.f, 0.86f, 0.55f))
	{
		return SNew(STextBlock)
			.Text(FText::FromString(Text))
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), Size))
			.ColorAndOpacity(Color);
	}
}

using namespace PlanetSettingsDetail;

void APlanetCharacter::ToggleSettings()
{
	if (IsSettingsOpen()) CloseSettings();
	else OpenSettings();
}

void APlanetCharacter::OpenSettings()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!PC || !VC || IsSettingsOpen() || IsLoginOpen()) return;
	if (IsGodOpen()) CloseGod();
	if (IsPlanetsOpen()) ClosePlanets();
	if (Board.IsValid()) StopWriting();
	if (bClockPanel) ToggleClockPanel();
	if (bMapOpen) ToggleMap();
	PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.5f);
	SettingsStatus.Reset();
	bSettingsSwitchUser = false;
	bSettingsQuit = false;
	SettingsQuitArmed = 0.0;

	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	auto Close = [WeakMe]() { if (WeakMe.IsValid()) WeakMe->bSettingsClose = true; };
	auto Status = [WeakMe](const FString& S) { if (WeakMe.IsValid()) WeakMe->SettingsStatus = S; };
	auto Pick = [WeakMe, Status](EGodProvider P)
	{
		PlanetGod::SetProvider(P);
		APlanetCharacter* Me = WeakMe.Get();
		if (Me && Me->SettingsModel.IsValid()) Me->SettingsModel->SetText(FText::FromString(PlanetGod::GetModelFor(P)));
		if (Me && Me->SettingsKey.IsValid()) Me->SettingsKey->SetText(FText::GetEmpty());
		if (Me && Me->SettingsUrl.IsValid()) Me->SettingsUrl->SetText(FText::FromString(PlanetGod::GetCustomUrl()));
		Status(P == EGodProvider::Offline
			? FString(TEXT("不用大模型：许愿只认简单的说法（种树、堆山、挖湖、变成傍晚……）。"))
			: P == EGodProvider::Custom ? FString(TEXT("许愿交给其他 AI：选一家（或填它的 OpenAI 兼容地址），填模型名，粘贴钥匙，再按「测试连接」。"))
		: FString::Printf(TEXT("许愿交给%s。%s"), *PlanetGod::ProviderLabel(P), PlanetGod::GetKeyFor(P).IsEmpty() ? TEXT("还要把钥匙粘贴进来保存。") : TEXT("")));
	};
	auto SaveKey = [WeakMe, Status]()
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me || !Me->SettingsKey.IsValid()) return;
		const FString K = Me->SettingsKey->GetText().ToString().TrimStartAndEnd();
		Me->SettingsKey->SetText(FText::GetEmpty());
		if (K.IsEmpty()) { Status(TEXT("钥匙框是空的：先把 API key 粘贴进去。")); return; }
		if (PlanetGod::GetProvider() == EGodProvider::Custom)
		{
			// Other services' keys look all sorts of ways (sk-..., AIza..., xxx.yyy): only no spaces
			bool bPlain = K.Len() >= 8;
			for (const TCHAR C : K) bPlain &= !FChar::IsWhitespace(C) && C <= 127;
			if (!bPlain) { Status(TEXT("这不像 API key（应该是一串没有空格的字母和数字）。")); return; }
			PlanetGod::SetKeyFor(EGodProvider::Custom, K);
			Status(FString::Printf(TEXT("钥匙存好了（%s）。按「测试连接」试试。"), *PlanetGod::ProviderLabel(EGodProvider::Custom)));
			return;
		}
		if (!PlanetGod::LooksLikeKey(K)) { Status(TEXT("这不像 API key（应该是 sk- 开头、没有空格的一串）。")); return; }
		// An sk-ant- key is Claude's; any other sk- key is taken as the chosen provider's (SiliconFlow by default)
		EGodProvider P = PlanetGod::GetProvider();
		if (K.StartsWith(TEXT("sk-ant-"))) P = EGodProvider::Claude;
		else if (P != EGodProvider::SiliconFlow) P = EGodProvider::SiliconFlow;
		PlanetGod::SetKeyFor(P, K);
		PlanetGod::SetProvider(P);
		if (Me->SettingsModel.IsValid()) Me->SettingsModel->SetText(FText::FromString(PlanetGod::GetModelFor(P)));
		Status(FString::Printf(TEXT("钥匙存好了（%s）。按「测试连接」试试。"), *PlanetGod::ProviderLabel(P)));
	};
	auto SaveModel = [WeakMe, Status]()
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me || !Me->SettingsModel.IsValid()) return;
		const EGodProvider P = PlanetGod::GetProvider();
		if (P == EGodProvider::Offline) { Status(TEXT("现在不用大模型，不用选模型。")); return; }
		PlanetGod::SetModelFor(P, Me->SettingsModel->GetText().ToString());
		Me->SettingsModel->SetText(FText::FromString(PlanetGod::GetModelFor(P)));
		Status(FString::Printf(TEXT("模型改成 %s 了。"), *PlanetGod::GetModelFor(P)));
	};
	auto ResetModel = [WeakMe, Status]()
	{
		APlanetCharacter* Me = WeakMe.Get();
		const EGodProvider P = PlanetGod::GetProvider();
		if (!Me || P == EGodProvider::Offline) return;
		PlanetGod::SetModelFor(P, FString());
		if (Me->SettingsModel.IsValid()) Me->SettingsModel->SetText(FText::FromString(PlanetGod::GetModelFor(P)));
		Status(FString::Printf(TEXT("模型恢复成默认的 %s。"), *PlanetGod::GetModelFor(P)));
	};
	auto ForgetKey = [Status]()
	{
		const EGodProvider P = PlanetGod::GetProvider();
		if (P == EGodProvider::Offline) return;
		PlanetGod::SetKeyFor(P, FString());
		Status(FString::Printf(TEXT("%s的钥匙删掉了。%s"), *PlanetGod::ProviderLabel(P), PlanetGod::GetKeyFor(P).IsEmpty() ? TEXT("") : TEXT("（环境变量里还有一把）")));
	};
	auto Test = [WeakMe]() { if (WeakMe.IsValid()) WeakMe->TestModelConnection(); };
	auto SaveUrl = [WeakMe, Status]()
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me || !Me->SettingsUrl.IsValid()) return;
		FString Err;
		if (!PlanetGod::SetCustomUrl(Me->SettingsUrl->GetText().ToString(), Err)) { Status(Err); return; }
		Me->SettingsUrl->SetText(FText::FromString(PlanetGod::GetCustomUrl()));
		Status(FString::Printf(TEXT("地址存好了（%s）。"), *PlanetGod::CustomName()));
	};
	auto Preset = [WeakMe, Status](int32 i)
	{
		PlanetGod::ApplyPreset(i);
		APlanetCharacter* Me = WeakMe.Get();
		if (Me && Me->SettingsUrl.IsValid()) Me->SettingsUrl->SetText(FText::FromString(PlanetGod::GetCustomUrl()));
		if (Me && Me->SettingsModel.IsValid()) Me->SettingsModel->SetText(FText::FromString(PlanetGod::GetModel()));
		Status(FString::Printf(TEXT("选了%s，地址填好了。%s再粘贴它的钥匙，按「测试连接」。"), *PlanetGod::CustomName(),
			PlanetGod::GetModel().IsEmpty() ? TEXT("模型名照它的文档填一个你开通了的，") : TEXT("")));
	};
	auto IsCustom = []() { return PlanetGod::GetProvider() == EGodProvider::Custom ? EVisibility::Visible : EVisibility::Collapsed; };
	TSharedRef<SWrapBox> PresetRow = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8.f, 6.f));
	for (int32 i = 0; i < PlanetGod::Presets().Num(); ++i)
	{
		const FString Name = PlanetGod::Presets()[i].Name;
		const FString Url = PlanetGod::Presets()[i].Url;
		PresetRow->AddSlot()[ Btn(Name, [Preset, i]() { Preset(i); }, [Url]() { return PlanetGod::GetCustomUrl() == Url; }) ];
	}
	auto Online = []() { return PlanetGod::GetProvider() != EGodProvider::Offline ? EVisibility::Visible : EVisibility::Collapsed; };
	auto EscKeys = [Close](const FGeometry&, const FKeyEvent& E)
	{
		if (E.GetKey() != EKeys::Escape) return FReply::Unhandled();
		Close();
		return FReply::Handled();
	};
	const float Gap = 8.f;

	TSharedRef<SWidget> Box = SNew(SBox)
	.HAlign(HAlign_Center)
	.VAlign(bTouch ? VAlign_Top : VAlign_Center)
	.Padding(bTouch ? FMargin(0.f, 96.f, 0.f, 0.f) : FMargin(0.f))
	[
		SNew(SBox)
		.WidthOverride(820.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(SetCardBg)
			.Padding(FMargin(18.f))
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				// Title
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 10.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(FString::Printf(TEXT("用户设置 · %s · 星球 #%d"), *PlanetUser::GetName(), PlanetUser::GetSeed())))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 16))
						.ColorAndOpacity(FLinearColor(1.f, 0.86f, 0.55f))
					]
					+ SHorizontalBox::Slot().AutoWidth() [ Btn(TEXT("关闭"), Close) ]
				]
				// Who understands the wishes
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f)) [ Caption(TEXT("许愿用的大模型")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, Gap))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[ Btn(TEXT("硅基流动"), [Pick]() { Pick(EGodProvider::SiliconFlow); }, []() { return PlanetGod::GetProvider() == EGodProvider::SiliconFlow; }) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[ Btn(TEXT("Claude"), [Pick]() { Pick(EGodProvider::Claude); }, []() { return PlanetGod::GetProvider() == EGodProvider::Claude; }) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[ Btn(TEXT("其他 AI"), [Pick]() { Pick(EGodProvider::Custom); }, []() { return PlanetGod::GetProvider() == EGodProvider::Custom; }) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[ Btn(TEXT("不用（只认简单说法）"), [Pick]() { Pick(EGodProvider::Offline); }, []() { return PlanetGod::GetProvider() == EGodProvider::Offline; }) ]
				]
				// 其他 AI: which service, at what address
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f))
				[
					SNew(SBox).Visibility_Lambda(IsCustom) [ PresetRow ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, Gap))
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda(IsCustom)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[ Caption(TEXT("地址"), 12.f, FLinearColor(0.78f, 0.84f, 0.92f)) ]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						SAssignNew(SettingsUrl, SEditableTextBox)
						.Text(FText::FromString(PlanetGod::GetCustomUrl()))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
						.HintText(FText::FromString(TEXT("那家的 OpenAI 兼容地址，例如 https://…/v1")))
						.ClearKeyboardFocusOnCommit(false)
						.OnTextCommitted_Lambda([SaveUrl](const FText&, ETextCommit::Type How) { if (How == ETextCommit::OnEnter) SaveUrl(); })
						.OnKeyDownHandler_Lambda(EscKeys)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.f, 0.f, 0.f, 0.f)) [ Btn(TEXT("保存地址"), SaveUrl) ]
				]
				// The key
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
				[
					SNew(STextBlock)
					.Visibility_Lambda(Online)
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12))
					.ColorAndOpacity(FLinearColor(0.78f, 0.84f, 0.92f))
					.Text_Lambda([]()
					{
						const EGodProvider P = PlanetGod::GetProvider();
						return FText::FromString(FString::Printf(TEXT("%s的钥匙：%s"), *PlanetGod::ProviderLabel(P), *PlanetGod::KeyHint(P)));
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, Gap))
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda(Online)
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						SAssignNew(SettingsKey, SEditableTextBox)
						.IsPassword(true)
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14))
						.HintText_Lambda([]()
						{
							return FText::FromString(PlanetGod::GetProvider() == EGodProvider::Custom ? TEXT("粘贴这家的 API key（本机的服务可以不填）")
								: TEXT("粘贴 API key（sk- 开头；sk-ant- 开头的是 Claude 的）"));
						})
						.ClearKeyboardFocusOnCommit(false)
						.OnTextCommitted_Lambda([SaveKey](const FText&, ETextCommit::Type How) { if (How == ETextCommit::OnEnter) SaveKey(); })
						.OnKeyDownHandler_Lambda(EscKeys)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.f, 0.f, 0.f, 0.f)) [ Btn(TEXT("保存钥匙"), SaveKey, nullptr, true) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.f, 0.f, 0.f, 0.f)) [ Btn(TEXT("删除钥匙"), ForgetKey) ]
				]
				// The model
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, Gap))
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda(Online)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[ Caption(TEXT("模型"), 12.f, FLinearColor(0.78f, 0.84f, 0.92f)) ]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						SAssignNew(SettingsModel, SEditableTextBox)
						.Text(FText::FromString(PlanetGod::GetModel()))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14))
						.HintText_Lambda([]()
						{
							const EGodProvider P = PlanetGod::GetProvider();
							return FText::FromString(P == EGodProvider::Custom ? FString(TEXT("模型名（照那家的文档填）")) : PlanetGod::DefaultModel(P));
						})
						.ClearKeyboardFocusOnCommit(false)
						.OnTextCommitted_Lambda([SaveModel](const FText&, ETextCommit::Type How) { if (How == ETextCommit::OnEnter) SaveModel(); })
						.OnKeyDownHandler_Lambda(EscKeys)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.f, 0.f, 0.f, 0.f)) [ Btn(TEXT("保存模型"), SaveModel) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.f, 0.f, 0.f, 0.f)) [ Btn(TEXT("默认"), ResetModel) ]
				]
				// Test + what happened
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, Gap))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(FMargin(0.f, 0.f, 10.f, 0.f))
					[
						SNew(SBox).Visibility_Lambda(Online) [ Btn(TEXT("测试连接"), Test) ]
					]
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.AutoWrapText(true)
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
						.ColorAndOpacity(FLinearColor(0.88f, 0.95f, 0.88f))
						.Text_Lambda([WeakMe]()
						{
							const APlanetCharacter* Me = WeakMe.Get();
							if (!Me) return FText::GetEmpty();
							return FText::FromString(Me->bSettingsTesting ? FString(TEXT("正在连……")) : Me->SettingsStatus);
						})
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 12.f))
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11))
					.ColorAndOpacity(FLinearColor(0.6f, 0.66f, 0.75f))
					.Text(FText::FromString(TEXT("钥匙、地址和模型只存在这台设备上你自己的文件夹里（Saved/Users/<编号>/AiSettings.json），别的名字看不到；许愿时只发给你选的那家。「其他 AI」可以接任何支持 OpenAI 兼容接口的服务。")))
				]
				// The rest
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f)) [ Caption(TEXT("其他")) ]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[
						BtnDyn([WeakMe]() { return FString(WeakMe.IsValid() && PlanetAudio::IsMuted(WeakMe.Get()) ? TEXT("声音：关") : TEXT("声音：开")); },
							[WeakMe]() { if (APlanetCharacter* Me = WeakMe.Get()) PlanetAudio::SetMuted(Me, !PlanetAudio::IsMuted(Me), true); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[
						BtnDyn([WeakMe]()
						{
							const UPlanetMovementComponent* M = WeakMe.IsValid() ? WeakMe->GetPlanetMovement() : nullptr;
							const APlanetWorld* W = M ? M->GetHomePlanet() : nullptr;
							return FString(W && W->IsToonStyle() ? TEXT("画风：卡通") : TEXT("画风：写实"));
						},
						[WeakMe]()
						{
							const UPlanetMovementComponent* M = WeakMe.IsValid() ? WeakMe->GetPlanetMovement() : nullptr;
							if (APlanetWorld* W = M ? M->GetHomePlanet() : nullptr) W->SetToonStyle(!W->IsToonStyle());
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 8.f, 0.f))
					[
						Btn(TEXT("换人"), [WeakMe]()
						{
							APlanetCharacter* Me = WeakMe.Get();
							if (!Me) return;
							Me->bSettingsClose = true;
							Me->bSettingsSwitchUser = true;
						})
					]
					// 退出游戏: the first press asks (the button says so for a few seconds), the second one quits
					+ SHorizontalBox::Slot().AutoWidth()
					[
						BtnDyn([WeakMe]()
						{
							return FString(WeakMe.IsValid() && FPlatformTime::Seconds() < WeakMe->SettingsQuitArmed ? TEXT("再点一次就退出") : TEXT("退出游戏"));
						},
						[WeakMe]()
						{
							APlanetCharacter* Me = WeakMe.Get();
							if (!Me) return;
							if (FPlatformTime::Seconds() < Me->SettingsQuitArmed)
							{
								Me->bSettingsClose = true;
								Me->bSettingsQuit = true;
							}
							else
							{
								Me->SettingsQuitArmed = FPlatformTime::Seconds() + 3.0;
							}
						})
					]
				]
			]
		]
	];

	if (bTouch)
	{
		SettingsRoot = Box;   // taps outside still reach the touch controls ("返回" closes it)
	}
	else
	{
		SAssignNew(SettingsRoot, SOverlay)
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
	VC->AddViewportWidgetContent(SettingsRoot.ToSharedRef(), 61);
	bSettingsClose = false;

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
		Mode.SetWidgetToFocus(SettingsKey);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	PC->bShowMouseCursor = true;
}

void APlanetCharacter::CloseSettings()
{
	bSettingsClose = false;
	if (!SettingsRoot.IsValid()) return;
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) VC->RemoveViewportWidgetContent(SettingsRoot.ToSharedRef());
	SettingsRoot.Reset();
	SettingsKey.Reset();
	SettingsModel.Reset();
	PlanetAudio::Play2D(this, TEXT("UIClose"), 0.4f);
	SetCursorMode(IsPanelOpen());
}

void APlanetCharacter::TickSettings()
{
	if (!IsSettingsOpen() || !bSettingsClose) return;
	const bool bSwitch = bSettingsSwitchUser, bQuit = bSettingsQuit;
	bSettingsSwitchUser = bSettingsQuit = false;
	CloseSettings();
	if (bQuit) { ExitGame(); return; }
	if (bSwitch) SwitchUser();   // outside the button's own handler: the login screen rebuilds the level
}

void APlanetCharacter::TestModelConnection()
{
	if (bSettingsTesting) return;
	bSettingsTesting = true;
	SettingsStatus.Reset();
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	PlanetGod::TestConnection([WeakMe](bool bOk, const FString& Message)
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me) return;
		Me->bSettingsTesting = false;
		Me->SettingsStatus = Message;
		UE_LOG(LogTemp, Log, TEXT("[Settings] test %s: %s"), bOk ? TEXT("ok") : TEXT("failed"), *Message);
	});
}
