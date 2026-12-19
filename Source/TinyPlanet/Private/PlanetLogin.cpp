// The login screen: a name (and, if you like, a password) picks whose planet this is. Logging in or out
// builds the level again, so the planet, the memo boards, notes, photos and settings are all that person's
// (accounts and where things are kept: PlanetUser.h).

#include "PlanetCharacter.h"
#include "PlanetLoading.h"
#include "PlanetAudio.h"
#include "PlanetPlayerController.h"
#include "PlanetUser.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace PlanetLoginDetail
{
	static TSharedRef<SWidget> Label(const TCHAR* Text, int32 Size, const FLinearColor& Color, bool bBold = false)
	{
		return SNew(STextBlock)
			.Text(FText::FromString(Text))
			.AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size))
			.ColorAndOpacity(Color);
	}
}

using namespace PlanetLoginDetail;

void APlanetCharacter::OpenLogin()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!PC || !VC || IsLoginOpen()) return;
	if (IsGodOpen()) CloseGod();
	if (IsSettingsOpen()) CloseSettings();
	if (IsPlanetsOpen()) ClosePlanets();

	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	const FString Last = PlanetUser::LastName();
	if (LoginMessage.IsEmpty())
	{
		LoginMessage = PlanetUser::NumAccounts() == 0
			? TEXT("第一次来：起个名字就行。这台设备上原来的备忘录和设置会归第一个名字。")
			: (PlanetUser::HasPassword(Last) ? TEXT("输入密码进入。") : TEXT(""));
		bLoginError = false;
	}
	auto Submit = [WeakMe]() { if (WeakMe.IsValid()) WeakMe->bLoginSubmit = true; };
	auto Field = [Submit](TSharedPtr<SEditableTextBox>& Out, const FString& Text, const TCHAR* Hint, bool bPassword)
	{
		return SAssignNew(Out, SEditableTextBox)
			.Text(FText::FromString(Text))
			.HintText(FText::FromString(Hint))
			.IsPassword(bPassword)
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 18))
			.ClearKeyboardFocusOnCommit(false)
			.SelectAllTextWhenFocused(false)
			.OnTextCommitted_Lambda([Submit](const FText&, ETextCommit::Type How) { if (How == ETextCommit::OnEnter) Submit(); });
	};

	TSharedRef<SWidget> Card = SNew(SBox)
	.HAlign(HAlign_Center)
	.VAlign(bTouch ? VAlign_Top : VAlign_Center)
	.Padding(bTouch ? FMargin(0.f, 40.f, 0.f, 0.f) : FMargin(0.f))
	[
		SNew(SBox)
		.WidthOverride(620.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.05f, 0.06f, 0.11f, 0.96f))
			.Padding(FMargin(30.f, 24.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					Label(TEXT("小星球"), 30, FLinearColor(1.f, 0.84f, 0.5f), true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 18.f))
				[
					Label(TEXT("用你的名字进入你自己的星球。新名字会长出一颗新星球。"), 14, FLinearColor(0.8f, 0.85f, 0.95f))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
				[
					Label(TEXT("名字"), 13, FLinearColor(0.7f, 0.75f, 0.85f), true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 12.f))
				[
					Field(LoginName, Last, TEXT("比如：阿星"), false)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
				[
					Label(TEXT("密码（可以不填；不填的话下次直接进）"), 13, FLinearColor(0.7f, 0.75f, 0.85f), true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 10.f))
				[
					Field(LoginPass, FString(), TEXT(""), true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 12.f))
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
					.Text_Lambda([WeakMe]() { return FText::FromString(WeakMe.IsValid() ? WeakMe->LoginMessage : FString()); })
					.ColorAndOpacity_Lambda([WeakMe]()
					{
						return FSlateColor(WeakMe.IsValid() && WeakMe->bLoginError ? FLinearColor(1.f, 0.45f, 0.4f) : FLinearColor(0.6f, 0.9f, 0.7f));
					})
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Fill)
				[
					SNew(SButton)
					.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
					.ContentPadding(FMargin(0.f))
					.ClickMethod(EButtonClickMethod::MouseDown)
					.OnClicked_Lambda([Submit]() { Submit(); return FReply::Handled(); })
					[
						SNew(SBorder)
						.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
						.BorderBackgroundColor(FLinearColor(1.f, 0.82f, 0.42f, 1.f))
						.HAlign(HAlign_Center)
						.Padding(FMargin(20.f, 10.f))
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("进入")))
							.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 17))
							.ColorAndOpacity(FLinearColor(0.02f, 0.025f, 0.035f))
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 16.f, 0.f, 0.f))
				[
					Label(bTouch
						? TEXT("同一个名字在每台设备上都是同一颗星球。账号、密码和你的备忘录、照片、设置都只存在这台手机上，别的名字看不到。换人：右上角 菜单 → 换人。")
						: TEXT("同一个名字在每台设备上都是同一颗星球。账号、密码和你的备忘录、照片、设置都只存在这台电脑上，别的名字看不到。换人：U。"),
						11, FLinearColor(0.55f, 0.6f, 0.7f))
				]
			]
		]
	];

	// The planet behind stays faintly visible; nothing reaches it while the screen is up
	SAssignNew(LoginRoot, SOverlay)
	+ SOverlay::Slot()
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
		.BorderBackgroundColor(FLinearColor(0.01f, 0.012f, 0.03f, 0.9f))
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
	]
	+ SOverlay::Slot()
	[
		Card
	];
	VC->AddViewportWidgetContent(LoginRoot.ToSharedRef(), 80);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Last.IsEmpty() || !PlanetUser::HasPassword(Last) ? LoginName : LoginPass);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	PC->CurrentMouseCursor = EMouseCursor::Default;
}

void APlanetCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
	EndLive();   // the others' bodies, the chat bar, leaving the room (PlanetLive.cpp)
	// The viewport outlives the level: take our screens off it, or they stay up over the next one
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		for (TSharedPtr<SWidget>* W : { &LoginRoot, &GodRoot, &TextEditorRoot, &PlanetsRoot })
		{
			if (W->IsValid()) VC->RemoveViewportWidgetContent(W->ToSharedRef());
			W->Reset();
		}
	}
	Super::EndPlay(Reason);
}

void APlanetCharacter::CloseLogin()
{
	if (!LoginRoot.IsValid()) return;
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) VC->RemoveViewportWidgetContent(LoginRoot.ToSharedRef());
	LoginRoot.Reset();
	LoginName.Reset();
	LoginPass.Reset();
	SetCursorMode(IsPanelOpen());
}

bool APlanetCharacter::SubmitLogin(const FString& Name, const FString& Password, FString& OutMessage)
{
	if (ReloadAt > 0.0) { OutMessage = TEXT("正在进去，等一下。"); return false; }
	const bool bOk = PlanetUser::Login(Name, Password, OutMessage);
	LoginMessage = bOk ? OutMessage + TEXT(" 正在去你的星球……") : OutMessage;
	bLoginError = !bOk;
	if (LoginPass.IsValid()) LoginPass->SetText(FText::GetEmpty());
	if (!bOk) return false;
	PlanetUser::SetNote(OutMessage);
	PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.5f);
	ReloadAt = FPlatformTime::Seconds() + 0.25;   // (one frame or so for the message to show)
	return true;
}

void APlanetCharacter::SwitchUser()
{
	if (Board.IsValid()) StopWriting();   // (saves what was written)
	if (IsGodOpen()) CloseGod();
	if (IsSettingsOpen()) CloseSettings();
	if (IsPlanetsOpen()) ClosePlanets();
	PlanetUser::Logout();
	ReloadForUser();
}

void APlanetCharacter::ReloadForUser()
{
	ReloadAt = 0.0;
	// The login screen told the game window to ignore input (UI only); the window outlives the level, so hand
	// the input back first
	if (APlayerController* PC = Cast<APlayerController>(Controller)) PC->SetInputMode(FInputModeGameOnly());
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: building the level again for %s"), PlanetUser::IsLoggedIn() ? TEXT("whoever just logged in") : TEXT("the login screen"));
	PlanetLoading::ShowForNextLoad();   // the loading screen covers the rebuild
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

bool APlanetCharacter::TickLogin()
{
	if (ReloadAt > 0.0)
	{
		if (FPlatformTime::Seconds() >= ReloadAt) ReloadForUser();
		return true;
	}
	if (PlanetUser::IsLoggedIn())
	{
		if (IsLoginOpen()) CloseLogin();
		if (!bNoteShown)
		{
			bNoteShown = true;
			SetCursorMode(IsPanelOpen());   // the game has the input again (see ReloadForUser)
			const FString Note = PlanetUser::TakeNote();
			Toast(Note.IsEmpty() ? FString::Printf(TEXT("这是 %s 的星球"), *PlanetUser::GetName()) : Note);
		}
		return false;
	}
	if (!IsLoginOpen()) OpenLogin();
	if (!IsLoginOpen()) return true;
	if (bLoginSubmit)
	{
		bLoginSubmit = false;
		FString Msg;
		SubmitLogin(LoginName.IsValid() ? LoginName->GetText().ToString() : FString(), LoginPass.IsValid() ? LoginPass->GetText().ToString() : FString(), Msg);
	}
	// Desktop: keep the keys in one of the two boxes
	if (!APlanetPlayerController::IsTouchUI() && LoginName.IsValid() && LoginPass.IsValid() && FSlateApplication::IsInitialized()
		&& !LoginName->HasKeyboardFocus() && !LoginPass->HasKeyboardFocus() && FSlateApplication::Get().GetActiveTopLevelWindow().IsValid())
	{
		FSlateApplication::Get().SetKeyboardFocus(LoginName, EFocusCause::SetDirectly);
	}
	return true;
}
