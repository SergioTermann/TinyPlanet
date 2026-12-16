// The star map (M) and teleporting between towers.
//
// Towers are placed once the planet has its villa (PlanetWaypoint.cpp). Walking up to one lights it. The map pulls
// the camera far out to a view of the whole globe: drag (or WASD) to turn it, scroll to zoom, click a tower's
// icon or its row in the list, then "传送" / Enter. The screen fades to black, the explorer is put down in front
// of that tower, and it fades back in.

#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetWaypoint.h"
#include "PlanetWorld.h"
#include "PlanetHUD.h"
#include "PlanetVehicle.h"
#include "PlanetMovementComponent.h"
#include "PlanetPlayerController.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

namespace PlanetMapDetail
{
	constexpr float OpenBlend = 0.7f;      // camera pull-out when the map opens
	constexpr float CloseBlend = 0.5f;
	constexpr float FadeOut = 0.35f;       // to black before the jump
	constexpr float FadeIn = 0.6f;         // and back
	constexpr float ActivateDist = 650.f;  // walk this close to a tower to light it
	constexpr float DefaultDist = 5.2f;    // camera distance in planet radii
	constexpr float MinDist = 2.0f, MaxDist = 8.f;
}

void APlanetCharacter::TickWaypoints(float DeltaSeconds)
{
	using namespace PlanetMapDetail;
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!P) return;

	if (!bWaypointsPlaced && P->HasHome())
	{
		bWaypointsPlaced = true;
		TArray<APlanetWaypoint*> Placed;
		APlanetWaypoint::SpawnAll(P, Placed);
		for (APlanetWaypoint* W : Placed) Waypoints.Add(W);
	}

	// Light up towers you walk (or drive, fly, swim) up to
	for (APlanetWaypoint* W : Waypoints)
	{
		if (!W || W->IsActive() || TeleportPhase != 0) continue;
		if (FVector::Dist(GetActorLocation(), W->GetActorLocation()) < ActivateDist)
		{
			W->SetActive(true, true);
			UE_LOG(LogTemp, Log, TEXT("Waypoint lit: %s"), *W->GetPlaceName());
			TArray<APlanetWaypoint*> All;
			for (APlanetWaypoint* X : Waypoints) All.Add(X);
			APlanetWaypoint::SaveUnlocked(All);
			int32 Lit = 0;
			for (APlanetWaypoint* X : Waypoints) Lit += X && X->IsActive() ? 1 : 0;
			Toast(FString::Printf(TEXT("已激活传送点：%s（%d/%d）· 按 M 打开星图就能传送到这里"), *W->GetPlaceName(), Lit, Waypoints.Num()));
		}
	}

	// Teleport fade: out, jump, in
	if (TeleportPhase == 1)
	{
		TeleportFade = FMath::Min(1.f, TeleportFade + DeltaSeconds / FadeOut);
		if (TeleportFade >= 1.f)
		{
			if (Waypoints.IsValidIndex(TeleportTo) && Waypoints[TeleportTo]) ArriveAt(Waypoints[TeleportTo]);
			TeleportPhase = 2;
		}
	}
	else if (TeleportPhase == 2)
	{
		TeleportFade = FMath::Max(0.f, TeleportFade - DeltaSeconds / FadeIn);
		if (TeleportFade <= 0.f)
		{
			TeleportPhase = 0;
			CameraBoom->bEnableCameraLag = !bFirstPerson;
		}
	}

	if (PC && TeleportPhase == 0 && PC->WasInputKeyJustPressed(EKeys::M)) ToggleMap();
	if (bMapOpen) TickMap(DeltaSeconds);
}

