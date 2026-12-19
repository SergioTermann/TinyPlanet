// The explorer's close-range interaction: aiming at things, E to use them, carrying physics props
// (left mouse pick up / put down, right mouse throw, R + mouse rotate, wheel distance), sitting and
// lying down, writing on boards with the mouse, the first-person view (V) and the world clock panel (Tab).

#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetInteract.h"
#include "PlanetDaily.h"
#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "PlanetHUD.h"
#include "PlanetVehicle.h"
#include "HumanBody.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "PlanetPlayerController.h"
#include "PhysicsEngine/PhysicsHandleComponent.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "PlanetClock.h"
#include "PlanetRocket.h"
#include "PlanetUser.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"
#include "EngineUtils.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Styling/CoreStyle.h"

namespace
{
	constexpr float Reach = 230.f;   // cm from the chest to what you can use
}

FString APlanetCharacter::GetToast(float& OutAlpha) const
{
	OutAlpha = FMath::Clamp(ToastTime, 0.f, 1.f);
	return ToastTime > 0.f ? ToastText : FString();
}

void APlanetCharacter::Toast(const FString& Message)
{
	ToastText = Message;
	ToastTime = 4.5f;
}

void APlanetCharacter::GetAim(FVector& OutOrigin, FVector& OutDir) const
{
	if (const APlayerController* PC = Cast<APlayerController>(Controller))
	{
		FRotator Rot;
		PC->GetPlayerViewPoint(OutOrigin, Rot);
		OutDir = Rot.Vector();
		return;
	}
	OutOrigin = GetActorLocation();
	OutDir = GetActorForwardVector();
}

void APlanetCharacter::SetCursorMode(bool bOn)
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!PC) return;
	PC->bShowMouseCursor = bOn;
	PC->CurrentMouseCursor = EMouseCursor::Crosshairs;
	if (bOn)
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
		PC->SetInputMode(Mode);
		int32 W = 0, H = 0;
		PC->GetViewportSize(W, H);
		PC->SetMouseLocation(W / 2, H / 2);
	}
	else
	{
		PC->SetInputMode(FInputModeGameOnly());
	}
}

void APlanetCharacter::LeaveInteractions()
{
	if (Activity != EPlanetActivity::None) StopActivity();
	if (bClockPanel) ToggleClockPanel();
	if (Board.IsValid()) StopWriting();
	if (Seat.IsValid()) StandUp();
	StopInspect();
	if (Held.IsValid()) Release(false);
}

// ------------------------------------------------------------------------------------------
// Per-frame: input polling, focus, carrying
// ------------------------------------------------------------------------------------------

void APlanetCharacter::TickInteraction(float DeltaSeconds)
{
	if (ToastTime > 0.f) ToastTime -= DeltaSeconds;
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!PC) return;

	if (TickLogin()) return;   // nobody logged in yet: the login screen has the game (PlanetLogin.cpp)
	// Online: new visit requests, answers and guestbook lines; changed planets go up to the server (PlanetOnline)
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	PlanetOnline::Tick(DeltaSeconds, [WeakMe](const FString& Msg) { if (WeakMe.IsValid()) WeakMe->Toast(Msg); });
	// The live room: send where I am, show the others, chat (PlanetLive.cpp)
	TickLive(DeltaSeconds);
	if (IsLiveChatOpen()) return;   // the chat bar has the keys (Enter sends, Esc closes)
	TickPlanets();
	if (IsPlanetsOpen()) return;   // the 星球 panel has the keys (Esc / 关闭 / 返回)
	TickGod();
	if (IsGodOpen()) return;   // the wish box has the keys (Esc / 收起 / 返回 closes it)
	TickSettings();
	if (IsSettingsOpen()) return;   // so do the user settings (Esc / 关闭 / 返回)
	// The wish box opens from anywhere: walking, driving, flying, swimming, the map, the clock panel, photo mode,
	// a drawing board (closed first). While typing on a board the Y is a letter (the text box has the keys).
	if (PC->WasInputKeyJustPressed(EKeys::Y) && !IsTypingOnBoard()) { OpenGod(); return; }
	// The user settings, likewise from anywhere (O; 菜单 → 用户设置 on a phone)
	if (PC->WasInputKeyJustPressed(EKeys::O) && !IsTypingOnBoard()) { OpenSettings(); return; }
	// 星球: my planets, online, visiting (I; 菜单 → 星球 on a phone)
	if (PC->WasInputKeyJustPressed(EKeys::I) && !IsTypingOnBoard()) { OpenPlanets(); return; }
	// Chat with the others on this planet: / from anywhere, Enter while just walking about (Enter has other jobs in
	// the panels, the map, photo mode and on a board); 菜单 → 聊天 on a phone sends the /
	if (!IsTypingOnBoard() && (PC->WasInputKeyJustPressed(EKeys::Slash)
		|| (PC->WasInputKeyJustPressed(EKeys::Enter) && !bMapOpen && !bClockPanel && !Board.IsValid() && !IsPhotoMode() && !IsPanelOpen())))
	{
		OpenLiveChat();
		return;
	}

	if (PC->WasInputKeyJustPressed(EKeys::Tab) && !bMapOpen) ToggleClockPanel();

	if (bMapOpen)
	{
		// The star map (PlanetMap.cpp) has the mouse and keys
	}
	else if (bClockPanel)
	{
		TickClockPanel();
	}
	else if (Board.IsValid())
	{
		TickWriting(DeltaSeconds);
	}
	else
	{
		if (PC->WasInputKeyJustPressed(EKeys::X)) ToggleInspect();
		if (PC->WasInputKeyJustPressed(EKeys::U)) { SwitchUser(); return; }
		if (PC->WasInputKeyJustPressed(EKeys::P))
		{
			const UPlanetMovementComponent* StyleMove = GetPlanetMovement();
			if (APlanetWorld* World = StyleMove ? StyleMove->GetHomePlanet() : nullptr)
			{
				World->SetToonStyle(!World->IsToonStyle());
				Toast(World->IsToonStyle() ? TEXT("画风：卡通") : TEXT("画风：写实"));
			}
		}
		if (PC->WasInputKeyJustPressed(EKeys::N))
		{
			// sound on / off (saved)
			PlanetAudio::SetMuted(this, !PlanetAudio::IsMuted(this));
			Toast(PlanetAudio::IsMuted(this) ? TEXT("声音：关") : FString::Printf(TEXT("声音：开（音量 %d%%）"), FMath::RoundToInt(PlanetAudio::GetVolume(this) * 100.f)));
		}
		if (PC->WasInputKeyJustPressed(EKeys::Z)) ToggleOpenNearby();
		if (PC->WasInputKeyJustPressed(EKeys::V))
		{
			if (bInspecting) StopInspect();
			else SetFirstPerson(!bFirstPerson);
		}
		// Desktop: a click on a board (under the crosshair, or the cursor when it shows) starts writing on it.
		// Phones tap the view instead (PlanetTouch.cpp).
		bool bBoardClick = false;
		if (!DrivenCar && !IsPhotoMode() && !bInspecting && !Held.IsValid() && !APlanetPlayerController::IsTouchUI()
			&& PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			int32 VW = 0, VH = 0;
			PC->GetViewportSize(VW, VH);
			float X = VW * 0.5f, Y = VH * 0.5f;
			if (PC->bShowMouseCursor) APlanetPlayerController::GetPointer(PC, X, Y);
			bBoardClick = ClickBoardAt(X, Y);
		}
		if (!DrivenCar && !Seat.IsValid() && !bBoardClick)
		{
			if (IsPhotoMode())
			{
				// The left button is the shutter (see TickDaily)
			}
			else if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
			{
				if (!Held.IsValid() && ActivityUsesHands()) StopActivity();
				if (Held.IsValid()) Release(false);
				else Grab();
			}
			else if (PC->WasInputKeyJustPressed(EKeys::RightMouseButton) && Held.IsValid())
			{
				Release(true);
			}
		}
	}
	bRotatingHeld = Held.IsValid() && !IsPanelOpen() && !bInspecting && PC->IsInputKeyDown(EKeys::R);
	TickInspect(DeltaSeconds);

	// Seated you can still reach what is around you (the remote, the lamp, the desk you sit at), just not pick things up
	if (Board.IsValid() || IsPanelOpen() || DrivenCar) Focus = nullptr;
	else UpdateFocus();
	TickCarry(DeltaSeconds);

	// Face where you look while carrying something or in first person (the movement component
	// only keeps the body upright when it turns it towards the movement itself)
	UCharacterMovementComponent* M = GetCharacterMovement();
	const bool bStrafe = (Held.IsValid() || bFirstPerson) && !DrivenCar && !Seat.IsValid() && !bSwimming && M->MovementMode != MOVE_None;
	M->bOrientRotationToMovement = !bStrafe;
	if (bStrafe)
	{
		const FVector Up = -M->GetGravityDirection();
		FVector O, D;
		GetAim(O, D);
		FVector F = FVector::VectorPlaneProject(D, Up);
		if (F.Normalize())
		{
			const FQuat Target = FRotationMatrix::MakeFromXZ(F, Up).ToQuat();
			SetActorRotation(FQuat::Slerp(GetActorQuat(), Target, FMath::Min(1.f, DeltaSeconds * 14.f)));
		}
	}
}

