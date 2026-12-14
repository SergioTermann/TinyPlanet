#include "PlanetPlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"

void APlanetPlayerController::UpdateRotation(float DeltaTime)
{
	FVector GravityDirection = FVector::DownVector;
	if (const ACharacter* PlayerCharacter = Cast<ACharacter>(GetPawn()))
	{
		if (const UCharacterMovementComponent* MoveComp = PlayerCharacter->GetCharacterMovement())
		{
			GravityDirection = MoveComp->GetGravityDirection();
		}
	}

	FRotator ViewRotation = GetControlRotation();

	// Carry the camera along when gravity changes (walking over the curve of the planet).
	if (!LastFrameGravity.IsZero())
	{
		const FQuat DeltaGravityRotation = FQuat::FindBetweenNormals(LastFrameGravity, GravityDirection);
		ViewRotation = (DeltaGravityRotation * FQuat(ViewRotation)).Rotator();
	}
	LastFrameGravity = GravityDirection;

	ViewRotation = GetGravityRelativeRotation(ViewRotation, GravityDirection);

	FRotator DeltaRot(RotationInput);
	if (PlayerCameraManager)
	{
		PlayerCameraManager->ProcessViewRotation(DeltaTime, ViewRotation, DeltaRot);
		ViewRotation.Roll = 0.f;
		SetControlRotation(GetGravityWorldRotation(ViewRotation, GravityDirection));
	}

	if (APawn* const P = GetPawnOrSpectator())
	{
		P->FaceRotation(ViewRotation, DeltaTime);
	}
}

FRotator APlanetPlayerController::GetGravityRelativeRotation(const FRotator& Rotation, const FVector& GravityDirection)
{
	if (!GravityDirection.Equals(FVector::DownVector))
	{
		const FQuat GravityRotation = FQuat::FindBetweenNormals(GravityDirection, FVector::DownVector);
		return (GravityRotation * Rotation.Quaternion()).Rotator();
	}
	return Rotation;
}

FRotator APlanetPlayerController::GetGravityWorldRotation(const FRotator& Rotation, const FVector& GravityDirection)
{
	if (!GravityDirection.Equals(FVector::DownVector))
	{
		const FQuat GravityRotation = FQuat::FindBetweenNormals(FVector::DownVector, GravityDirection);
		return (GravityRotation * Rotation.Quaternion()).Rotator();
	}
	return Rotation;
}
