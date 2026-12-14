#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "PlanetPlayerController.generated.h"

/** Keeps the camera horizon aligned with the local gravity while walking around a sphere. */
UCLASS()
class TINYPLANET_API APlanetPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void UpdateRotation(float DeltaTime) override;

	static FRotator GetGravityRelativeRotation(const FRotator& Rotation, const FVector& GravityDirection);
	static FRotator GetGravityWorldRotation(const FRotator& Rotation, const FVector& GravityDirection);
	/**
	 * After a teleport: sets the view rotation (world) and gravity in one go, so the "carry the camera along when
	 * gravity changes" step doesn't turn the new view by the jump between the old and new gravity.
	 */
	void SnapView(const FRotator& WorldRotation, const FVector& GravityDirection)
	{
		LastFrameGravity = GravityDirection;
		SetControlRotation(WorldRotation);
	}

private:
	FVector LastFrameGravity = FVector::ZeroVector;
};