void APlanetCharacter::UpdateFocus()
{
	Focus = nullptr;
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	// A tapped action button pins its target until the action has run
	if (bTouch && FPlatformTime::Seconds() < PinnedUntil)
	{
		Focus = PinnedFocus;
		return;
	}
	FVector O, D;
	GetAim(O, D);
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	const FVector Chest = GetActorLocation() + Up * 40.f;
	// Start the ray level with the explorer, so nothing between a third-person camera and them gets picked
	const float T0 = FMath::Max(0.f, FVector::DotProduct(Chest - O, D) - 50.f);
	const FVector Start = O + D * T0;
	const FVector End = Start + D * (Reach + 80.f + 250.f);   // + the most extra reach anything has (GetExtraReach)
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetFocus), false, this);
	if (APlanetProp* H = Held.Get()) Params.AddIgnoredActor(H);
	if (DrivenCar) Params.AddIgnoredActor(DrivenCar);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		APlanetInteractable* I = Cast<APlanetInteractable>(Hit.GetActor());
		const APlanetProp* P = Cast<APlanetProp>(I);
		if (I && FVector::Dist(Hit.ImpactPoint, Chest) <= Reach + I->GetExtraReach()
			&& !(I->GetUsePrompt(this).IsEmpty() && !(P && P->CanCarry() && !Held.IsValid() && !Seat.IsValid())))
		{
			Focus = I;
			return;
		}
	}
	// On a phone nobody lines up a crosshair with a cup, and from a seat you cannot step closer: the nearest usable
	// thing is the target
	if ((bTouch || Seat.IsValid()) && !Held.IsValid())
	{
		TArray<APlanetInteractable*> Near;
		GatherNearby(Near, 1);
		if (Near.Num() > 0) Focus = Near[0];
	}
}

void APlanetCharacter::GatherNearby(TArray<APlanetInteractable*>& Out, int32 MaxCount) const
{
	Out.Reset();
	const UWorld* World = GetWorld();
	if (!World || MaxCount <= 0) return;
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	const FVector Chest = GetActorLocation() + Up * 40.f;
	FVector O, D;
	GetAim(O, D);
	const FVector Facing = FVector::VectorPlaneProject(D, Up).GetSafeNormal();

	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetNearby), false, this);
	if (const APlanetProp* H = Held.Get()) Params.AddIgnoredActor(H);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByChannel(Overlaps, Chest, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(Reach + 250.f), Params);

	TMap<APlanetInteractable*, float> Best;
	for (const FOverlapResult& R : Overlaps)
	{
		APlanetInteractable* I = Cast<APlanetInteractable>(R.GetActor());
		const UPrimitiveComponent* Comp = R.GetComponent();
		if (!I || !Comp) continue;
		const APlanetProp* P = Cast<APlanetProp>(I);
		const bool bUsable = !I->GetUsePrompt(this).IsEmpty() || (P && P->CanCarry() && !Held.IsValid() && !Seat.IsValid());
		if (!bUsable) continue;
		if (Seat.IsValid())
		{
			// from a seat the next cushion is not "what is in reach" (aiming at another seat still moves you there)
			FTransform SeatXf; EPlanetSeatPose SeatPoseOf; FVector SeatOut;
			if (I->GetSeat(SeatXf, SeatPoseOf, SeatOut)) continue;
		}
		const FBox Box = Comp->Bounds.GetBox();
		const FVector Near = Box.GetClosestPointTo(Chest);
		const float Dist = FVector::Dist(Near, Chest);
		if (Dist > Reach + I->GetExtraReach()) continue;
		// Things in front come first; things right behind you count as a bit further away
		const FVector To = FVector::VectorPlaneProject(Box.GetCenter() - Chest, Up).GetSafeNormal();
		const float Score = Dist - 60.f * FVector::DotProduct(To, Facing);
		float& S = Best.FindOrAdd(I, TNumericLimits<float>::Max());
		S = FMath::Min(S, Score);
	}
	Best.ValueSort([](float A, float B) { return A < B; });
	for (const TPair<APlanetInteractable*, float>& B : Best)
	{
		// Not through a wall: the first thing between the chest and it must be it
		FHitResult Hit;
		const FVector Target = B.Key->GetComponentsBoundingBox(false).GetCenter();
		if (World->LineTraceSingleByChannel(Hit, Chest, Target, ECC_Visibility, Params) && Hit.GetActor() != B.Key
			&& FVector::Dist(Hit.ImpactPoint, Target) > 40.f)
		{
			continue;
		}
		Out.Add(B.Key);
		if (Out.Num() >= MaxCount) break;
	}
}

