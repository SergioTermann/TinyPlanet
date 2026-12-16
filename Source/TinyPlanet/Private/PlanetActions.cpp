// The action bar, page 1 of the skill bar (keys 1-8): dash, pick things up, put them in the backpack and
// take them out again, set them down, throw them away, jump, use. Page 2 holds the everyday activities (PlanetDaily.cpp).

#include "PlanetDaily.h"
#include "PlanetAudio.h"
#include "PlanetCharacter.h"
#include "PlanetInteract.h"
#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PhysicsEngine/PhysicsHandleComponent.h"

namespace PlanetActions
{
	static const FActionInfo Infos[Num] = {
		{ TEXT("冲刺"),     TEXT("冲刺"),   TEXT("朝移动方向（站着不动就朝视线方向）快速冲出约 5 米"),        FLinearColor(0.4f, 0.85f, 1.f) },
		{ TEXT("拾取"),     TEXT("拾取"),   TEXT("拿起准星对着的、或身边最近的小物件；手里有东西会先收进背包"), FLinearColor(0.5f, 0.92f, 0.55f) },
		{ TEXT("收进背包"), TEXT("收包"),   TEXT("把手里的东西放进背包（最多 8 件，椅子这类大件放不下）"),       FLinearColor(1.f, 0.78f, 0.38f) },
		{ TEXT("从背包取出"), TEXT("取出"), TEXT("把最后放进背包的东西拿到手上"),                                 FLinearColor(1.f, 0.66f, 0.3f) },
		{ TEXT("放下"),     TEXT("放下"),   TEXT("把手里的东西轻轻放在面前的地上 / 桌上"),                        FLinearColor(0.75f, 0.8f, 0.9f) },
		{ TEXT("丢掉"),     TEXT("丢掉"),   TEXT("把手里的东西扔出去；空手时从背包里拿一件扔掉"),                 FLinearColor(1.f, 0.48f, 0.42f) },
		{ TEXT("跳跃"),     TEXT("跳跃"),   TEXT("跳起来（按住 = 喷气背包一直往上飞，松开后展翼滑翔下来）"),                           FLinearColor(0.7f, 0.7f, 1.f) },
		{ TEXT("使用"),     TEXT("使用"),   TEXT("和 E 一样：使用对着的东西、手里的东西，或上车 / 上船"),         FLinearColor(1.f, 0.86f, 0.4f) },
	};
	const FActionInfo& Get(int32 Index) { return Infos[FMath::Clamp(Index, 0, Num - 1)]; }
}

using namespace PlanetActions;
static constexpr float DashSpeed = 1500.f;   // x 0.3 s = about 4.5 m

bool APlanetCharacter::CanUseAction(int32 Index, FString* OutWhy) const
{
	auto No = [&](const TCHAR* Why) { if (OutWhy) *OutWhy = Why; return false; };
	const APlanetProp* H = Held.Get();
	int32 InPack = 0;
	for (const TWeakObjectPtr<APlanetProp>& P : Backpack) if (P.IsValid()) ++InPack;
	if (Board.IsValid() || IsPanelOpen()) return No(TEXT(""));
	if (DrivenCar && Index != Use) return No(TEXT("开车的时候用不了"));
	switch (Index)
	{
	case Dash:
		if (ActionCD[Dash] > 0.f) return No(TEXT(""));
		if (Seat.IsValid()) return No(TEXT("先站起来（空格）"));
		if (bSwimming) return No(TEXT("水里冲不起来"));
		if (GetHeldMass() > NoSprintMass) return No(TEXT("抱着这么重的东西冲不起来"));
		return true;
	case PickUp:
		if (Seat.IsValid()) return No(TEXT("先站起来（空格）"));
		if (!FindNearbyProp()) return No(TEXT("附近没有能拿的东西"));
		return true;
	case Stash:
		if (!H) return No(TEXT("手里没有东西"));
		if (!BackpackRefusal(H).IsEmpty())
		{
			if (OutWhy) *OutWhy = BackpackRefusal(H);
			return false;
		}
		return true;
	case TakeOut:
		if (InPack == 0) return No(TEXT("背包是空的"));
		if (H && !BackpackRefusal(H).IsEmpty()) return No(TEXT("手里的东西放不进背包，先放下（5）"));
		return true;
	case PutDown:
		if (!H) return No(TEXT("手里没有东西"));
		return true;
	case Throw:
		if (!H && InPack == 0) return No(TEXT("手里和背包里都没有东西"));
		if (!H && Seat.IsValid()) return No(TEXT("先站起来（空格）"));
		return true;
	case JumpUp:
		if (bSwimming) return true;
		if (IsFlyingMode() && !bJetpackHold) return No(TEXT("飞行中（按 F 落下）"));
		return true;
	case Use:
		return true;
	default:
		return false;
	}
}