void APlanetCharacter::ToggleMap()
{
	using namespace PlanetMapDetail;
	APlayerController* PC = Cast<APlayerController>(Controller);
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!PC || !P || (IsOnRocket() && !bMapOpen)) return;
	PlanetAudio::Play2D(this, bMapOpen ? TEXT("UIClose") : TEXT("UIOpen"), 0.5f);

	if (bMapOpen)
	{
		bMapOpen = false;
		bMapPressed = false;
		PC->SetViewTargetWithBlend(this, CloseBlend, VTBlend_Cubic);
		SetCursorMode(IsPanelOpen());
		return;
	}

	if (M->IsOnSatellite())
	{
		Toast(FString::Printf(TEXT("%s上没有传送塔：坐火箭回去，或按 H 直接回家"), M->GetPlanet() ? *M->GetPlanet()->GetPlanetName() : TEXT("这里")));
		return;
	}
	if (bClockPanel) ToggleClockPanel();
	if (Board.IsValid()) StopWriting();
	if (IsPhotoMode()) StopActivity();
	if (DrivenCar) DrivenCar->SetDriveInput(0.f, 0.f);
	bMapOpen = true;
	MapTime = 0.f;
	bMapPressed = bMapDragged = bMapTurning = false;

	if (!MapCam)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		MapCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, Params);
		if (MapCam)
		{
			MapCam->GetCameraComponent()->SetFieldOfView(50.f);
			MapCam->GetCameraComponent()->bConstrainAspectRatio = false;
		}
	}
	if (!MapCam) { bMapOpen = false; return; }

	// Start looking straight down at where you are, with your facing pointing up the screen
	const FVector Up = (GetActorLocation() - P->GetPlanetCenter()).GetSafeNormal();
	FVector Fwd = FVector::VectorPlaneProject(GetActorForwardVector(), Up).GetSafeNormal();
	if (Fwd.IsNearlyZero()) Fwd = FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal();
	MapQ = FRotationMatrix::MakeFromXZ(-Up, Fwd).ToQuat();
	MapDist = MapDistTarget = P->GetRadius() * DefaultDist;

	// Pre-select the nearest lit tower
	if (!Waypoints.IsValidIndex(MapSel))
	{
		float Best = BIG_NUMBER;
		for (int32 i = 0; i < Waypoints.Num(); ++i)
		{
			if (!Waypoints[i] || !Waypoints[i]->IsActive()) continue;
			const float D = FVector::Dist(Waypoints[i]->GetActorLocation(), GetActorLocation());
			if (D < Best) { Best = D; MapSel = i; }
		}
	}
	UpdateMapCamera();
	PC->SetViewTargetWithBlend(MapCam, OpenBlend, VTBlend_Cubic);
	SetCursorMode(true);
}

void APlanetCharacter::UpdateMapCamera()
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!MapCam || !P) return;
	const FVector Pos = P->GetPlanetCenter() - MapQ.GetForwardVector() * MapDist;
	MapCam->SetActorLocationAndRotation(Pos, MapQ.Rotator());
}

void APlanetCharacter::MapZoom(float Wheel)
{
	using namespace PlanetMapDetail;
	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!P || Wheel == 0.f) return;
	MapDistTarget = FMath::Clamp(MapDistTarget * (Wheel > 0.f ? 0.85f : 1.18f), P->GetRadius() * MinDist, P->GetRadius() * MaxDist);
}

void APlanetCharacter::SelectWaypoint(int32 Index, bool bTurnGlobe)
{
	if (!Waypoints.IsValidIndex(Index) || !Waypoints[Index]) return;
	MapSel = Index;
	if (bTurnGlobe)
	{
		UPlanetMovementComponent* M = GetPlanetMovement();
		const APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
		if (!P) return;
		const FVector Target = -(Waypoints[Index]->GetActorLocation() - P->GetPlanetCenter()).GetSafeNormal();
		MapQTarget = (FQuat::FindBetweenNormals(MapQ.GetForwardVector(), Target) * MapQ).GetNormalized();
		bMapTurning = true;
	}
}