void APlanetCharacter::PinFocus(APlanetInteractable* Target)
{
	PinnedFocus = Target;
	PinnedUntil = FPlatformTime::Seconds() + 0.4;
	Focus = Target;
}

void APlanetCharacter::Grab()
{
	APlanetProp* P = Cast<APlanetProp>(Focus.Get());
	if (!P || !P->CanCarry()) return;
	if (P->GetMass() > PlanetActions::MaxLiftMass)
	{
		Toast(FString::Printf(TEXT("%s有 %.0f kg，太重了，搬不动（只能推）。"), *P->DisplayName, P->GetMass()));
		return;
	}
	UPrimitiveComponent* Body = P->GetBody();
	if (!Body) return;
	Held = P;
	P->SetHeld(true);
	PlanetAudio::Play(this, TEXT("Pickup"), Body->GetComponentLocation(), 0.4f, FMath::Clamp(1.2f - P->GetMass() / 20.f, 0.8f, 1.2f), 1200.f);
	// Heavy things come up slowly and lag behind your movements
	const float Mass = P->GetMass();
	LiftFrom = Body->GetComponentLocation();
	LiftTime = Mass > 2.5f ? 0.25f + 0.07f * Mass : 0.f;
	LiftT = 0.f;
	Handle->InterpolationSpeed = FMath::Lerp(30.f, 5.f, FMath::Clamp((Mass - 1.f) / 14.f, 0.f, 1.f));
	if (Mass >= 6.f) DailyMessage(FString::Printf(TEXT("好沉……%s %.1f kg"), *P->DisplayName, Mass), FLinearColor(1.f, 0.75f, 0.45f));
	Handle->GrabComponentAtLocationWithRotation(Body, NAME_None, Body->GetComponentLocation(), Body->GetComponentRotation());
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	FVector O, D;
	GetAim(O, D);
	FVector F = FVector::VectorPlaneProject(D, Up);
	if (!F.Normalize()) F = GetActorForwardVector();
	// Keep the object's orientation relative to the explorer, but stand it up straight if it is only a bit tilted
	FQuat Rel = FRotationMatrix::MakeFromXZ(F, Up).ToQuat().Inverse() * Body->GetComponentQuat();
	const FVector RelUp = Rel.GetUpVector();
	if (RelUp.Z > 0.7f) Rel = FQuat::FindBetweenNormals(RelUp, FVector::UpVector) * Rel;
	HoldRot = Rel;
	HoldDist = 10.f;
	Focus = nullptr;
	ApplySpeeds();
}

void APlanetCharacter::Release(bool bThrow)
{
	APlanetProp* P = Held.Get();
	if (bInspecting && bInspectInHand) StopInspect();
	Held = nullptr;
	bRotatingHeld = false;
	if (Handle->GetGrabbedComponent()) Handle->ReleaseComponent();
	if (!P) return;
	P->SetHeld(false);
	if (bThrow)
	{
		PlanetAudio::Play(this, TEXT("Throw"), GetActorLocation(), 0.5f, FMath::FRandRange(0.95f, 1.1f), 1500.f);
		FVector O, D;
		GetAim(O, D);
		const FVector Up = -GetCharacterMovement()->GetGravityDirection();
		// Same push for everything: light things fly, heavy ones barely leave your hands
		const float M = FMath::Max(P->GetMass(), 0.1f);
		const float Speed = FMath::Clamp(780.f / FMath::Sqrt(M) * (M > 6.f ? 0.6f : 1.f), 90.f, 900.f);
		P->GetBody()->SetPhysicsLinearVelocity(GetVelocity() + (D + Up * (M > 6.f ? 0.25f : 0.12f)).GetSafeNormal() * Speed);
		P->GetBody()->SetPhysicsAngularVelocityInDegrees(P->GetBody()->GetPhysicsAngularVelocityInDegrees().GetClampedToMaxSize(360.f));
	}
	else if (UPrimitiveComponent* B = P->GetBody())
	{
		// Letting go drops it: whatever speed the hand gave it while you turned or walked mostly stays in the hand
		const FVector Mine = GetVelocity();
		B->SetPhysicsLinearVelocity(Mine + (B->GetPhysicsLinearVelocity() - Mine).GetClampedToMaxSize(120.f));
		B->SetPhysicsAngularVelocityInDegrees(B->GetPhysicsAngularVelocityInDegrees().GetClampedToMaxSize(180.f));
	}
	ApplySpeeds();
}

float APlanetCharacter::GetHeldMass() const
{
	return Held.IsValid() ? Held->GetMass() : 0.f;
}

float APlanetCharacter::GetBackpackMass() const
{
	float M = 0.f;
	for (const TWeakObjectPtr<APlanetProp>& P : Backpack) if (P.IsValid()) M += P->GetMass();
	return M;
}

float APlanetCharacter::GetBackpackVolume() const
{
	float V = 0.f;
	for (const TWeakObjectPtr<APlanetProp>& P : Backpack) if (P.IsValid()) V += P->GetVolumeLiters();
	return V;
}

float APlanetCharacter::GetCarryLoad() const
{
	// Weight in your arms is much harder work than the same weight on your back
	return GetHeldMass() + 0.5f * GetBackpackMass();
}

float APlanetCharacter::GetLoadSpeedFactor() const
{
	return FMath::Clamp(1.f / (1.f + GetCarryLoad() / 16.f), 0.4f, 1.f);
}

FString APlanetCharacter::BackpackRefusal(const APlanetProp* P) const
{
	if (!P) return TEXT("手里没有东西");
	int32 Count = 0;
	for (const TWeakObjectPtr<APlanetProp>& B : Backpack) if (B.IsValid()) ++Count;
	if (P->GetVolumeLiters() > PlanetActions::BackpackMaxVolume) return FString::Printf(TEXT("%s太大了（%.0f L），背包装不下"), *P->DisplayName, P->GetVolumeLiters());
	if (Count >= PlanetActions::BackpackSize) return TEXT("背包满了（8 件）");
	if (GetBackpackVolume() + P->GetVolumeLiters() > PlanetActions::BackpackMaxVolume)
		return FString::Printf(TEXT("背包空间不够了（还剩 %.0f L，%s要 %.0f L）"), PlanetActions::BackpackMaxVolume - GetBackpackVolume(), *P->DisplayName, P->GetVolumeLiters());
	if (GetBackpackMass() + P->GetMass() > PlanetActions::BackpackMaxMass)
		return FString::Printf(TEXT("背包太重了（%.1f kg + %.1f kg 超过 %.0f kg）"), GetBackpackMass(), P->GetMass(), PlanetActions::BackpackMaxMass);
	return FString();
}

