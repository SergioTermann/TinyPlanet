// Looking at things up close.
//   X  holds a small thing up to your eyes in first person: the mouse turns it over, the wheel brings it nearer.
//      A big thing (a crate, a chair) stays where it is: you look at it in first person and the wheel zooms in.
//   Z  opens and closes whatever has a lid, a cover or a cap (see APlanetProp::FPart).

#include "PlanetCharacter.h"
#include "PlanetInteract.h"
#include "PlanetPlayerController.h"
#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "PlanetVehicle.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/PlayerController.h"

namespace
{
	const float InHandMaxMass = 3.5f;      // kg: heavier things are looked at where they stand
	const float InHandMaxRadius = 26.f;    // cm
	const float NearestSurface = 13.f;     // cm from the eyes (the near clip plane is at 10)
	const float InspectGrabReach = 290.f;  // cm from the chest: a small thing this near can be picked up to look at
	const float InPlaceReach = 330.f;      // cm: how far away a big thing can be inspected from
}

APlanetProp* APlanetCharacter::FindInspectTarget() const
{
	if (APlanetProp* H = Held.Get()) return H;
	if (APlanetProp* F = Cast<APlanetProp>(Focus.Get())) return F;
	return FindNearbyProp();
}

bool APlanetCharacter::StartInspect(APlanetProp* P, FString* OutWhy)
{
	auto No = [&](const FString& Why) { if (OutWhy) *OutWhy = Why; return false; };
	if (!P) P = FindInspectTarget();
	if (!P) return No(TEXT("附近没有可以观察的东西（对准一件东西再按 X）"));
	if (DrivenCar || Seat.IsValid() || Board.IsValid() || IsPanelOpen() || IsPhotoMode() || bSwimming) return No(TEXT("现在腾不出手来观察"));
	if (P->IsStashed()) return No(FString::Printf(TEXT("%s在背包里，先拿出来"), *P->DisplayName));
	if (P->IsEaten() || P->IsBroken() || P->IsHidden()) return No(FString::Printf(TEXT("%s现在不在"), *P->DisplayName));
	if (bInspecting) StopInspect();
	if (Activity != EPlanetActivity::None && ActivityUsesHands()) StopActivity();

	const bool bSmall = P->GetMass() <= InHandMaxMass && P->GetBoundRadius() <= InHandMaxRadius;
	if (bSmall)
	{
		if (Held.Get() != P)
		{
			if (Held.IsValid()) return No(FString::Printf(TEXT("手里拿着%s，先放下再看别的"), *Held->DisplayName));
			if (!P->CanCarry()) return No(FString::Printf(TEXT("%s现在拿不起来"), *P->DisplayName));
			const FVector Up = -GetCharacterMovement()->GetGravityDirection();
			if (FVector::Dist(P->GetBody()->GetComponentLocation(), GetActorLocation() + Up * 40.f) > InspectGrabReach) return No(FString::Printf(TEXT("%s太远了，走近一点"), *P->DisplayName));
			Focus = P;
			Grab();
			if (Held.Get() != P) return No(FString::Printf(TEXT("%s拿不起来"), *P->DisplayName));
		}
	}
	else
	{
		if (Held.Get() == P) PutDownHeld();   // too big to hold up to your eyes: set it down and look at it there
		if (FVector::Dist(P->GetBody()->GetComponentLocation(), GetActorLocation()) > InPlaceReach) return No(FString::Printf(TEXT("%s太远了，走近一点"), *P->DisplayName));
	}

	bInspecting = true;
	Inspecting = P;
	bInspectInHand = bSmall;
	bInspectWasFirstPerson = bFirstPerson;
	InspectSavedHoldRot = HoldRot;
	InspectZoom = 0.f;
	const float R = P->GetBoundRadius();
	InspectDist = FMath::Clamp(R * 5.5f, R + NearestSurface + 4.f, 62.f);
	// Start with a natural view of it: books and other flat things face you, the rest is seen a little from above
	const APlanetProp::FSpec& S = P->GetSpec();
	const bool bFlat = !S.bSphere && S.Half.Z < 0.5f * FMath::Max(S.Half.X, S.Half.Y);
	if (S.UseKind == EPlanetPropUse::Read)
	{
		InspectRot = FQuat(FVector::RightVector, FMath::DegreesToRadians(-68.f)) * FQuat(FVector::UpVector, FMath::DegreesToRadians(90.f));
	}
	else
	{
		// Keep the way it is turned in the hand, stood upright
		FQuat Rel = HoldRot;
		Rel = FQuat::FindBetweenNormals(Rel.GetUpVector(), FVector::UpVector) * Rel;
		InspectRot = FQuat(FVector::RightVector, FMath::DegreesToRadians(bFlat ? -62.f : -32.f)) * Rel;
	}
	SetFirstPerson(true);
	if (bSmall)
	{
		// Brought up to the eyes in one smooth move (and not "stuck" on the way there)
		LiftFrom = P->GetBody()->GetComponentLocation();
		LiftTime = FMath::Max(LiftTime, 0.3f);
		LiftT = 0.f;
	}
	else LookAtPoint(P->GetBody()->GetComponentLocation());

	// A little light of your own, so the inside of a box is not a black hole
	if (!InspectLight)
	{
		InspectLight = NewObject<UPointLightComponent>(this, TEXT("InspectLight"));
		InspectLight->SetupAttachment(FollowCamera);
		InspectLight->SetMobility(EComponentMobility::Movable);
		InspectLight->SetIntensityUnits(ELightUnits::Lumens);
		InspectLight->SetCastShadows(false);
		InspectLight->SetLightColor(FLinearColor(1.f, 0.96f, 0.9f));
		InspectLight->SetSourceRadius(6.f);
		InspectLight->RegisterComponent();
	}
	InspectLight->SetRelativeLocation(FVector(0.f, 9.f, 7.f));
	InspectLight->SetAttenuationRadius(bSmall ? 170.f : 520.f);
	InspectLight->SetIntensity(bSmall ? 22.f : 320.f);
	InspectLight->SetVisibility(true);
	return true;
}