void APlanetCharacter::TickMap(float DeltaSeconds)
{
	using namespace PlanetMapDetail;
	APlayerController* PC = Cast<APlayerController>(Controller);
	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!PC || !P) return;
	MapTime += DeltaSeconds;
	MapDist = FMath::FInterpTo(MapDist, MapDistTarget, DeltaSeconds, 8.f);
	const float ZoomScale = MapDist / (P->GetRadius() * DefaultDist);

	// Turn the globe: the camera orbits the planet centre; F is the view direction
	auto Turn = [&](const FVector& NewF)
	{
		const FVector F = MapQ.GetForwardVector();
		MapQ = (FQuat::FindBetweenNormals(F, NewF.GetSafeNormal()) * MapQ).GetNormalized();
		bMapTurning = false;
	};
	if (bMapTurning)
	{
		MapQ = FQuat::Slerp(MapQ, MapQTarget, 1.f - FMath::Exp(-6.f * DeltaSeconds)).GetNormalized();
		if (MapQ.AngularDistance(MapQTarget) < 0.002f) bMapTurning = false;
	}

	if (TeleportPhase == 0)
	{
		const FVector F = MapQ.GetForwardVector(), Rt = MapQ.GetRightVector(), Upv = MapQ.GetUpVector();
		// Keyboard: WASD / arrows pan over the surface (left / right arrows only; up / down pick in the list)
		float KX = (PC->IsInputKeyDown(EKeys::D) || PC->IsInputKeyDown(EKeys::Right) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::A) || PC->IsInputKeyDown(EKeys::Left) ? 1.f : 0.f);
		float KY = (PC->IsInputKeyDown(EKeys::W) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::S) ? 1.f : 0.f);
		// a gamepad / the touch stick pans too
		const float SX = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX), SY = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
		if (FMath::Abs(SX) > 0.15f && KX == 0.f) KX = SX;
		if (FMath::Abs(SY) > 0.15f && KY == 0.f) KY = SY;
		if (KX != 0.f || KY != 0.f)
		{
			const float A = 1.1f * DeltaSeconds * FMath::Clamp(ZoomScale, 0.3f, 1.5f);
			Turn(F - Rt * KX * A - Upv * KY * A);
		}

		// Mouse: drag to turn, click to pick
		float MX = 0.f, MY = 0.f;
		const bool bMouse = APlanetPlayerController::GetPointer(PC, MX, MY);
		const FVector2D Mouse(MX, MY);
		if (bMouse && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			bMapPressed = true;
			bMapDragged = false;
			MapPressPos = MapLastMouse = Mouse;
		}
		if (bMapPressed && bMouse && PC->IsInputKeyDown(EKeys::LeftMouseButton))
		{
			if (FVector2D::Distance(Mouse, MapPressPos) > 5.f) bMapDragged = true;
			if (bMapDragged)
			{
				const FVector2D Delta = Mouse - MapLastMouse;
				int32 VW = 0, VH = 0;
				PC->GetViewportSize(VW, VH);
				const float K = 2.6f / FMath::Max(VH, 1) * ZoomScale;   // a full-height drag turns the globe ~150 deg
				if (!Delta.IsNearlyZero()) Turn(F + Rt * Delta.X * K - Upv * Delta.Y * K);
			}
			MapLastMouse = Mouse;
		}
		if (bMapPressed && !PC->IsInputKeyDown(EKeys::LeftMouseButton))
		{
			bMapPressed = false;
			int32 Index = -1, Kind = -1;
			const APlanetHUD* HUD = Cast<APlanetHUD>(PC->GetHUD());
			if (!bMapDragged && HUD && HUD->MapHit(MapPressPos, Index, Kind))
			{
				if (Kind == 0) SelectWaypoint(Index, true);
				else if (Kind == 1) StartTeleport(MapSel);
				else if (Kind == 2) { ToggleMap(); return; }
			}
		}

		// List navigation and teleport
		if (Waypoints.Num() > 0)
		{
			if (PC->WasInputKeyJustPressed(EKeys::Down)) SelectWaypoint(MapSel < 0 ? 0 : (MapSel + 1) % Waypoints.Num(), true);
			if (PC->WasInputKeyJustPressed(EKeys::Up)) SelectWaypoint(MapSel < 0 ? 0 : (MapSel + Waypoints.Num() - 1) % Waypoints.Num(), true);
		}
		if (PC->WasInputKeyJustPressed(EKeys::Enter)) StartTeleport(MapSel);
	}
	UpdateMapCamera();
}

void APlanetCharacter::StartTeleport(int32 Index)
{
	if (TeleportPhase != 0 || !Waypoints.IsValidIndex(Index) || !Waypoints[Index]) return;
	APlanetWaypoint* W = Waypoints[Index];
	if (!W->IsActive())
	{
		Toast(FString::Printf(TEXT("「%s」还没有激活：先去塔旁边走一趟把它点亮"), *W->GetPlaceName()));
		return;
	}
	TeleportTo = Index;
	TeleportPhase = 1;
	TeleportFade = 0.f;
	PlanetAudio::Play2D(this, TEXT("Teleport"), 0.6f);
}

void APlanetCharacter::ArriveAt(APlanetWaypoint* W)
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (!P || !W) return;

	// Close the map at once (the screen is black)
	if (bMapOpen)
	{
		bMapOpen = false;
		bMapPressed = false;
		if (PC) PC->SetViewTarget(this);
		SetCursorMode(IsPanelOpen());
	}
	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);

	FVector Facing;
	const FVector Feet = W->GetArrivalFeet(Facing);
	const FVector Up = (Feet - P->GetPlanetCenter()).GetSafeNormal();
	const FVector Spot = Feet + Up * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 14.f);   // clear of the paving around the tower
	const FRotator Rot = FRotationMatrix::MakeFromXZ(Facing, Up).Rotator();
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Spot, Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Rot, -Up);
	else if (Controller) Controller->SetControlRotation(Rot);
	// No camera swoop across the planet
	CameraBoom->bEnableCameraLag = false;
	bFPEyeValid = false;
	Toast(FString::Printf(TEXT("已传送到：%s"), *W->GetPlaceName()));
}