APlanetProp* APlanetCharacter::FindNearbyProp() const
{
	if (APlanetProp* F = Cast<APlanetProp>(Focus.Get()))
	{
		if (F->CanCarry() && F->GetMass() <= MaxLiftMass) return F;
	}
	// Nothing under the crosshair: the closest small thing within reach, in front of or beside you
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	const FVector Chest = GetActorLocation() + Up * 20.f;
	const FVector Fwd = GetActorForwardVector();
	APlanetProp* Best = nullptr;
	float BestScore = 1e9f;
	for (TActorIterator<APlanetProp> It(GetWorld()); It; ++It)
	{
		APlanetProp* P = *It;
		if (!P->CanCarry() || P->IsHeld() || P->IsHidden() || P->GetMass() > MaxLiftMass || !P->GetBody()) continue;
		const FVector D = P->GetBody()->GetComponentLocation() - Chest;
		const float Dist = D.Size();
		if (Dist > 170.f) continue;
		const float Facing = FVector::DotProduct(FVector::VectorPlaneProject(D, Up).GetSafeNormal(), Fwd);
		if (Facing < -0.3f) continue;
		// Not through a wall or a floor
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetPickTrace), false, this);
		Q.AddIgnoredActor(P);
		if (Held.IsValid()) Q.AddIgnoredActor(Held.Get());
		if (GetWorld()->LineTraceSingleByChannel(Hit, Chest + Up * 30.f, P->GetBody()->GetComponentLocation(), ECC_Visibility, Q)) continue;
		const float Score = Dist * (1.5f - 0.5f * Facing);
		if (Score < BestScore) { BestScore = Score; Best = P; }
	}
	return Best;
}

FTransform APlanetCharacter::HandsXf(float Radius) const
{
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	FVector O, D;
	GetAim(O, D);
	FVector F = FVector::VectorPlaneProject(D, Up);
	if (!F.Normalize()) F = GetActorForwardVector();
	return FTransform(FRotationMatrix::MakeFromXZ(F, Up).ToQuat(), GetActorLocation() + Up * 28.f + F * (30.f + Radius));
}

bool APlanetCharacter::StashHeld()
{
	APlanetProp* P = Held.Get();
	if (!P) return false;
	Release(false);
	P->SetStashed(true);
	PlanetAudio::Play2D(this, TEXT("Whoosh"), 0.25f, 1.6f);
	Backpack.Add(P);
	BackpackFlash = 0.6f;
	ApplySpeeds();
	DailyMessage(FString::Printf(TEXT("把%s（%.2f kg）收进了背包 · 背包 %.1f / %.0f kg"), *P->DisplayName, P->GetMass(), GetBackpackMass(), BackpackMaxMass), Get(Stash).Color);
	return true;
}

