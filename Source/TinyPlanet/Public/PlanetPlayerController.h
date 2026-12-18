#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "PlanetPlayerController.generated.h"

class APlanetInteractable;

/** Keeps the camera horizon aligned with the local gravity while walking around a sphere. */
UCLASS()
class TINYPLANET_API APlanetPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void UpdateRotation(float DeltaTime) override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual bool InputTouch(const FInputDeviceId DeviceId, uint32 Handle, ETouchType::Type Type, const FVector2D& TouchLocation,
		float Force, uint32 TouchpadIndex, const uint64 Timestamp) override;

	// ---------- Touch screen controls (PlanetTouch.cpp): on by default on iPhone / iPad, on a Mac with -touchui ----------
	static bool IsTouchUI();
	/** The pointer: the finger acting as the mouse (map, clock panel, writing), else the mouse. */
	static bool GetPointer(const APlayerController* PC, float& X, float& Y);

	struct FTouchButton
	{
		FName Id;
		FString Label;
		FKey Key;                 // pressed while the finger is on the button
		FVector2D Center = FVector2D::ZeroVector;
		float Radius = 0.f;       // round buttons
		FVector2D Half = FVector2D::ZeroVector;   // pills (Radius == 0)
		bool bHold = true;        // false: press + release on the touch (a tap)
		bool bAccent = false;
		bool bChip = false;       // an action of the "nearby" list
		bool bLabel = false;      // just text (a name in the "nearby" list), not a button
		bool bPin = false;        // aim the action at Target (may be none: a vehicle)
		bool bMenu = false;       // a tile of the "more" card
		bool bTop = false;        // a segment of the top bar
		bool bHeading = false;    // a group name on the "more" card (just text)
		TWeakObjectPtr<APlanetInteractable> Target;
		bool Hit(const FVector2D& P, float Slop) const
		{
			if (bLabel || bHeading) return false;
			if (Radius > 0.f) return FVector2D::Distance(P, Center) <= Radius + Slop;
			return FMath::Abs(P.X - Center.X) <= Half.X + Slop && FMath::Abs(P.Y - Center.Y) <= Half.Y + Slop;
		}
	};
	const TArray<FTouchButton>& GetTouchButtons() const { return TouchButtons; }
	bool IsTouchButtonDown(int32 Index) const;
	bool IsMoreOpen() const { return bMoreOpen; }
	/** The "more" card's rectangle on screen (invalid while it is closed). */
	const FBox2D& GetMoreCard() const { return MoreCard; }
	/** The top bar's rectangle on screen. */
	const FBox2D& GetTopBar() const { return TopBar; }
	/** The floating stick: where the thumb landed, and where it is now. */
	bool GetStick(FVector2D& OutOrigin, FVector2D& OutKnob, float& OutRadius) const;
	/** Left / right screen margins kept clear of the notch / Dynamic Island (px). */
	FVector2D GetSafeInsets() const { return SafeInsets; }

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

	enum class EFinger : uint8 { Stick, Look, Button, Pointer };
	struct FFinger
	{
		EFinger Kind = EFinger::Look;
		FName Button;             // the button's Id, and the key it pressed (released with the finger, whatever the layout is by then)
		FKey Key;
		FVector2D Start = FVector2D::ZeroVector, Last = FVector2D::ZeroVector;
		double T0 = 0.0;
		bool bMoved = false;
	};
	TMap<uint32, FFinger> Fingers;
	TArray<FTouchButton> TouchButtons;
	bool bMoreOpen = false;
	FBox2D MoreCard = FBox2D(ForceInit);
	FBox2D TopBar = FBox2D(ForceInit);
	FVector2D StickOrigin = FVector2D::ZeroVector, StickKnob = FVector2D::ZeroVector;
	float StickRadius = 60.f;
	bool bStickSent = false;
	FVector2D PointerPos = FVector2D::ZeroVector;
	int32 PointerFrames = 0;      // the pointer stays valid a couple of frames after the finger lifts (for the "released" check)
	float PinchDist = 0.f;
	FVector2D SafeInsets = FVector2D::ZeroVector;
	void LayoutTouch();
	void SendKey(const FKey& Key, EInputEvent Event);
	void SendAxis(const FKey& Key, float Value);
	void TouchLook(const FVector2D& Delta);
};