void APlanetCharacter::TickCarry(float DeltaSeconds)
{
	APlanetProp* P = Held.Get();
	if (!P || P->IsHidden())
	{
		if (Held.IsValid() || Handle->GetGrabbedComponent()) Release(false);
		return;
	}
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	FVector O, D;
	GetAim(O, D);
	FVector F = FVector::VectorPlaneProject(D, Up);
	if (!F.Normalize()) F = GetActorForwardVector();
	const float Pitch = FMath::Clamp(FMath::Asin(FMath::Clamp(FVector::DotProduct(D, Up), -1.f, 1.f)), FMath::DegreesToRadians(-50.f), FMath::DegreesToRadians(40.f));
	const FVector Dir = F * FMath::Cos(Pitch) + Up * FMath::Sin(Pitch);
	const float R = P->GetHoldRadius();
	// Heavy things are carried low against the body
	const float Heavy = FMath::Clamp((P->GetMass() - 3.f) / 10.f, 0.f, 1.f);
	const FVector Chest = GetActorLocation() + Up * (28.f - 26.f * Heavy);
	FVector Target = Chest + (Heavy > 0.f ? FMath::Lerp(Dir, F, Heavy) : Dir) * (20.f + R + HoldDist - 6.f * Heavy);
	if (LiftT < 1.f)
	{
		LiftT = LiftTime > 0.f ? FMath::Min(1.f, LiftT + DeltaSeconds / LiftTime) : 1.f;
		Target = FMath::Lerp(LiftFrom, Target, FMath::SmoothStep(0.f, 1.f, LiftT));
	}
	FQuat TargetRot = FRotationMatrix::MakeFromXZ(F, Up).ToQuat() * HoldRot;
	// Held up in front of the eyes to be looked at
	FVector EyeTarget;
	FQuat EyeRot;
	if (Inspecting.Get() == P && GetInspectHold(EyeTarget, EyeRot))
	{
		Target = LiftT < 1.f ? FMath::Lerp(LiftFrom, EyeTarget, FMath::SmoothStep(0.f, 1.f, LiftT)) : EyeTarget;
		TargetRot = EyeRot;
	}
	Handle->SetTargetLocationAndRotation(Target, TargetRot.Rotator());
	// Stuck behind a wall or a door: let go rather than drag it through
	if (LiftT >= 1.f && FVector::Dist(P->GetBody()->GetComponentLocation(), Target) > 140.f + R)
	{
		Release(false);
		Toast(TEXT("卡住了，松手。"));
	}
}

void APlanetCharacter::ReachArm(int32 Side, const FVector& WorldTarget, const FVector& Pole)
{
	const float s = Side == 0 ? 1.f : -1.f;
	const FVector Local = BodyPivot->GetComponentTransform().InverseTransformPosition(WorldTarget) - FVector(0.f, s * HumanBody::ShoulderY, HumanBody::ShoulderZ);
	FQuat Arm, Elbow;
	ArmIK(Side, Local, Pole, Arm, Elbow);
	(Side == 0 ? ArmL : ArmR)->SetRelativeRotation(Arm);
	(Side == 0 ? ElbowL : ElbowR)->SetRelativeRotation(Elbow);
}

void APlanetCharacter::PoseCarry()
{
	const APlanetProp* P = Held.Get();
	if (!P || !P->GetBody()) return;
	const FVector C = P->GetBody()->GetComponentLocation();
	const float R = P->GetHoldRadius();
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	const FVector Fwd = GetActorForwardVector(), Right = GetActorRightVector();
	const float Heavy = FMath::Clamp((P->GetMass() - 3.f) / 10.f, 0.f, 1.f);
	if (Heavy > 0.f || LiftT < 1.f)
	{
		FRotator BR = BodyPivot->GetRelativeRotation();
		BR.Pitch = 7.f * Heavy * LiftT - 28.f * Heavy * (1.f - FMath::SmoothStep(0.f, 1.f, LiftT));
		BodyPivot->SetRelativeRotation(BR);
	}
	if (R < 9.f && P->GetMass() < 1.5f)
	{
		// Small things: in the right hand, palm under it
		ReachArm(1, C - Up * (R * 0.8f + 2.f) - Fwd * 2.f, FVector(-0.6f, -0.7f, -1.f));
	}
	else
	{
		// Both hands on the sides, a little towards the near edge
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float s = Side == 0 ? 1.f : -1.f;
			ReachArm(Side, C + Right * s * (R * 0.75f + 3.f) - Fwd * R * 0.35f - Up * 2.f, FVector(-0.6f, s * 0.8f, -0.7f));
		}
	}
}

// ------------------------------------------------------------------------------------------
// Sitting and lying
// ------------------------------------------------------------------------------------------

void APlanetCharacter::SitOn(APlanetInteractable* InSeat)
{
	if (!InSeat || DrivenCar || Seat.Get() == InSeat) return;
	FTransform Hip;
	EPlanetSeatPose Pose;
	FVector Exit;
	if (!InSeat->GetSeat(Hip, Pose, Exit) || InSeat->IsOccupied()) return;
	if (Seat.IsValid()) StandUp();
	if (Held.IsValid()) Release(false);
	if (IsFlyingMode()) SetFlying(false);

	Seat = InSeat;
	InSeat->SetOccupied(true);
	SeatPose = uint8(Pose);
	SeatHip = Hip;
	SeatExit = Exit;
	bJetpackHold = false;

	UCharacterMovementComponent* M = GetCharacterMovement();
	M->StopMovementImmediately();
	M->DisableMovement();
	SetActorEnableCollision(false);
	SetActorLocationAndRotation(Hip.GetLocation(), Hip.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);

	// The hip joint (92 cm up the body) sits at the actor origin; lying and reclining tip the whole body back about it
	FQuat Q = FQuat::Identity;
	if (Pose == EPlanetSeatPose::Lie) Q = FQuat(FVector(1.f, 0.f, 1.f).GetSafeNormal(), PI);        // head along +X, face up
	else if (Pose == EPlanetSeatPose::Recline) Q = FRotator(50.f, 0.f, 0.f).Quaternion();             // leaning back against the backrest
	VisualRoot->SetRelativeRotation(Q);
	VisualRoot->SetRelativeLocation(-Q.RotateVector(FVector(0.f, 0.f, 92.f)));
	for (UStaticMeshComponent* F : Flames) F->SetVisibility(false);
}

