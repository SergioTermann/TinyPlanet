#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PlanetInteract.generated.h"

class APlanetCharacter;
class APlanetWorld;
class UStaticMesh;
class UStaticMeshComponent;
class UBoxComponent;
class UCameraComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UTextureRenderTarget2D;

/** How the explorer is posed on a seat. */
UENUM()
enum class EPlanetSeatPose : uint8 { Sit, Lie, Recline };

/**
 * Anything in the villa the explorer can aim at and do something with: E uses it (sit, open, switch,
 * write...), the left mouse button picks it up if it can be carried.
 */
UCLASS(Abstract)
class TINYPLANET_API APlanetInteractable : public AActor
{
	GENERATED_BODY()

public:
	APlanetInteractable();

	/** What E does, shown as "[E] ..." ("" = nothing). */
	virtual FString GetUsePrompt(const APlanetCharacter* By) const { return FString(); }
	/** How much farther than arm's length it can be used from (cm): big things up in the air. */
	virtual float GetExtraReach() const { return 0.f; }
	virtual void Use(APlanetCharacter* By) {}
	virtual bool CanCarry() const { return false; }
	/** A seat this object offers: hip transform (X = facing, Z = up), pose, and where to stand up again. */
	virtual bool GetSeat(FTransform& OutHip, EPlanetSeatPose& OutPose, FVector& OutExit) const { return false; }
	virtual void SetOccupied(bool bOn) { bOccupied = bOn; }
	bool IsOccupied() const { return bOccupied; }

	// Capture identity at construction, before physics or player interaction can move this actor.
	void InitIdentity(const FString& Name, const FTransform& Spawn);
	FString PersistentId;
	FString DisplayName;
	UPROPERTY(Transient) TObjectPtr<APlanetWorld> Planet;

protected:
	FVector UpAt(const FVector& WorldPos) const;
	/** A query-only box that lets the aim trace find this object (no physical collision). */
	UBoxComponent* AddFocusBox(USceneComponent* Parent, const FVector& Center, const FVector& Half);
	UStaticMeshComponent* AddMesh(USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Mat, bool bCollide);
	bool bOccupied = false;
};

/** What E does with a loose prop. */
UENUM()
enum class EPlanetPropUse : uint8 { None, Sit, Eat, Remote, Drink, Read, Action };

