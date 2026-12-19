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
		bool bMenu = false;       // a tile of the menu card
		bool bTop = false;        // a big round button of the top right (许愿 / 菜单 / 返回)
		bool bHeading = false;    // a group name on the menu card (just text)
		bool bEdit = false;       // 调整键位: a control being placed (drawn as itself, dragged instead of pressed)
		bool bSlider = false;     // 调整键位: a slider (Value 0..1, < 0 = nothing selected)
		float Value = -1.f;
		float Alpha = 1.f;        // how solid the player wants it (调整键位 → 透明度)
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
	/** The menu card's rectangle on screen (invalid while the menu is closed). */
	const FBox2D& GetMoreCard() const { return MoreCard; }
	/** The floating stick: where the thumb landed, and where it is now. */
	bool GetStick(FVector2D& OutOrigin, FVector2D& OutKnob, float& OutRadius) const;
	/** Left / right screen margins kept clear of the notch / Dynamic Island (px). */
	FVector2D GetSafeInsets() const { return SafeInsets; }

	// ---------- 调整键位: move the touch controls anywhere, resize them, make them see-through (saved per user) ----------
	struct FTouchSlot
	{
		bool bMoved = false;              // a position of its own (else the default spot)
		bool bRight = false, bBottom = false;   // which edges X / Y are measured from (the nearer ones when it was dropped)
		float X = 0.f, Y = 0.f;           // in hundredths of the screen height, from those edges (the safe area's sides)
		float Scale = 1.f, Alpha = 1.f;
	};
	bool IsLayoutEditing() const { return bLayoutEdit; }
	void OpenLayoutEditor();
	void CloseLayoutEditor(bool bSave);
	/** Back to the default layout (while editing: until 保存; otherwise saved straight away). */
	void ResetTouchLayout();
	FName GetLayoutSelected() const { return EditSel; }
	bool IsStickFixed() const { return bStickFixed; }
	void SetStickFixed(bool bFixed) { bStickFixed = bFixed; }
	const TMap<FName, FTouchSlot>& GetTouchSlots() const { return Slots; }
	/** Where the stick waits (fixed: where it always is), and how solid it is. */
	FVector2D GetStickHome() const { return StickHome; }
	float GetStickAlpha() const { return StickAlpha; }
	/** The toolbar card of the editing screen (invalid when not editing). */
	const FBox2D& GetEditCard() const { return EditCard; }
	/** What a movable control is called on the editing screen. */
	static FString TouchEditName(FName Id);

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

	enum class EFinger : uint8 { Stick, Look, Button, Pointer, EditDrag, EditSlider };
	struct FFinger
	{
		EFinger Kind = EFinger::Look;
		FName Button;             // the button's Id, and the key it pressed (released with the finger, whatever the layout is by then)
		FKey Key;
		FVector2D Start = FVector2D::ZeroVector, Last = FVector2D::ZeroVector;
		double T0 = 0.0;
		bool bMoved = false;
		FVector2D Grab = FVector2D::ZeroVector;   // 调整键位: from the finger to the centre of what it drags
	};
	TMap<uint32, FFinger> Fingers;
	TArray<FTouchButton> TouchButtons;
	bool bMoreOpen = false;
	bool bQuitAsk = false;    // 菜单 → 退出游戏 asks first: "退出" / "取消"
	FBox2D MoreCard = FBox2D(ForceInit);
	FVector2D StickOrigin = FVector2D::ZeroVector, StickKnob = FVector2D::ZeroVector;
	float StickRadius = 60.f;
	bool bStickSent = false;
	FVector2D PointerPos = FVector2D::ZeroVector;
	int32 PointerFrames = 0;      // the pointer stays valid a couple of frames after the finger lifts (for the "released" check)
	float PinchDist = 0.f;
	FVector2D SafeInsets = FVector2D::ZeroVector;
	// 调整键位
	TMap<FName, FTouchSlot> Slots, SavedSlots;
	bool bStickFixed = false, bSavedStickFixed = false;
	FString SlotsUser;
	bool bSlotsLoaded = false;
	bool bLayoutEdit = false;
	FName EditSel;
	FVector2D StickHome = FVector2D::ZeroVector;
	float StickAlpha = 1.f;
	FBox2D EditCard = FBox2D(ForceInit);
	void LoadTouchSlots();
	void SaveTouchSlots();
	/** A control's place on screen: its own if the player moved it, else Default; kept on screen. */
	FVector2D SlotPos(FName Id, const FVector2D& Default) const;
	float SlotScale(FName Id) const;
	float SlotAlpha(FName Id) const;
	void SetSlotPos(FName Id, const FVector2D& Center);
	bool EditTouch(uint32 Handle, ETouchType::Type Type, const FVector2D& Loc);
	/** Where a movable control sits by default on this screen, and its radius (in hundredths of the height; 0 = the nearby list). */
	FVector2D DefaultSpot(FName Id, float& OutRadiusU) const;
	void LayoutEditor(float W, float H, float U, float L, float R);
	void LayoutTouch();
	void SendKey(const FKey& Key, EInputEvent Event);
	void SendAxis(const FKey& Key, float Value);
	void TouchLook(const FVector2D& Delta);
};