void APlanetCharacter::StandUp()
{
	APlanetInteractable* S = Seat.Get();
	if (Board.IsValid()) StopWriting();
	Seat = nullptr;
	VisualRoot->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -90.f), FRotator::ZeroRotator);

	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	const FVector Hip = SeatHip.GetLocation();
	const FVector Up = P ? (Hip - P->GetPlanetCenter()).GetSafeNormal() : SeatHip.GetUnitAxis(EAxis::Z);
	const FVector F = FVector::VectorPlaneProject(SeatHip.GetUnitAxis(EAxis::X), Up).GetSafeNormal();
	const FVector Rt = FVector::CrossProduct(Up, F);
	UCapsuleComponent* Cap = GetCapsuleComponent();
	const float HalfH = Cap->GetScaledCapsuleHalfHeight();

	// Find a free spot to stand: the seat's own exit first, then around it
	const FVector Cands[] = { SeatExit, Hip + F * 65.f, Hip + Rt * 65.f, Hip - Rt * 65.f, Hip - F * 70.f, Hip + F * 110.f, Hip + Rt * 110.f, Hip - Rt * 110.f, Hip - F * 120.f };
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetStandUp), false, this);
	if (S) Params.AddIgnoredActor(S);
	FVector Spot = Hip + Up * (HalfH + 40.f);
	for (const FVector& C : Cands)
	{
		FHitResult Hit;
		const FVector From = C + Up * 70.f;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, From, C - Up * 220.f, ECC_Pawn, Params)) continue;
		const FVector Center = Hit.ImpactPoint + Up * (HalfH + 3.f);
		const FQuat Q = FRotationMatrix::MakeFromXZ(F, Up).ToQuat();
		if (GetWorld()->OverlapBlockingTestByChannel(Center, Q, ECC_Pawn, FCollisionShape::MakeCapsule(Cap->GetScaledCapsuleRadius() - 2.f, HalfH - 2.f), Params)) continue;
		Spot = Center;
		break;
	}
	if (S) S->SetOccupied(false);
	SetActorEnableCollision(true);
	SetActorLocationAndRotation(Spot, FRotationMatrix::MakeFromXZ(F, Up).Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
	if (M)
	{
		M->SetGravityDirection(-Up);
		M->Velocity = FVector::ZeroVector;
		M->SetMovementMode(MOVE_Falling);
	}
	ApplySpeeds();
}

void APlanetCharacter::PoseSeated(float DeltaSeconds)
{
	if (!Seat.IsValid()) return;
	const EPlanetSeatPose Pose = EPlanetSeatPose(SeatPose);
	const APlanetBoard* B = Board.Get();
	const bool bWriting = B && B->bShowWriter;
	for (UStaticMeshComponent* F : Flames) F->SetVisibility(false);
	AnkleL->SetRelativeRotation(FRotator::ZeroRotator);
	AnkleR->SetRelativeRotation(FRotator::ZeroRotator);

	if (Pose == EPlanetSeatPose::Sit)
	{
		const float Lean = bWriting ? -20.f : -3.f;
		BodyPivot->SetRelativeRotation(FRotator(Lean, 0.f, 0.f));
		LegL->SetRelativeRotation(FRotator(85.f - Lean, 0.f, -4.f));
		LegR->SetRelativeRotation(FRotator(85.f - Lean, 0.f, 4.f));
		KneeL->SetRelativeRotation(FRotator(-88.f, 0.f, 0.f));
		KneeR->SetRelativeRotation(FRotator(-88.f, 0.f, 0.f));
		if (bWriting)
		{
			// Right hand follows the pen, left hand rests on the desk beside the page
			const FVector Up = SeatHip.GetUnitAxis(EAxis::Z);
			const FVector Pen = B->UVToWorld(bPenOnBoard ? PenUV : FVector2D(0.5f, 0.6f)) + Up * (bPenDown ? 1.5f : 4.f);
			ReachArm(1, Pen, FVector(-0.3f, -1.f, -0.7f));
			ReachArm(0, B->UVToWorld(FVector2D(-0.12f, 0.75f)) + Up * 3.f, FVector(-0.3f, 1.f, -0.7f));
			HeadPivot->SetRelativeRotation(FRotator(-28.f, 0.f, 0.f));
		}
		else
		{
			// hands resting on the thighs, elbows a little out
			const FTransform BodyT = BodyPivot->GetComponentTransform();
			for (int32 i = 0; i < 2; ++i)
			{
				const float s = i == 0 ? 1.f : -1.f;
				ReachArm(i, BodyT.TransformPosition(FVector(30.f, s * 11.5f, 12.f)), FVector(-0.5f, s * 0.8f, -0.4f));
			}
		}
	}
	else if (Pose == EPlanetSeatPose::Lie)
	{
		BodyPivot->SetRelativeRotation(FRotator::ZeroRotator);
		LegL->SetRelativeRotation(FRotator(3.f, 0.f, -3.f));
		LegR->SetRelativeRotation(FRotator(3.f, 0.f, 3.f));
		KneeL->SetRelativeRotation(FRotator(-6.f, 0.f, 0.f));
		KneeR->SetRelativeRotation(FRotator(-4.f, 0.f, 0.f));
		ArmL->SetRelativeRotation(FRotator(4.f, 0.f, -12.f));
		ArmR->SetRelativeRotation(FRotator(4.f, 0.f, 12.f));
		ElbowL->SetRelativeRotation(FRotator(14.f, 0.f, 0.f));
		ElbowR->SetRelativeRotation(FRotator(14.f, 0.f, 0.f));
		HeadPivot->SetRelativeRotation(FRotator(8.f, 0.f, 0.f));
	}
	else // Recline
	{
		BodyPivot->SetRelativeRotation(FRotator::ZeroRotator);
		LegL->SetRelativeRotation(FRotator(42.f, 0.f, -4.f));
		LegR->SetRelativeRotation(FRotator(42.f, 0.f, 4.f));
		KneeL->SetRelativeRotation(FRotator(-10.f, 0.f, 0.f));
		KneeR->SetRelativeRotation(FRotator(-4.f, 0.f, 0.f));
		ArmL->SetRelativeRotation(FRotator(26.f, 0.f, -14.f));
		ArmR->SetRelativeRotation(FRotator(26.f, 0.f, 14.f));
		ElbowL->SetRelativeRotation(FRotator(70.f, 0.f, 0.f));
		ElbowR->SetRelativeRotation(FRotator(70.f, 0.f, 0.f));
		HeadPivot->SetRelativeRotation(FRotator(-28.f, 0.f, 0.f));
	}
}

// ------------------------------------------------------------------------------------------
// Writing
// ------------------------------------------------------------------------------------------

void APlanetCharacter::StartWriting(APlanetBoard* InBoard)
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!InBoard || !PC || DrivenCar) return;
	if (PlanetUser::IsVisiting())
	{
		Toast(TEXT("这是别人的星球，板子上不能写字（主人的备忘录只在主人那儿）"));
		return;
	}
	if (Held.IsValid()) Release(false);
	if (APlanetSeat* Desk = InBoard->DeskSeat.Get())
	{
		if (Seat.Get() != Desk)
		{
			if (Desk->IsOccupied()) return;
			SitOn(Desk);
			if (Seat.Get() != Desk) return;
		}
	}
	else if (Seat.IsValid())
	{
		StandUp();
	}
	if (!Seat.IsValid())
	{
		GetCharacterMovement()->StopMovementImmediately();
	}
	Board = InBoard;
	WriteTime = 0.f;
	bPenDown = false;
	bPenOnBoard = false;
	if (InBoard->bShowWriter) SetHeadHidden(true);
	else VisualRoot->SetVisibility(false, true);
	PC->SetViewTargetWithBlend(InBoard, 0.45f, VTBlend_Cubic);
	SetCursorMode(true);
	Focus = nullptr;
	if (InBoard->IsTyped()) OpenTextEditor(InBoard);
}