/** A loose physics object: chairs, books, fruit, boxes, balls... Falls towards the planet centre, floats in the sea. */
UCLASS()
class TINYPLANET_API APlanetProp : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetProp();

	/**
	 * A piece that moves when the thing is opened: a lid, a book cover, a bottle cap, the other half of a cut fruit.
	 * Its mesh is modelled in the closed pose, in the same space as the main mesh. Opening turns it about a hinge
	 * (Pivot, Axis, Angle), shifts it by Slide, and scales it about the pivot (Scale0 = 0: only there once opened).
	 */
	struct FPart
	{
		UStaticMesh* Mesh = nullptr;
		FVector Pivot = FVector::ZeroVector;
		FVector Axis = FVector::YAxisVector;
		float Angle = 0.f;                    // degrees when fully open
		FVector Slide = FVector::ZeroVector;
		float Scale0 = 1.f, Scale1 = 1.f;
		float T0 = 0.f, T1 = 1.f;             // the stretch of the opening it moves in
	};

	struct FSpec
	{
		UStaticMesh* Mesh = nullptr;
		UMaterialInterface* Material = nullptr;
		FString Name;
		bool bSphere = false;
		FVector Half = FVector(10.f);       // box half extent (cm), centred on the mesh origin + Offset
		float Radius = 10.f;                // sphere radius
		FVector Offset = FVector::ZeroVector;
		float Mass = 1.f;                   // kg
		float Bounce = 0.15f;
		float Friction = 0.7f;
		FVector ComNudge = FVector::ZeroVector;   // centre of mass shift from the box centre (local cm), e.g. heavy seats and bases sit low
		float Buoyancy = 0.f;               // >1 floats
		EPlanetPropUse UseKind = EPlanetPropUse::None;
		float SeatHeight = 0.f;             // for chairs: seat top above the mesh origin
		FString MaterialName;               // what it is made of (shown on the info card)
		FString Desc;
		float BreakSpeed = 0.f;             // > 0: shatters when it hits something faster than this (cm/s)
		FLinearColor ShardColor = FLinearColor::White;
		// Things that open
		TArray<FPart> Parts;
		FString OpenVerb = TEXT("打开"), CloseVerb = TEXT("合上");
		FString Inside;                     // what there is to see once it is open
		bool bLidOnTop = false;             // boxes: cannot be opened while something is stacked on the lid
		FVector OpenCentre = FVector::ZeroVector;   // where the middle of the thing is once it is open, from the body centre (an open book: the gutter)
		float OpenSeconds = 0.55f;
		// What kind of thing it is (食物、饮品、餐具、厨具、文具、电子、玩具、工具、装饰、衣物、户外、读物、家具…), for lists and searches
		FString Category;
		// Everyday use (UseKind Action): E does what UseVerb says and shows one of UseLines.
		//   bUseToggles: it switches on and off (UseLines[0] on switching on, [1] off; UseVerbOff is the prompt while on)
		//   bUseOpens:   it opens and closes its parts instead (a candle's flame, an umbrella's canopy)
		//   otherwise:   each use shows the next line
		// Lines may say {time} (the clock), {date}, {place} (the city the sky follows) and {n} (how many times used).
		FString UseVerb, UseVerbOff;
		TArray<FString> UseLines;
		bool bUseToggles = false;
		bool bUseOpens = false;
		// A small light that is on while the thing is switched on (or open, with bUseOpens): a torch, a candle, a power LED
		float LightIntensity = 0.f;          // candelas; 0 = no light
		FLinearColor LightColor = FLinearColor(1.f, 0.85f, 0.6f);
		float LightRadius = 250.f;
		FVector LightOffset = FVector::ZeroVector;   // in mesh space
		bool bSpotLight = false;             // a beam along +X of the mesh (a torch)
		bool bFlicker = false;               // a flame
	};
	void Init(APlanetWorld* InPlanet, const FSpec& Spec, const FTransform& Xf);

	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;
	virtual bool CanCarry() const override { return !bOccupied && !bEaten && !bStashed && !bBroken; }
	virtual bool GetSeat(FTransform& OutHip, EPlanetSeatPose& OutPose, FVector& OutExit) const override;
	virtual void SetOccupied(bool bOn) override;

	UPrimitiveComponent* GetBody() const { return Body; }
	float GetMass() const { return Spec.Mass; }
	const FSpec& GetSpec() const { return Spec; }
	/** Outer size in cm (X, Y, Z) and the volume it takes up in a bag, in litres. */
	FVector GetSizeCm() const { return Spec.bSphere ? FVector(Spec.Radius * 2.f) : Spec.Half * 2.f; }
	float GetVolumeLiters() const { const FVector D = GetSizeCm(); return D.X * D.Y * D.Z / 1000.f; }
	bool IsFragile() const { return Spec.BreakSpeed > 0.f; }
	bool IsBroken() const { return bBroken; }
	/** Eaten: hidden until the kitchen has a new one. */
	bool IsEaten() const { return bEaten; }
	/** Half size across (for holding it in front of the body). */
	float GetHoldRadius() const;
	/** Radius of the ball it fits in, whichever way it is turned. */
	float GetBoundRadius() const { return Spec.bSphere ? Spec.Radius : Spec.Half.Size(); }
	void SetHeld(bool bHeld);
	bool IsHeld() const { return bIsHeld; }
	/** In the explorer's backpack: hidden, no collision, no physics. Taking it out puts it at Xf. */
	void SetStashed(bool bIn, const FTransform& Xf = FTransform::Identity);
	bool IsStashed() const { return bStashed; }

	/** Lids, covers, caps: things with moving parts can be opened and closed. */
	bool HasOpenParts() const { return Spec.Parts.Num() > 0; }
	bool CanOpen() const { return Spec.Parts.Num() > 0 && !bEaten && !bStashed && !bBroken; }
	bool IsOpen() const { return bOpen; }
	float GetOpenAlpha() const { return OpenAlpha; }
	/** By gets the "what is inside" message. bInstant skips the animation. */
	void SetOpen(bool bOn, APlanetCharacter* By = nullptr, bool bInstant = false);
	/** "打开" / "合上" (or this thing's own words for it); empty when it cannot be opened right now. */
	FString GetOpenPrompt() const { return CanOpen() ? (bOpen ? Spec.CloseVerb : Spec.OpenVerb) : FString(); }
	/** Why it cannot be opened right now (something stacked on the lid...); empty when it can. */
	FString GetOpenRefusal() const;
	/** Books: the page that is open (0-based) and its text. */
	int32 GetPageIndex() const { return Pages.Num() > 0 ? PageIndex % Pages.Num() : 0; }
	FString GetPageText() const { return Pages.Num() > 0 ? Pages[PageIndex % Pages.Num()] : FString(); }

	/** Everyday things that switch on and off (a torch, a kettle, a fan); with bUseOpens, whether it is open. */
	bool CanSwitch() const { return Spec.UseKind == EPlanetPropUse::Action && (Spec.bUseToggles || Spec.bUseOpens); }
	bool IsActive() const { return Spec.bUseOpens ? bOpen : bActive; }
	/** Switches it on or off (no-op for things that do not switch). By gets the matching line. */
	void SetActive(bool bOn, APlanetCharacter* By = nullptr);
	int32 GetUseCount() const { return UseCount; }
	/** The line a use would show, with {time} etc. filled in. */
	FString FormatUseLine(const FString& Line) const;

	/** For the TV remote. */
	TWeakObjectPtr<class APlanetAppliance> RemoteTarget;
	/** Lines shown when a book is read. */
	TArray<FString> Pages;
	/** Fallen over (chairs, stools): E stands it up again. */
	bool IsTipped() const;
	void Upright();
	void RespawnAtHome();