void APlanetCharacter::StopInspect()
{
	if (!bInspecting) return;
	bInspecting = false;
	Inspecting = nullptr;
	if (bInspectInHand) HoldRot = InspectSavedHoldRot;
	if (InspectLight) InspectLight->SetVisibility(false);
	if (!bInspectWasFirstPerson && bFirstPerson) SetFirstPerson(false);
}

void APlanetCharacter::ToggleInspect()
{
	if (bInspecting) { StopInspect(); return; }
	FString Why;
	if (!StartInspect(nullptr, &Why)) Toast(Why);
}

void APlanetCharacter::TickInspect(float DeltaSeconds)
{
	if (!bInspecting) return;
	const APlanetProp* P = Inspecting.Get();
	bool bKeep = P && !P->IsHidden() && !P->IsBroken() && !P->IsStashed() && !DrivenCar && !Seat.IsValid() && !Board.IsValid() && !IsPhotoMode() && !bSwimming;
	if (bKeep && bInspectInHand) bKeep = Held.Get() == P;
	if (bKeep && !bInspectInHand) bKeep = Held.Get() != P && FVector::Dist(P->GetBody()->GetComponentLocation(), GetActorLocation()) < InPlaceReach + 60.f;
	if (!bKeep) StopInspect();
}

void APlanetCharacter::InspectTurn(float YawDeg, float PitchDeg, float RollDeg)
{
	// Like a ball under your fingers: dragging right brings the near side round to the right, dragging up tips it back
	InspectRot = FQuat(FVector::UpVector, FMath::DegreesToRadians(-YawDeg)) * FQuat(FVector::RightVector, FMath::DegreesToRadians(PitchDeg))
		* FQuat(FVector::ForwardVector, FMath::DegreesToRadians(RollDeg)) * InspectRot;
	InspectRot.Normalize();
}