static constexpr float BoardClickDist = 2500.f;

APlanetBoard* APlanetCharacter::FindBoardOnRay(const FVector& O, const FVector& D, float MaxDist, FVector2D* OutUV) const
{
	UWorld* W = GetWorld();
	if (!W) return nullptr;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetBoardClick), false, this);
	if (const APlanetProp* H = Held.Get()) Params.AddIgnoredActor(H);
	FHitResult Hit;
	const bool bHit = W->LineTraceSingleByChannel(Hit, O, O + D * MaxDist, ECC_Visibility, Params);
	APlanetBoard* Best = nullptr;
	float BestT = MaxDist;
	for (TActorIterator<APlanetBoard> It(W); It; ++It)
	{
		FVector2D UV(-1.f, -1.f);
		if (!It->RayToUV(O, D, UV)) continue;
		const float T = FVector::Dist(O, It->UVToWorld(UV));
		// Something else in front hides it (its own frame / bezel doesn't)
		if (T > BestT || (bHit && Hit.GetActor() != *It && T > Hit.Distance + 40.f)) continue;
		Best = *It;
		BestT = T;
		if (OutUV) *OutUV = UV;
	}
	return Best;
}

bool APlanetCharacter::ClickBoardAt(float X, float Y)
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!PC || Board.IsValid() || IsPanelOpen() || DrivenCar || IsPhotoMode()) return false;
	FVector O, D;
	if (!PC->DeprojectScreenPositionToWorld(X, Y, O, D)) return false;
	APlanetBoard* B = FindBoardOnRay(O, D, BoardClickDist);
	if (!B) return false;
	// A board with its own desk sits you down there: only from nearby
	if (const APlanetSeat* Desk = B->DeskSeat.Get())
	{
		if (FVector::Dist(Desk->GetActorLocation(), GetActorLocation()) > 600.f)
		{
			Toast(FString::Printf(TEXT("走近%s再写"), *B->DisplayName));
			return true;
		}
	}
	if (Activity != EPlanetActivity::None) StopActivity();
	StartWriting(B);
	return true;
}

void APlanetCharacter::ClickWhileWriting(float X, float Y)
{
	APlanetBoard* B = Board.Get();
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!B || !PC) return;
	FVector O, D;
	if (!PC->DeprojectScreenPositionToWorld(X, Y, O, D)) { StopWriting(); return; }
	FVector2D UV(-1.f, -1.f);
	B->RayToUV(O, D, UV);
	// A little slack round the edge, so a stroke started just off the board doesn't end the writing
	if (UV.X >= -0.06f && UV.X <= 1.06f && UV.Y >= -0.06f && UV.Y <= 1.06f) return;
	APlanetBoard* Other = FindBoardOnRay(O, D, BoardClickDist);
	StopWriting();   // saves
	PlanetAudio::Play2D(this, TEXT("Click"), 0.2f);
	if (Other && Other != B && !Other->DeskSeat.IsValid()) StartWriting(Other);
}

void APlanetCharacter::StopWriting()
{
	CloseTextEditor();
	APlanetBoard* B = Board.Get();
	Board = nullptr;
	bPenDown = false;
	bPenOnBoard = false;
	if (B) B->Save();
	VisualRoot->SetVisibility(true, true);
	for (UStaticMeshComponent* F : Flames) F->SetVisibility(false);
	SetHeadHidden(bFirstPerson);
	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		PC->SetViewTargetWithBlend(this, 0.4f, VTBlend_Cubic);
	}
	SetCursorMode(IsPanelOpen());
}

void APlanetCharacter::TickWriting(float DeltaSeconds)
{
	APlanetBoard* B = Board.Get();
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!B || !PC) return;
	WriteTime += DeltaSeconds;

	if (B->IsTyped())
	{
		// The keys belong to the text box; Esc / Ctrl+Enter in it asks to finish
		if (bTextEditDone) { StopWriting(); return; }
		// A click / tap outside the text box: on the board keeps typing, anywhere else saves and leaves.
		// Desktop: the box's backdrop catches it (the game gets no input while typing). Phone: it comes as the pointer.
		if (bTextClickOutside)
		{
			bTextClickOutside = false;
			int32 VW = 0, VH = 0;
			PC->GetViewportSize(VW, VH);
			if (WriteTime > 0.3f) { ClickWhileWriting(TextClickFrac.X * VW, TextClickFrac.Y * VH); return; }
		}
		float TX = 0.f, TY = 0.f;
		if (WriteTime > 0.3f && APlanetPlayerController::IsTouchUI() && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton)
			&& APlanetPlayerController::GetPointer(PC, TX, TY))
		{
			ClickWhileWriting(TX, TY);
			return;
		}
		if (TextEditorBox.IsValid() && FSlateApplication::IsInitialized() && !TextEditorBox->HasKeyboardFocus()
			&& FSlateApplication::Get().GetActiveTopLevelWindow().IsValid())
		{
			FSlateApplication::Get().SetKeyboardFocus(TextEditorBox, EFocusCause::SetDirectly);
		}
		return;
	}

	for (int32 i = 0; i < B->GetSpec().Inks.Num() && i < 4; ++i)
	{
		static const FKey Keys[4] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
		if (PC->WasInputKeyJustPressed(Keys[i])) B->Ink = i;
	}
	if (PC->WasInputKeyJustPressed(EKeys::C))
	{
		B->Clear();
		Toast(FString::Printf(TEXT("%s已擦干净"), *B->DisplayName));
	}

	float X = 0.f, Y = 0.f;
	bPenOnBoard = false;
	if (!APlanetPlayerController::GetPointer(PC, X, Y)) { bPenDown = false; return; }
	FVector O, D;
	if (!PC->DeprojectScreenPositionToWorld(X, Y, O, D)) { bPenDown = false; return; }
	FVector2D UV;
	bPenOnBoard = B->RayToUV(O, D, UV);
	if (bPenOnBoard) PenUV = FVector2D(FMath::Clamp(UV.X, 0.f, 1.f), FMath::Clamp(UV.Y, 0.f, 1.f));
	if (!bPenOnBoard && WriteTime > 0.5f && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		ClickWhileWriting(X, Y);
		if (Board.Get() != B) return;
	}

	const bool bDraw = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	const bool bErase = PC->IsInputKeyDown(EKeys::RightMouseButton);
	bErasing = bErase && !bDraw;
	// Wait for the camera to arrive, so the first click that started writing doesn't leave a mark
	if ((bDraw || bErase) && bPenOnBoard && WriteTime > 0.5f)
	{
		B->Stroke(bPenDown ? LastUV : PenUV, PenUV, bErasing);
		LastUV = PenUV;
		bPenDown = true;
	}
	else
	{
		bPenDown = false;
	}
}