private:
	FSpec Spec;
	UPROPERTY() TObjectPtr<UPrimitiveComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Visual;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MID;
	FTransform HomeXf;          // where it started (for respawning)
	bool bIsHeld = false;
	bool bIgnoringPawn = false;
	bool bEaten = false;
	bool bStashed = false;
	float PlanetCheck = 0.f;   // when to look again which planet's gravity it is under (samples carried home)
	bool bBroken = false;
	FVector LastVelocity = FVector::ZeroVector;   // fastest velocity of the last few ticks
	int32 PeakFrames = 0;
	float HeldGrace = 0.f;      // just let go: skip the frames where the hand lets go
	struct FShard { FVector Pos, Vel; FQuat Rot; FVector Spin; bool bRest = false; };
	TArray<FShard> Shards;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> ShardComps;
	void Shatter(float ImpactSpeed);
	float LastPersonHit = -10.f;
	/** Right up against the explorer's body (a knock there is soft). */
	bool TouchingExplorer() const;
	UFUNCTION() void OnBodyHit(UPrimitiveComponent* HitComp, AActor* Other, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);
	void TickShards(float DeltaSeconds);
	float RespawnTimer = 0.f;
	float LastOcclusion = -1.f;
	float OcclusionTimer = 0.f;
	float IgnorePawnTimer = 0.f;
	float StillTime = 0.f;      // how long it has been (nearly) motionless: then it is put to sleep
	int32 PageIndex = 0;
	void RestorePawnCollision();
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PartComps;
	bool bOpen = false;
	float OpenAlpha = 0.f;
	void ApplyOpen();
	bool bActive = false;
	int32 UseCount = 0;
	UPROPERTY() TObjectPtr<class ULocalLightComponent> Lamp;
	float LampPhase = 0.f;
	void UpdateLamp(float DeltaSeconds);
	// Sound: knocks and landings, and the loop of a thing that is on (the radio's music, the kettle)
	float LastKnockSound = -10.f;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> SoundLoop;
	void UpdateSoundLoop();
};

/** A panel that moves between a closed and an open pose: doors, the fridge door, drawers, the garage door. */
UCLASS()
class TINYPLANET_API APlanetMover : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetMover();
	/** Root at Pivot (world); the panel mesh moves between two transforms relative to it. */
	void Init(APlanetWorld* InPlanet, const FTransform& Pivot, UStaticMesh* Panel, UMaterialInterface* Mat,
		const FTransform& ClosedRel, const FTransform& OpenRel, const FVector& BoxCenter, const FVector& BoxHalf,
		const FString& Name, bool bStartOpen, float Seconds, bool bDirectUse = true);

	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override { Toggle(); }
	void Toggle() { bOpen = !bOpen; }
	bool IsOpen() const { return bOpen; }
	void SetOpen(bool bIn) { bOpen = bIn; }

	FString OpenVerb = TEXT("打开");
	FString CloseVerb = TEXT("关上");