bool APlanetCharacter::TakeOutLast(bool bQuiet)
{
	Backpack.RemoveAll([](const TWeakObjectPtr<APlanetProp>& P) { return !P.IsValid(); });
	if (Backpack.Num() == 0) return false;
	int32 Idx = Backpack.Num() - 1;
	if (Held.IsValid())
	{
		// Swap hands: what you hold goes in, the one before it comes out
		if (!StashHeld()) return false;
		Idx = Backpack.Num() - 2;
	}
	APlanetProp* P = Backpack[Idx].Get();
	Backpack.RemoveAt(Idx);
	if (Activity != EPlanetActivity::None && ActivityUsesHands()) StopActivity();
	P->SetStashed(false, HandsXf(P->GetHoldRadius()));
	PlanetAudio::Play2D(this, TEXT("Pickup"), 0.35f, 0.9f);
	Focus = P;
	Grab();
	BackpackFlash = 0.6f;
	ApplySpeeds();
	if (!bQuiet) DailyMessage(FString::Printf(TEXT("从背包里拿出了%s（%.2f kg）· 还剩 %d 件"), *P->DisplayName, P->GetMass(), Backpack.Num()), Get(TakeOut).Color);
	return Held.Get() == P;
}

void APlanetCharacter::PutDownHeld()
{
	APlanetProp* P = Held.Get();
	if (!P || !P->GetBody()) return;
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	UPrimitiveComponent* B = P->GetBody();
	const float R = P->GetHoldRadius();
	const FVector Ahead = GetActorLocation() + Up * 30.f + GetActorForwardVector() * (45.f + R);
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetPutDown), false, this);
	Q.AddIgnoredActor(P);
	const FString Name = P->DisplayName;
	Release(false);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Ahead, Ahead - Up * 260.f, ECC_Visibility, Q))
	{
		// Sitting upright on whatever is in front: the floor, a table, a counter
		const FBox Box = B->Bounds.GetBox();
		const float Below = FVector::DotProduct(B->GetComponentLocation() - Box.GetCenter(), Up) + FMath::Abs(FVector::DotProduct(Box.GetExtent(), Up.GetAbs()));
		const FQuat Q0 = FRotationMatrix::MakeFromXZ(FVector::VectorPlaneProject(B->GetForwardVector(), Up).GetSafeNormal(), Up).ToQuat();
		B->SetWorldLocationAndRotation(Hit.ImpactPoint + Up * (Below + 1.f), Q0, false, nullptr, ETeleportType::TeleportPhysics);
		B->SetPhysicsLinearVelocity(FVector::ZeroVector);
		B->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
	DailyMessage(FString::Printf(TEXT("放下了%s"), *Name), Get(PutDown).Color);
}

void APlanetCharacter::UseAction(int32 Index)
{
	FString Why;
	if (!CanUseAction(Index, &Why))
	{
		if (!Why.IsEmpty())
		{
			ActionDenied[Index] = 0.45f;
			DailyMessage(Why, FLinearColor(1.f, 0.5f, 0.45f));
		}
		return;
	}
	ActionFlash[Index] = 0.35f;
	UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector Up = -M->GetGravityDirection();
	switch (Index)
	{
	case Dash:
	{
		if (Activity != EPlanetActivity::None && Activity != EPlanetActivity::Phone) StopActivity();
		FVector O, D;
		GetAim(O, D);
		const FVector Flat = FVector::VectorPlaneProject(M->Velocity, Up);
		if (IsFlyingMode()) DashDir = (M->Velocity.Size() > 100.f ? M->Velocity : D).GetSafeNormal();
		else DashDir = (Flat.Size() > 60.f ? Flat : FVector::VectorPlaneProject(D, Up)).GetSafeNormal();
		if (DashDir.IsNearlyZero()) DashDir = GetActorForwardVector();
		DashTime = 0.3f * FMath::Lerp(1.f, GetLoadSpeedFactor(), 0.6f);
		DashLastPos = GetActorLocation();
		ActionCD[Dash] = 1.f;
		M->MaxWalkSpeed = DashSpeed;
		M->MaxFlySpeed = DashSpeed;
		M->MaxAcceleration = 20000.f;
		if (!IsFlyingMode()) SetActorRotation(FRotationMatrix::MakeFromXZ(DashDir, Up).Rotator());
		break;
	}
	case PickUp:
	{
		APlanetProp* P = FindNearbyProp();
		if (!P) break;
		if (Held.IsValid())
		{
			if (!BackpackRefusal(Held.Get()).IsEmpty()) PutDownHeld();   // doesn't fit in the bag: set it down
			else StashHeld();
		}
		if (Activity != EPlanetActivity::None && ActivityUsesHands()) StopActivity();
		// Things a little out of reach come to the hand rather than being dragged through the furniture
		if (FVector::Dist(P->GetBody()->GetComponentLocation(), HandsXf(P->GetHoldRadius()).GetLocation()) > 110.f)
		{
			P->GetBody()->SetWorldLocation(HandsXf(P->GetHoldRadius()).GetLocation(), false, nullptr, ETeleportType::TeleportPhysics);
		}
		Focus = P;
		Grab();
		if (Held.Get() == P) DailyMessage(FString::Printf(TEXT("拿起了%s"), *P->DisplayName), Get(PickUp).Color);
		break;
	}
	case Stash:
		StashHeld();
		break;
	case TakeOut:
		TakeOutLast();
		break;
	case PutDown:
		PutDownHeld();
		break;
	case Throw:
		if (!Held.IsValid())
		{
			if (!TakeOutLast(true)) break;
		}
		if (APlanetProp* P = Held.Get())
		{
			const FString Name = P->DisplayName;
			Release(true);
			DailyMessage(FString::Printf(TEXT("把%s丢了出去"), *Name), Get(Throw).Color);
		}
		break;
	case JumpUp:
		JumpPressed();
		JumpTapTimer = 0.3f;
		break;
	case Use:
		Interact();
		break;
	default: break;
	}
}