void APlanetCharacter::OpenTextEditor(APlanetBoard* InBoard)
{
	CloseTextEditor();
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!VC || !PC || !InBoard) return;

	TWeakObjectPtr<APlanetBoard> WeakBoard = InBoard;
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	const FString Hint = bTouch
		? FString::Printf(TEXT("%s · 直接打字 · 换行键 换行 · 点「写完」或点别处保存"), *InBoard->DisplayName)
		: FString::Printf(TEXT("%s · 直接打字（可以用中文输入法）· Enter 换行 · Esc / Ctrl+Enter / 点别处 写完（自动保存）"), *InBoard->DisplayName);
	// On a phone the on-screen keyboard comes up from below: keep the box at the top, under "返回"
	TSharedRef<SWidget> EditorBox = SNew(SBox)
	.HAlign(HAlign_Center)
	.VAlign(bTouch ? VAlign_Top : VAlign_Bottom)
	.Padding(bTouch ? FMargin(0.f, 110.f, 0.f, 0.f) : FMargin(0.f, 0.f, 0.f, 20.f))
	[
		SNew(SBox)
		.WidthOverride(820.f)
		.HeightOverride(190.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.08f, 0.82f))
			.Padding(FMargin(10.f))
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(2.f, 0.f, 2.f, 6.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Hint))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11))
						.ColorAndOpacity(FLinearColor(0.75f, 0.82f, 0.92f))
					]
					// Finishing without a keyboard (phones have no Esc): part of the box, so it always gets the tap
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(10.f, 0.f, 0.f, 0.f))
					[
						SNew(SButton)
						.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
						.ContentPadding(FMargin(0.f))
						.OnClicked_Lambda([WeakMe]()
						{
							if (WeakMe.IsValid()) WeakMe->bTextEditDone = true;
							return FReply::Handled();
						})
						[
							SNew(SBorder)
							.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
							.BorderBackgroundColor(FLinearColor(0.92f, 0.93f, 0.95f, 1.f))
							.Padding(FMargin(22.f, 6.f))
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("写完")))
								.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
								.ColorAndOpacity(FLinearColor(0.02f, 0.025f, 0.035f))
							]
						]
					]
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				[
					SAssignNew(TextEditorBox, SMultiLineEditableTextBox)
					.Text(FText::FromString(InBoard->GetTypedText()))
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15))
					.AutoWrapText(true)
					.OnTextChanged_Lambda([WeakBoard](const FText& T)
					{
						if (WeakBoard.IsValid()) WeakBoard->SetTypedText(T.ToString());
					})
					.OnKeyDownHandler_Lambda([WeakMe](const FGeometry&, const FKeyEvent& E)
					{
						const bool bDone = E.GetKey() == EKeys::Escape || (E.GetKey() == EKeys::Enter && (E.IsControlDown() || E.IsCommandDown()));
						if (!bDone) return FReply::Unhandled();
						// Closed on the next tick: don't tear the widget down inside its own key handler
						if (WeakMe.IsValid()) WeakMe->bTextEditDone = true;
						return FReply::Handled();
					})
				]
			]
		]
	];
	if (bTouch)
	{
		// Taps outside the box go on to the game (touch controls, the pointer)
		TextEditorRoot = EditorBox;
	}
	else
	{
		SAssignNew(TextEditorRoot, SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.Visibility(EVisibility::Visible)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("NoBrush")))
			.OnMouseButtonDown_Lambda([WeakMe](const FGeometry& G, const FPointerEvent& E)
			{
				if (APlanetCharacter* Me = WeakMe.Get())
				{
					const FVector2D L = FVector2D(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
					const FVector2D S = FVector2D(G.GetLocalSize());
					Me->TextClickFrac = FVector2D(L.X / FMath::Max(S.X, 1.0), L.Y / FMath::Max(S.Y, 1.0));
					Me->bTextClickOutside = true;
				}
				return FReply::Handled();
			})
		]
		+ SOverlay::Slot()
		[
			EditorBox
		];
	}
	bTextClickOutside = false;
	VC->AddViewportWidgetContent(TextEditorRoot.ToSharedRef(), 50);
	bTextEditDone = false;

	if (bTouch)
	{
		// Game and UI: a tap outside the box still reaches the touch controls ("返回" ends the writing)
		FInputModeGameAndUI Mode;
		Mode.SetWidgetToFocus(TextEditorBox);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
	else
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(TextEditorBox);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	PC->bShowMouseCursor = true;
	PC->CurrentMouseCursor = EMouseCursor::TextEditBeam;
	TextEditorBox->GoTo(ETextLocation::EndOfDocument);
}

void APlanetCharacter::CloseTextEditor()
{
	if (TextEditorBox.IsValid())
	{
		if (APlanetBoard* B = Board.Get()) B->SetTypedText(TextEditorBox->GetText().ToString());
	}
	if (TextEditorRoot.IsValid())
	{
		if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) VC->RemoveViewportWidgetContent(TextEditorRoot.ToSharedRef());
	}
	TextEditorRoot.Reset();
	TextEditorBox.Reset();
	bTextEditDone = false;
}

// ------------------------------------------------------------------------------------------
// First person and the world clock panel
// ------------------------------------------------------------------------------------------

void APlanetCharacter::SetHeadHidden(bool bHide)
{
	for (UStaticMeshComponent* C : BodyParts)
	{
		if (C && C->GetAttachParent() == HeadPivot) C->SetOwnerNoSee(bHide);
	}
	bSkinHeadHidden = bHide;   // the skinned head is shrunk away instead (see UpdateSkinnedBody)

}

void APlanetCharacter::SetFirstPerson(bool bOn)
{
	if (bOn == bFirstPerson) return;
	bFirstPerson = bOn;
	if (bOn)
	{
		ArmBeforeFirstPerson = FMath::Max(TargetArmLength, DrivenCar ? 950.f : 300.f);
		TargetArmLength = 0.f;
		CameraBoom->TargetArmLength = 0.f;
		CameraBoom->bEnableCameraLag = false;
		CameraBoom->bDoCollisionTest = false;
		bFPEyeValid = false;
		UpdateFirstPersonCamera(0.f);
	}
	else
	{
		TargetArmLength = ArmBeforeFirstPerson;
		CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, 70.f));
		bFPEyeValid = false;
		CameraBoom->bEnableCameraLag = true;
		CameraBoom->bDoCollisionTest = true;
	}
	SetHeadHidden(bOn);
}