private:
	UPROPERTY() TObjectPtr<USceneComponent> PanelRoot;
	FTransform Closed, Opened;
	float Alpha = 0.f, Duration = 0.8f;
	bool bOpen = false;
	bool bDirect = true;
	bool bSoundOpen = false;   // what the last sound said (a sound plays when it starts to move the other way)
};

/** A wall switch: toggles villa lights or operates a mover (the garage door). */
UCLASS()
class TINYPLANET_API APlanetSwitch : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetSwitch();
	void Init(APlanetWorld* InPlanet, const FTransform& Xf, UStaticMesh* Plate, UStaticMesh* Rocker, UMaterialInterface* Mat,
		const TArray<int32>& InLights, APlanetMover* InDoor, const FString& Name);

	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;
	/** The lights it switches are on / the door it operates is open. */
	bool IsOn() const;
	const TArray<int32>& GetLightZones() const { return Lights; }
	APlanetMover* GetDoor() const { return Door.Get(); }

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> RockerComp;
	TArray<int32> Lights;
	TWeakObjectPtr<APlanetMover> Door;
};

UENUM()
enum class EPlanetApplianceKind : uint8 { TV, Lamp, Faucet };

/** Things that switch on and off: the TV (with channels drawn live), lamps, the kitchen tap. */
UCLASS()
class TINYPLANET_API APlanetAppliance : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetAppliance();
	/** Xf: TV = screen centre (X out of the screen); lamp = bulb; tap = spout. Size: TV screen width/height (cm). */
	void Init(APlanetWorld* InPlanet, EPlanetApplianceKind InKind, const FTransform& Xf, const FVector2D& Size,
		const FString& Name, const FVector& FocusCenter, const FVector& FocusHalf, bool bStartOn);

	virtual void Tick(float DeltaSeconds) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override { Toggle(); }
	void Toggle();
	void NextChannel();
	bool IsOn() const { return bOn; }
	void SetOn(bool bIn) { if (bIn != bOn) Toggle(); }
	int32 GetChannel() const { return Channel; }
	EPlanetApplianceKind GetKind() const { return Kind; }

private:
	EPlanetApplianceKind Kind = EPlanetApplianceKind::Lamp;
	bool bOn = false;
	int32 Channel = 0;
	float Time = 0.f, RedrawTimer = 0.f;
	FVector2D ScreenSize = FVector2D(100.f, 60.f);
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Screen;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Glow;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ScreenMID;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GlowMID;
	UPROPERTY() TObjectPtr<UTextureRenderTarget2D> ScreenRT;
	UPROPERTY() TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> SoundLoop;   // the running tap, the TV
	void UpdateSound();
	void DrawScreen();
	void Refresh();
};

/** A fixed place to sit or lie: sofa, bed, loungers, the office chair. */
UCLASS()
class TINYPLANET_API APlanetSeat : public APlanetInteractable
{
	GENERATED_BODY()

public:
	void Init(APlanetWorld* InPlanet, const FTransform& Hip, EPlanetSeatPose InPose, const FVector& InExit, const FString& Name,
		const FVector& FocusCenter, const FVector& FocusHalf);
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;
	virtual bool GetSeat(FTransform& OutHip, EPlanetSeatPose& OutPose, FVector& OutExit) const override;

private:
	FTransform HipXf;
	EPlanetSeatPose Pose = EPlanetSeatPose::Sit;
	FVector Exit = FVector::ZeroVector;
};

/**
 * A surface you can write and draw on with the mouse: the study whiteboard, the notebook on the desk,
 * the kitchen chalkboard. Strokes go into a render target and are saved to Saved/Boards as PNG.
 */
UCLASS()
class TINYPLANET_API APlanetBoard : public APlanetInteractable
{
	GENERATED_BODY()

public:
	APlanetBoard();
	virtual float GetExtraReach() const override { return Spec.bScreen ? 250.f : 0.f; }