void APlanetCharacter::InspectZoomBy(float Steps)
{
	const APlanetProp* P = Inspecting.Get();
	if (!bInspecting || !P) return;
	if (bInspectInHand)
	{
		const float R = P->GetBoundRadius();
		InspectDist = FMath::Clamp(InspectDist * FMath::Pow(0.88f, Steps), R + NearestSurface, 80.f);
	}
	else
	{
		InspectZoom = FMath::Clamp(InspectZoom + 0.14f * Steps, 0.f, 1.f);
	}
}

float APlanetCharacter::GetInspectFOV() const
{
	return bInspectInHand ? 58.f : FMath::Lerp(72.f, 20.f, InspectZoom);
}

bool APlanetCharacter::GetInspectHold(FVector& OutLocation, FQuat& OutRotation) const
{
	if (!bInspecting || !bInspectInHand || !Controller || !HeadPivot) return false;
	// From the eyes themselves, not from the camera: that only gets there once the spring arm has caught up
	const FVector Eye = bFPEyeValid ? GetActorTransform().TransformPositionNoScale(FPEye) : HeadPivot->GetComponentTransform().TransformPosition(FVector(10.f, 0.f, 14.5f));
	const FQuat View = Controller->GetControlRotation().Quaternion();
	OutLocation = Eye + View.GetForwardVector() * InspectDist - View.GetUpVector() * (InspectDist * 0.04f);
	OutRotation = View * InspectRot;
	// An open book is held by its gutter, so both pages are in view
	if (const APlanetProp* P = Inspecting.Get()) OutLocation -= OutRotation.RotateVector(P->GetSpec().OpenCentre) * P->GetOpenAlpha();
	return true;
}

void APlanetCharacter::LookAtPoint(const FVector& Point)
{
	APlanetPlayerController* PC = Cast<APlanetPlayerController>(Controller);
	if (!PC) return;
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	const FVector Eye = bFPEyeValid ? GetActorTransform().TransformPositionNoScale(FPEye) : GetActorLocation() + Up * 60.f;
	FVector Dir = (Point - Eye).GetSafeNormal();
	FVector Flat = FVector::VectorPlaneProject(Dir, Up);
	if (Dir.IsNearlyZero() || !Flat.Normalize()) return;
	// Not straight up or down: the view needs a horizon
	const float Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FVector::DotProduct(Dir, Up))), -80.f, 80.f);
	Dir = Flat.RotateAngleAxis(-Pitch, FVector::CrossProduct(Up, Flat).GetSafeNormal());
	PC->SnapView(FRotationMatrix::MakeFromXZ(Dir, Up).Rotator(), -Up);
	SetActorRotation(FRotationMatrix::MakeFromXZ(Flat, Up).Rotator());
}

APlanetProp* APlanetCharacter::FindOpenTarget() const
{
	if (APlanetProp* I = Inspecting.Get()) return I;
	if (APlanetProp* H = Held.Get()) return H;
	if (APlanetProp* F = Cast<APlanetProp>(Focus.Get())) return F;
	APlanetProp* N = FindNearbyProp();
	return N && N->HasOpenParts() ? N : nullptr;
}

bool APlanetCharacter::SetPropOpen(APlanetProp* P, int32 Want, FString* OutWhy)
{
	auto No = [&](const FString& Why) { if (OutWhy) *OutWhy = Why; return false; };
	if (!P) P = FindOpenTarget();
	if (!P) return No(TEXT("附近没有能打开的东西"));
	if (!P->HasOpenParts()) return No(FString::Printf(TEXT("%s是打不开的。"), *P->DisplayName));
	const bool bOpenIt = Want < 0 ? !P->IsOpen() : Want > 0;
	if (bOpenIt == P->IsOpen()) return true;
	if (bOpenIt)
	{
		const FString Why = P->GetOpenRefusal();
		if (!Why.IsEmpty()) return No(Why);
	}
	P->SetOpen(bOpenIt, this);
	return true;
}

void APlanetCharacter::ToggleOpenNearby()
{
	FString Why;
	if (!SetPropOpen(nullptr, -1, &Why)) Toast(Why);
}