void APlanetCharacter::UpdateFirstPersonCamera(float DeltaSeconds)
{
	if (!bFirstPerson || !HeadPivot) { bFPEyeValid = false; return; }
	// The eyes: where the head actually is (sitting, bending under a load, lying in bed, swimming, the walk's bob),
	// or the driver's seat of a car, which hides its driver
	FVector Eye;
	if (DrivenCar && !DrivenCar->ShowsDriver())
	{
		Eye = DrivenCar->GetSeatParent()->GetComponentTransform().TransformPosition(DrivenCar->GetDriverEyeOffset());
	}
	else
	{
		Eye = HeadPivot->GetComponentTransform().TransformPosition(FVector(10.f, 0.f, 14.5f));
	}
	const FVector Rel = GetActorTransform().InverseTransformPositionNoScale(Eye);
	// Light smoothing takes the jitter out of the procedural pose without lagging behind the body
	FPEye = (bFPEyeValid && DeltaSeconds > 0.f) ? FMath::VInterpTo(FPEye, Rel, DeltaSeconds, 30.f) : Rel;
	bFPEyeValid = true;
	CameraBoom->SetRelativeLocation(FPEye);
}

void APlanetCharacter::OnHitByProp(APlanetProp* P, float ImpactSpeed, const FVector& Dir)
{
	if (!P) return;
	const float Momentum = P->GetMass() * ImpactSpeed;   // kg·cm/s
	if (Momentum < 120.f) return;                         // a beach ball or a rubber duck just bounces off
	UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector Up = -M->GetGravityDirection();
	const FVector Flat = FVector::VectorPlaneProject(Dir, Up).GetSafeNormal();
	FlinchStrength = FMath::Clamp(Momentum / 2500.f, 0.25f, 1.f);
	FlinchTime = 0.45f;
	FlinchDir = Flat;
	// The push you really get from it (you weigh about 70 kg): small, your feet mostly hold you
	if (!Seat.IsValid() && !DrivenCar && (M->IsMovingOnGround() || M->IsFalling()))
	{
		M->Velocity += Flat * FMath::Min(Momentum * 1.4f / 70.f, 260.f);
	}
	if (Momentum > 3000.f) DailyMessage(FString::Printf(TEXT("好疼！被%s狠狠砸了一下"), *P->DisplayName), FLinearColor(1.f, 0.6f, 0.5f));
	else if (Momentum > 450.f) DailyMessage(FString::Printf(TEXT("哎哟！被%s砸到了"), *P->DisplayName), FLinearColor(1.f, 0.8f, 0.6f));
}

void APlanetCharacter::TickFlinch(float DeltaSeconds)
{
	const bool bFree = !Seat.IsValid() && !DrivenCar;
	if (FlinchTime > 0.f && bFree)
	{
		FlinchTime = FMath::Max(0.f, FlinchTime - DeltaSeconds);
		const float t = 1.f - FlinchTime / 0.45f;
		const float Env = t < 0.18f ? t / 0.18f : FMath::Square(1.f - (t - 0.18f) / 0.82f);
		// Knocked back from the feet, away from the hit
		const FVector L = GetActorTransform().InverseTransformVectorNoScale(FlinchDir);
		const float A = 10.f * FlinchStrength * Env;
		VisualRoot->SetRelativeRotation(FRotator(-L.X * A, 0.f, -L.Y * A));
		bFlinchPosed = true;
	}
	else if (bFlinchPosed)
	{
		FlinchTime = 0.f;
		bFlinchPosed = false;
		if (bFree) VisualRoot->SetRelativeRotation(FRotator::ZeroRotator);
	}
}

void APlanetCharacter::ToggleClockPanel()
{
	bClockPanel = !bClockPanel;
	bRocketPanel = false;
	if (bClockPanel)
	{
		if (Board.IsValid()) StopWriting();
		const UPlanetMovementComponent* M = GetPlanetMovement();
		const APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
		PanelSel = P ? P->GetClockCity() : -1;
	}
	SetCursorMode(bClockPanel);
}

void APlanetCharacter::OpenRocketPanel(APlanetRocketStation* Station)
{
	if (!Station) return;
	if (!bClockPanel) ToggleClockPanel();
	bRocketPanel = true;
	RocketPanelStation = Station;
	PanelSel = 0;
}

APlanetRocketStation* APlanetCharacter::GetRocketPanelStation() const
{
	return bRocketPanel ? RocketPanelStation.Get() : nullptr;
}

void APlanetCharacter::TickRocketPanel()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	APlanetRocketStation* St = RocketPanelStation.Get();
	APlanetRocket* R = St ? St->Rocket.Get() : nullptr;
	if (!PC || !St || !R || !R->IsParkedAt(St))
	{
		ToggleClockPanel();   // the rocket left, or there is none
		return;
	}
	const TArray<APlanetRocketStation*> Dest = St->Destinations();
	const int32 N = Dest.Num();
	if (N == 0) { ToggleClockPanel(); return; }
	auto Go = [&](int32 i)
	{
		if (!Dest.IsValidIndex(i)) return;
		ToggleClockPanel();
		R->Launch(this, Dest[i]);
	};
	if (PC->WasInputKeyJustPressed(EKeys::Down)) PanelSel = (PanelSel + 1) % N;
	if (PC->WasInputKeyJustPressed(EKeys::Up)) PanelSel = (PanelSel + N - 1) % N;
	PanelSel = FMath::Clamp(PanelSel, 0, N - 1);
	for (int32 k = 0; k < FMath::Min(N, 9); ++k)
	{
		static const FKey Digits[9] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		if (PC->WasInputKeyJustPressed(Digits[k])) { Go(k); return; }
	}
	if (PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::SpaceBar)) { Go(PanelSel); return; }
	if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		float X = 0.f, Y = 0.f;
		int32 Hit = -2;
		const APlanetHUD* HUD = Cast<APlanetHUD>(PC->GetHUD());
		if (HUD && APlanetPlayerController::GetPointer(PC, X, Y) && HUD->ClockPanelHit(FVector2D(X, Y), Hit))
		{
			if (Hit == -1) ToggleClockPanel();   // the close button
			else Go(Hit);
		}
	}
}

void APlanetCharacter::TickClockPanel()
{
	if (bRocketPanel) { TickRocketPanel(); return; }
	APlayerController* PC = Cast<APlayerController>(Controller);
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!PC || !P) return;
	const int32 N = PlanetClock::Cities().Num();
	auto Apply = [&](int32 City)
	{
		P->SetClockCity(City);
		PanelSel = City;
		Toast(FString::Printf(TEXT("天空现在跟随：%s"), *P->GetClockPlaceName()));
	};
	if (PC->WasInputKeyJustPressed(EKeys::Down)) PanelSel = FMath::Min(PanelSel + 1, N - 1);
	if (PC->WasInputKeyJustPressed(EKeys::Up)) PanelSel = FMath::Max(PanelSel - 1, -1);
	if (PC->WasInputKeyJustPressed(EKeys::Enter)) Apply(PanelSel);
	if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		float X = 0.f, Y = 0.f;
		int32 Hit = -2;
		const APlanetHUD* HUD = Cast<APlanetHUD>(PC->GetHUD());
		if (HUD && APlanetPlayerController::GetPointer(PC, X, Y) && HUD->ClockPanelHit(FVector2D(X, Y), Hit)) Apply(Hit);
	}
}