void APlanetCharacter::TickActions(float DeltaSeconds)
{
	for (int32 i = 0; i < Num; ++i)
	{
		ActionCD[i] = FMath::Max(0.f, ActionCD[i] - DeltaSeconds);
		ActionFlash[i] = FMath::Max(0.f, ActionFlash[i] - DeltaSeconds);
		ActionDenied[i] = FMath::Max(0.f, ActionDenied[i] - DeltaSeconds);
	}
	BackpackFlash = FMath::Max(0.f, BackpackFlash - DeltaSeconds);
	Backpack.RemoveAll([](const TWeakObjectPtr<APlanetProp>& P) { return !P.IsValid(); });

	if (JumpTapTimer > 0.f)
	{
		JumpTapTimer -= DeltaSeconds;
		if (JumpTapTimer <= 0.f) JumpReleased();
	}

	if (DashTime > 0.f)
	{
		UCharacterMovementComponent* M = GetCharacterMovement();
		const FVector Up = -M->GetGravityDirection();
		// Ran into something (wall, sofa, door): stop there instead of grinding along it
		const FVector Here = GetActorLocation();
		const bool bBlocked = DashTime < 0.27f && FVector::DotProduct(Here - DashLastPos, DashDir) < DashSpeed * DeltaSeconds * 0.35f;
		DashLastPos = Here;
		DashTime -= DeltaSeconds;
		if (bBlocked) DashTime = 0.f;
		else if (IsFlyingMode()) M->Velocity = DashDir * DashSpeed;
		else M->Velocity = DashDir * DashSpeed + Up * FMath::Min(0.f, FVector::DotProduct(M->Velocity, Up));
		// Dust kicked up behind the feet
		DashPuffTimer -= DeltaSeconds;
		if (DashPuffTimer <= 0.f && M->IsMovingOnGround())
		{
			DashPuffTimer = 0.03f;
			const FVector Feet = GetActorLocation() - Up * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			SpawnPuff(Feet + Up * 6.f + FMath::VRand() * 8.f, -DashDir * FMath::FRandRange(40.f, 120.f) + Up * FMath::FRandRange(20.f, 60.f),
				4.f, 16.f, 0.7f, 0.18f, FLinearColor(0.8f, 0.78f, 0.72f), 0.f);
		}
		if (DashTime <= 0.f)
		{
			DashTime = 0.f;
			ApplySpeeds();
			// Come out of it at running speed instead of stopping dead
			const FVector V = M->Velocity;
			M->Velocity = V.GetClampedToMaxSize(FMath::Max(M->MaxWalkSpeed, 600.f));
		}
	}
}