	struct FSpec
	{
		FString Name, SaveKey;
		FVector2D Size = FVector2D(120.f, 80.f);    // cm
		int32 PixelsPerCm = 8;
		FLinearColor Paper = FLinearColor::White;
		TArray<FLinearColor> Inks;
		TArray<FString> InkNames;
		float PenWidth = 4.f;                        // pixels
		bool bRuled = false;                         // notebook lines
		bool bChalk = false;
		/** A typed board: you edit its text with the keyboard (IME included) instead of drawing on it.
		 *  The text is word-wrapped onto the board and saved to Saved/Boards/<SaveKey>.txt. */
		bool bTyped = false;
		float TextCm = 7.f;                          // letter height before it shrinks to fit
		FString Heading;                             // fixed title strip at the top (typed boards); empty = none
		FLinearColor HeadingColor = FLinearColor(0.1f, 0.2f, 0.35f);
		FString DefaultText;                         // shown until the first save
		bool bScreen = false;                        // a self-lit display (bright text on a dark face): glows at night too
	};
	/** Surface: centre of the writing face, X = out of the face, Y = right, Z = up (world). Camera: world view to write from. */
	void Init(APlanetWorld* InPlanet, const FSpec& InSpec, const FTransform& Surface, const FTransform& Camera,
		UStaticMesh* FrameMesh, UMaterialInterface* FrameMat, const FVector& BlockCenter, const FVector& BlockHalf);

	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual FString GetUsePrompt(const APlanetCharacter* By) const override;
	virtual void Use(APlanetCharacter* By) override;

	/** Ray (world) -> board coordinates 0..1 (U right, V down). */
	bool RayToUV(const FVector& Origin, const FVector& Dir, FVector2D& OutUV) const;
	FVector UVToWorld(const FVector2D& UV) const;
	void Stroke(const FVector2D& A, const FVector2D& B, bool bErase);
	void Clear();
	void Save();
	/** Writes a line of text in the current ink: UV = top left corner (0..1), HeightCm = letter height. */
	void DrawText(const FString& Text, const FVector2D& UV, float HeightCm);

	// Typed boards
	bool IsTyped() const { return Spec.bTyped; }
	const FString& GetTypedText() const { return TypedText; }
	/** Replaces the text and redraws the board (saved on Save()). */
	void SetTypedText(const FString& InText);
	/** After the last redraw: letter height actually used (shrinks to fit), lines drawn, and whether it all fit. */
	float GetFittedTextCm() const { return FittedCm; }
	int32 GetDrawnLines() const { return DrawnLines; }
	bool IsTextOverflowing() const { return bOverflow; }
	static constexpr int32 MaxTypedChars = 4000;

	int32 Ink = 0;
	float WidthScale = 1.f;
	/** Chair to sit on while writing (the desk notebook); none = stand in front of it. */
	TWeakObjectPtr<APlanetSeat> DeskSeat;
	/** Show the explorer (sitting, right hand following the pen) instead of hiding them while writing. */
	bool bShowWriter = false;
	const FSpec& GetSpec() const { return Spec; }
	FLinearColor GetInkColor() const { return Spec.Inks.IsValidIndex(Ink) ? Spec.Inks[Ink] : FLinearColor::Black; }
	float GetPenPixels(bool bErase) const { return bErase ? Spec.PenWidth * 6.f * WidthScale : Spec.PenWidth * WidthScale; }
	float GetCmPerPixel() const { return 1.f / Spec.PixelsPerCm; }

private:
	FSpec Spec;
	FTransform SurfaceXf;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> SurfaceComp;
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UTextureRenderTarget2D> RT;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MID;
	/** Typed boards: the paper glows a little so the words read in the shade by day (less at night). */
	void UpdateTypedGlow();
	FTimerHandle GlowTimer;
	bool bDirty = false;
	FString TypedText;
	float FittedCm = 0.f;
	int32 DrawnLines = 0;
	bool bOverflow = false;
	void RedrawTyped();
	void Paint(TFunctionRef<void(class UCanvas*, const FVector2D&)> Fn);
	void DrawBackground();
	FString SavePath() const;
};
