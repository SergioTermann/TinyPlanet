#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "PlanetGod.h"
#include "PlanetOnline.h"
#include "PlanetCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UInputAction;
class UInputMappingContext;
class UPlanetMovementComponent;
class APlanetVehicle;
class APlanetInteractable;
class APlanetProp;
class APlanetBoard;
class UPhysicsHandleComponent;
class UPointLightComponent;
struct FInputActionValue;

/** Everyday things the explorer can do anywhere (keys 1-8). */
enum class EPlanetActivity : uint8 { None, Phone, Photo, Coffee, Laptop, Sweep, Note, Watch, Stretch };

/**
 * A low-poly explorer (human, with a jetpack) you can walk, sprint, jump, fly and drive with on a tiny planet.
 * Its body is sculpted in code (smooth lofted meshes) and animated procedurally.
 */
UCLASS()
class TINYPLANET_API APlanetCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	APlanetCharacter(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void NotifyControllerChanged() override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual void OnJumped_Implementation() override;
	virtual void NotifyHit(class UPrimitiveComponent* MyComp, AActor* Other, class UPrimitiveComponent* OtherComp, bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit) override;

	/** A loose object flew into the explorer. The bounce itself is physics (BodyBlocker); this adds the flinch and the "ouch". */
	void OnHitByProp(class APlanetProp* P, float ImpactSpeed, const FVector& Dir);

	UPlanetMovementComponent* GetPlanetMovement() const;

	bool IsFlyingMode() const;
	bool IsSwimming() const { return bSwimming; }
	bool IsSprinting() const { return bSprinting; }
	float GetAltitudeMeters() const;
	float GetSpeedMeters() const { return GetVelocity().Size() / 100.f; }

	bool IsDriving() const { return DrivenCar != nullptr; }
	APlanetVehicle* GetDrivenVehicle() const { return DrivenCar; }
	/** The empty car or boat close enough to get in with E (null if none). */
	APlanetVehicle* GetEnterableVehicle() const;

	// ---------- Close-range interaction (see PlanetInteraction.cpp) ----------
	/** Sit or lie down on a seat, bed, lounger or chair. */
	void SitOn(APlanetInteractable* InSeat);
	void StandUp();
	/** Write on a board with the mouse (left = pen, right = eraser). */
	void StartWriting(APlanetBoard* InBoard);
	/** A tap / click on the view at a screen point (viewport pixels): a board under it starts writing on it. */
	bool ClickBoardAt(float X, float Y);
	void StopWriting();
	/** A short message shown in the middle of the screen. */
	void Toast(const FString& Message);

	// ---------- Talking to the world (PlanetGodPanel.cpp) ----------
	/** Opens / closes the talk box (Y, or the 对话 button on a phone). */
	void ToggleGod();
	bool IsGodOpen() const { return GodRoot.IsValid(); }
	bool IsGodBusy() const { return bGodBusy; }
	/** Says something to the world: understood (Claude, or the keyword reader) and carried out. */
	void GodSay(const FString& Say, bool bForceOffline = false);
	const TArray<FString>& GetGodLines() const { return GodLines; }

	// ---------- User settings (PlanetSettingsPanel.cpp): the wish box's model and key, sound, look, switch user ----------
	/** Opens / closes the user settings (O, or 菜单 → 用户设置 on a phone). */
	void ToggleSettings();
	bool IsSettingsOpen() const { return SettingsRoot.IsValid(); }
	/** The last line the settings panel showed (a saved key, a connection test...). */
	const FString& GetSettingsStatus() const { return SettingsStatus; }
	bool IsSettingsTesting() const { return bSettingsTesting; }
	/** The 测试连接 button: one tiny request with this player's provider, key and model. */
	void TestModelConnection();

	// ---------- 星球 (PlanetPlanetsPanel.cpp): my planets, playing online, visiting, the guestbook ----------
	/** Opens / closes the 星球 panel (I, or 菜单 → 星球 on a phone). */
	void TogglePlanets();
	bool IsPlanetsOpen() const { return PlanetsRoot.IsValid(); }
	/** 0 我的星球, 1 拜访, 2 申请, 3 留言簿. */
	void SetPlanetsTab(int32 Tab);
	int32 GetPlanetsTab() const { return PlanetsTab; }
	const FString& GetPlanetsStatus() const { return PlanetsStatus; }
	/** Plays one of my planets (the level is built again). */
	bool GoToPlanet(const FString& Id);
	/** Downloads someone's planet (they must have said yes) and goes there. */
	void VisitPlanet(const FString& Owner, const FString& Pid);
	/** From a visit back to my own planet. */
	void LeaveVisit();

	// ---------- Live room (PlanetLive.cpp): the others on this planet right now ----------
	struct FLivePlayer
	{
		FString Name;
		const APlanetCharacter* Body = nullptr;
		FVector Head = FVector::ZeroVector;   // where the name tag goes
		FVector Feet = FVector::ZeroVector;
		float Distance = 0.f;                 // metres from me
		FString Doing;                        // 走路 / 驾驶中 / 游泳 ...
		FString Vehicle;                      // car / boat / ... while they drive one
		FString Bubble;                       // what they said last, while it shows
		float BubbleAlpha = 0.f;
		double Age = 0.0;                     // seconds since their last update arrived
		bool bMe = false;                     // my own speech bubble (no name tag)
	};
	struct FLiveChatLine
	{
		FString Name, Text;
		double Time = 0.0;
		bool bMine = false;
		bool bSystem = false;                 // "X 来了" and the like
	};
	/** The others in the room as this player sees them (the HUD's name tags, the minimap, the API). */
	void GetLivePlayers(TArray<FLivePlayer>& Out) const;
	const TArray<FLiveChatLine>& GetLiveChat() const { return LiveChat; }
	/** "owner/pid" of the room, once the server has answered. */
	const FString& GetLiveRoom() const { return LiveRoomName; }
	/** 0 not online, 1 trying to reach the room, 2 in it. */
	int32 GetLiveState() const;
	void SayLive(const FString& Text);
	/** The chat bar (Enter or /; 菜单 → 聊天 on a phone). */
	void OpenLiveChat();
	void CloseLiveChat();
	bool IsLiveChatOpen() const { return LiveChatRoot.IsValid(); }
	/** This body is someone else's, driven from the network. */
	bool IsLiveRemote() const { return bLiveRemote; }
	APlanetCharacter* FindLivePlayer(const FString& Name) const;
	/** Emotes everyone in the room sees (the joints are what is sent): 0 挥手 1 鼓掌 2 比心 3 鞠躬 4 跳舞. */
	static int32 NumLiveEmotes();
	static const TCHAR* LiveEmoteWord(int32 Idx);
	static int32 FindLiveEmote(const FString& Word);
	bool StartEmote(int32 Idx, bool bTell = true);
	int32 GetEmote() const { return EmoteIdx; }
	/** Next to them (a short hop), facing them. */
	bool GoToLivePlayer(const FString& Name);
	/** Walk (run, swim, hop over to them when far) after them until a movement key is pressed. Empty = stop. */
	void FollowLive(const FString& Name);
	const FString& GetLiveFollow() const { return LiveFollow; }
	/** Game-thread time the others took per frame over the last second (ms). */
	static double GetLiveCostMs();

	// ---------- Who is playing (PlanetLogin.cpp, accounts in PlanetUser.h) ----------
	/** The login screen is up (nobody logged in yet this run). */
	bool IsLoginOpen() const { return LoginRoot.IsValid(); }
	/** Logs in and goes to that person's planet (the level is built again for them). false + why when refused. */
	bool SubmitLogin(const FString& Name, const FString& Password, FString& OutMessage);
	/** Logs out and back to the login screen (U, or 菜单 → 换人 on a phone). */
	void SwitchUser();
	/** Quits the game for real, phones too (the 退出游戏 button; everything is already saved as it changes). */
	void ExitGame();
	/** The way in: after the planet loads, the camera dives from space down to you. 0..1 while it plays, 1 when done. */
	float GetIntro() const { return IntroT; }
	bool IsIntroPlaying() const { return IntroT >= 0.f && IntroT < 1.f; }
	/** A tap or a click cuts the dive short (the camera then just glides in). */
	void SkipIntro();
	/** Plays the way in again (the API's intro command). */
	void ReplayIntro() { if (!IsIntroPlaying()) IntroT = -1.f; }
	/** Pins the way in at one moment (0..1) to look at it; negative lets it run again. */
	void HoldIntro(float At) { IntroHoldAt = At; if (At >= 0.f && !IsIntroPlaying()) IntroT = -1.f; }

	/** The rocket (PlanetRocket.cpp): you sit inside, hidden, while it flies; nothing else takes keys meanwhile. */
	void BoardRocket(AActor* Rocket);
	void LeaveRocket(const FVector& Feet, const FVector& Facing);
	bool IsOnRocket() const { return RocketRide.IsValid(); }

	APlanetInteractable* GetFocus() const { return Focus.Get(); }
	/** Usable things within reach, best first (touch UI: they show up without aiming at them). */
	void GatherNearby(TArray<APlanetInteractable*>& Out, int32 MaxCount) const;
	/** Touch UI: the next action goes to this thing (nullptr = to nothing: a vehicle), for a moment. */
	void PinFocus(APlanetInteractable* Target);
	APlanetProp* GetHeld() const { return Held.Get(); }
	APlanetBoard* GetBoard() const { return Board.Get(); }
	bool IsSeated() const { return Seat.IsValid(); }
	uint8 GetSeatPose() const { return SeatPose; }
	bool IsFirstPerson() const { return bFirstPerson; }
	bool IsClockPanelOpen() const { return bClockPanel; }
	/** The rocket's destination list (shown in the clock panel's place, with the same keys and taps). */
	void OpenRocketPanel(class APlanetRocketStation* Station);
	bool IsRocketPanel() const { return bClockPanel && bRocketPanel; }
	class APlanetRocketStation* GetRocketPanelStation() const;
	bool IsMapOpen() const { return bMapOpen; }
	/** A full-screen panel (world clock or star map) has the mouse and keyboard. */
	bool IsPanelOpen() const { return bClockPanel || bMapOpen; }
	/** 0..1 black overlay while teleporting. */
	float GetTeleportFade() const { return TeleportFade; }
	int32 GetClockPanelSelection() const { return PanelSel; }
	bool IsPenOnBoard() const { return bPenOnBoard; }
	FVector2D GetPenUV() const { return PenUV; }
	bool IsErasing() const { return bErasing; }
	bool IsRotatingHeld() const { return bRotatingHeld; }

	// ---------- Looking at things up close (PlanetInspect.cpp) ----------
	/** X: a small thing is held up to the eyes in first person, a big one is looked at where it stands. */
	bool IsInspecting() const { return bInspecting; }
	bool IsInspectingInHand() const { return bInspecting && bInspectInHand; }
	APlanetProp* GetInspected() const { return bInspecting ? Inspecting.Get() : nullptr; }
	/** P = nullptr: what is in your hands, else what you aim at, else the nearest small thing. */
	bool StartInspect(APlanetProp* P = nullptr, FString* OutWhy = nullptr);
	void StopInspect();
	void ToggleInspect();
	/** Turn the thing in front of your eyes (degrees: to the right, tipped back, rolled). */
	void InspectTurn(float YawDeg, float PitchDeg, float RollDeg = 0.f);
	/** Wheel steps: nearer (> 0) or further away. */
	void InspectZoomBy(float Steps);
	float GetInspectDistance() const { return InspectDist; }
	float GetInspectZoom() const { return InspectZoom; }
	/** Z: open or close a thing with a lid / cover / cap. Want: 1 open, 0 close, -1 toggle. P = nullptr: the one at hand. */
	bool SetPropOpen(APlanetProp* P, int32 Want, FString* OutWhy = nullptr);
	void ToggleOpenNearby();
	/** What X and Z would act on right now. */
	APlanetProp* FindInspectTarget() const;
	APlanetProp* FindOpenTarget() const;
	FString GetToast(float& OutAlpha) const;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float WalkSpeed = 700.f;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float SprintSpeed = 1500.f;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float FlySpeed = 1800.f;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float FlyBoostSpeed = 5000.f;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float SwimSpeed = 240.f;

	UPROPERTY(EditAnywhere, Category = "Movement")
	float SwimSprintSpeed = 380.f;

private:
	// Input (built in code, so the project needs no input assets)
	void EnsureInput();
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void Zoom(const FInputActionValue& Value);
	void VerticalFly(const FInputActionValue& Value);
	void VerticalStopped(const FInputActionValue& Value);
	void JumpPressed();
	void JumpReleased();
	void ToggleFly();
	void SprintOn();
	void SprintOff();
	void QuitGame();
	void TimeSkipOn();
	void TimeSkipOff();
	void GoHome();
	void GoToBoat();
	/** J: next to the plane, wherever it is parked. */
	void GoToPlane();
	void GoToSkyDeck();
	/** L: beside the rocket station's console on the planet you are on. */
	void GoToRocketStation();
	void Interact();
	void MoveStopped(const FInputActionValue& Value);
	APlanetVehicle* FindNearbyVehicle() const;
	void EnterCar(APlanetVehicle* Car);
	void ExitCar();

	// Interaction
	void TickInteraction(float DeltaSeconds);
	void UpdateFocus();
	void Grab();
	void Release(bool bThrow);
	void TickCarry(float DeltaSeconds);
	void PoseCarry();
	void PoseSeated(float DeltaSeconds);
	void TickWriting(float DeltaSeconds);
	void SetFirstPerson(bool bOn);
	void SetHeadHidden(bool bHide);
	void ToggleClockPanel();
	void TickClockPanel();
	void SetCursorMode(bool bOn);
	/** Stops writing, stands up and drops what is carried (before teleporting, driving...). */
	void LeaveInteractions();
	/** The view frame used for aiming and carrying (camera position and direction). */
	void GetAim(FVector& OutOrigin, FVector& OutDir) const;
	FVector HandWorld(int32 Side) const;
	void ReachArm(int32 Side, const FVector& WorldTarget, const FVector& Pole);

	UPROPERTY(VisibleAnywhere, Category = "Interaction") TObjectPtr<UPhysicsHandleComponent> Handle;
	TWeakObjectPtr<APlanetInteractable> Focus;
	TWeakObjectPtr<APlanetInteractable> PinnedFocus;
	double PinnedUntil = 0.0;
	TWeakObjectPtr<APlanetProp> Held;
	float HoldDist = 30.f;
	FQuat HoldRot = FQuat::Identity;
	// Weight: lifting heavy things takes a moment, and everything you carry slows you down
	FVector LiftFrom = FVector::ZeroVector;
	float LiftTime = 0.f, LiftT = 1.f;
public:
	float GetHeldMass() const;
	float GetBackpackMass() const;
	float GetBackpackVolume() const;
	/** Effective load (held weight counts fully, the backpack less) and the resulting speed factor. */
	float GetCarryLoad() const;
	float GetLoadSpeedFactor() const;
	/** Why a thing can't go into the backpack (empty = it fits). */
	FString BackpackRefusal(const class APlanetProp* P) const;
private:
	bool bRotatingHeld = false;
	TWeakObjectPtr<APlanetInteractable> Seat;
	uint8 SeatPose = 0;
	FTransform SeatHip;
	FVector SeatExit = FVector::ZeroVector;
	TWeakObjectPtr<APlanetBoard> Board;
	// Typed boards: a Slate text box over the view while editing (PlanetInteraction.cpp)
	TSharedPtr<class SWidget> TextEditorRoot;
	TSharedPtr<class SMultiLineEditableTextBox> TextEditorBox;
	bool bTextEditDone = false;
	// Desktop: a click outside the text box (it has all the input then), as a fraction of the view
	bool bTextClickOutside = false;
	FVector2D TextClickFrac = FVector2D::ZeroVector;
	/** The nearest board a ray from the camera meets, unblocked, within MaxDist. */
	APlanetBoard* FindBoardOnRay(const FVector& O, const FVector& D, float MaxDist, FVector2D* OutUV = nullptr) const;
	/** A click while writing at a screen point: on the board = keep on, another board = switch to it, elsewhere = save and leave. */
	void ClickWhileWriting(float X, float Y);
	void OpenTextEditor(APlanetBoard* InBoard);
	void CloseTextEditor();
	// The talk box (PlanetGodPanel.cpp)
	TSharedPtr<class SWidget> GodRoot;
	TSharedPtr<class SEditableTextBox> GodInput;
	TArray<FString> GodLines;                        // what was said, newest last
	TArray<TPair<FString, FString>> GodHistory;      // (you, the world) for context
	bool bGodBusy = false;
	bool bGodClose = false;
	FString GodPending;                              // sent from the box, said on the next tick
	void OpenGod();
	void CloseGod();
	void TickGod();
	void GodRun(const FString& Said, const PlanetGod::FAnswer& Answer);
	/** Where an action points: a unit direction from the planet centre, and how to say it. */
	/** Where an action means: its anchor (GodAnchor: look / here / offset / a named place / lat-lon), then moved
	 *  north_m / east_m. OutDir = from the home planet's centre. */
	bool GodResolve(const FGodAction& A, FVector& OutDir, FString& OutWhere) const;
	bool GodAnchor(const FGodAction& A, FVector& OutDir, FString& OutWhere) const;
	/** The wish agent's lookups: search (places and things by name) and look (what is at a spot), in words. */
	FString GodTool(const FString& Tool, const TSharedPtr<class FJsonObject>& Args) const;
	/** Names the keyword reader may match: the player's own places, the towers, 家门口, 码头, 火箭站. */
	TArray<FString> GodPlaceNames() const;
	FString GodContext() const;
	void GodLine(const FString& Line);
	// The 星球 panel (PlanetPlanetsPanel.cpp)
	TSharedPtr<class SWidget> PlanetsRoot;
	TSharedPtr<class SVerticalBox> PlanetsBody;
	int32 PlanetsTab = 0;
	FString PlanetsStatus;
	bool bPlanetsClose = false;
	bool bPlanetsDirty = false;                     // something changed: the body is built again on the next tick
	bool bPlanetsVisiting = false;                  // a download for a visit is under way
	FString PlanetsNewName, PlanetsServerText, PlanetsPassword, PlanetsWho, PlanetsMessage, PlanetsNoteText;
	FString PlanetsFoundOwner;
	TArray<PlanetOnline::FTheirPlanet> PlanetsFound;
	TArray<PlanetOnline::FNote> PlanetsNotes;
	FString PlanetsLiveSig;                         // who was listed on the 这里的人 tab
	FString PlanetsNotesFor;                        // owner/pid the guestbook lines are of
	void OpenPlanets();
	void ClosePlanets();
	void TickPlanets();
	void RebuildPlanets();
	void LoadPlanetNotes();

	// Live room (PlanetLive.cpp)
	bool bLiveRemote = false;                       // someone else's body (spawned by the local player's character)
	FString LiveName;
	struct FLiveSnap
	{
		double T = 0.0;                             // the sender's clock
		FTransform Actor, Visual, Body, Head;
		FQuat Joints[10] = { FQuat::Identity, FQuat::Identity, FQuat::Identity, FQuat::Identity, FQuat::Identity,
			FQuat::Identity, FQuat::Identity, FQuat::Identity, FQuat::Identity, FQuat::Identity };   // see LiveJoints
		float Glide = 0.f;
		bool bFlame = false;
		bool bHidden = false;                       // inside a vehicle that hides its driver
		FString Vehicle;
		FTransform VehicleXf;
	};
	TArray<FLiveSnap> LiveSnaps;                    // remote: what arrived, oldest first
	double LiveClock = 0.0;                         // remote: the sender's clock minus mine
	double LiveLastSnap = 0.0;
	bool bLiveClockSet = false;
	bool LiveHidden = false;
	FString LiveDoing, LiveBubble;
	double LiveBubbleTime = -100.0;
	UPROPERTY(Transient) TObjectPtr<APlanetVehicle> LiveGhost;   // remote: my copy of the vehicle they drive, borrowed meanwhile
	FString LiveGhostNoun;
	void DropLiveGhost();
	UPROPERTY(Transient) TMap<FString, TObjectPtr<APlanetCharacter>> LiveAvatars;   // local: the others, by name
	TArray<FLiveChatLine> LiveChat;
	int64 LiveChatAfter = -1;                       // the last chat line seen (-1: just arrived)
	FString LiveOwner, LivePid, LiveRoomName;
	bool bLiveBusy = false;                         // an update is on its way
	bool bLiveIn = false;                           // the server answered: in the room
	double LiveNext = 0.0, LiveLastOk = 0.0;
	int32 LiveFails = 0;
	TSharedPtr<class SWidget> LiveChatRoot;
	TSharedPtr<class SEditableTextBox> LiveChatBox;
	FString LiveChatText;
	bool bLiveChatSend = false, bLiveChatClose = false;
	float LiveChatCooldown = 0.f;
	void TickLive(float DeltaSeconds);
	void TickLiveChat();
	void TickLiveRemote(float DeltaSeconds);
	void BeginLiveRemote();
	void EndLive();
	void PushLiveSnap(const TSharedPtr<FJsonObject>& State);
	void ApplyLiveAnswer(const TSharedPtr<FJsonObject>& J);
	void AddLiveLine(const FString& Who, const FString& Said, bool bMine = false);
	void LivePuff(const FVector& Where);
	void ClearLive(bool bTellServer);
	TSharedPtr<FJsonObject> CaptureLiveState() const;
	TArray<USceneComponent*> LiveJoints() const;
	FString LiveDoingNow() const;
	int32 EmoteIdx = -1;
	float EmoteTime = 0.f;
	void PoseEmote(float DeltaSeconds, float GroundSpeed, bool bAir);
	FString LiveFollow;
	bool bLiveFollowSprint = false;
	float LiveFollowStuck = 0.f;
	FVector LiveFollowFrom = FVector::ZeroVector;
	void TickLiveFollow(float DeltaSeconds);
	double LiveFollowHop = 0.0;
	bool bLiveFollowJumped = false;
	void SendLiveSay(const FString& Said);
	double LiveEditsAt = -1.0;                      // the owner's last change to this planet, as the server saw it
	bool bLiveFetching = false;
	TMap<FString, double> LiveGreeted;              // when each one was last pointed out as being close by
	FString LiveEmoteLine(const FString& Who, const FString& Said, bool* bAtMe) const;

	// The user settings (PlanetSettingsPanel.cpp)
	TSharedPtr<class SWidget> SettingsRoot;
	TSharedPtr<class SEditableTextBox> SettingsKey;
	TSharedPtr<class SEditableTextBox> SettingsModel;
	TSharedPtr<class SEditableTextBox> SettingsUrl;   // 其他 AI's address
	FString SettingsStatus;
	bool bSettingsClose = false;
	bool bSettingsTesting = false;
	bool bSettingsSwitchUser = false;               // 换人 was pressed: done on the next tick, after closing
	bool bSettingsQuit = false;                     // 退出游戏 was confirmed: done on the next tick, after closing
	double SettingsQuitArmed = 0.0;                 // 退出游戏 was pressed once: a second press until then quits
	void OpenSettings();
	void CloseSettings();
	void TickSettings();
	// The login screen (PlanetLogin.cpp)
	TSharedPtr<class SWidget> LoginRoot;
	TSharedPtr<class SEditableTextBox> LoginName;
	TSharedPtr<class SEditableTextBox> LoginPass;
	FString LoginMessage;
	bool bLoginError = false;
	bool bLoginSubmit = false;     // pressed in the widget, handled on the next tick
	bool bNoteShown = false;
	double ReloadAt = 0.0;         // when to build the level again for whoever just logged in / out
	void OpenLogin();
	void CloseLogin();
	/** true while the login screen (or the reload after it) has the game. */
	bool TickLogin();
	void ReloadForUser();
	/** The text box being typed in (typed boards), for the API. */
	bool IsTypingOnBoard() const { return TextEditorBox.IsValid(); }
	float WriteTime = 0.f;
	bool bPenDown = false;
	bool bPenOnBoard = false;
	bool bErasing = false;
	FVector2D PenUV = FVector2D::ZeroVector;
	FVector2D LastUV = FVector2D::ZeroVector;
	bool bFirstPerson = false;
	float ArmBeforeFirstPerson = 650.f;
	// Inspecting
	bool bInspecting = false;
	bool bInspectInHand = false;
	bool bInspectWasFirstPerson = false;
	TWeakObjectPtr<APlanetProp> Inspecting;
	FQuat InspectRot = FQuat::Identity;            // the thing's rotation relative to the view
	FQuat InspectSavedHoldRot = FQuat::Identity;
	float InspectDist = 30.f;                      // eyes to its centre (cm)
	float InspectZoom = 0.f;                       // 0..1 for things looked at where they stand
	UPROPERTY() TObjectPtr<UPointLightComponent> InspectLight;
	void TickInspect(float DeltaSeconds);
	float GetInspectFOV() const;
	bool GetInspectHold(FVector& OutLocation, FQuat& OutRotation) const;
	void LookAtPoint(const FVector& Point);
	bool bClockPanel = false;
	int32 PanelSel = -1;
	bool bRocketPanel = false;
	TWeakObjectPtr<class APlanetRocketStation> RocketPanelStation;
	void TickRocketPanel();

	// ---------- Teleport towers and the star map (PlanetMap.cpp) ----------
	void TickWaypoints(float DeltaSeconds);
	void ToggleMap();
	void TickMap(float DeltaSeconds);
	void MapZoom(float Wheel);
	void UpdateMapCamera();
	void SelectWaypoint(int32 Index, bool bTurnGlobe);
	void StartTeleport(int32 Index);
	void ArriveAt(class APlanetWaypoint* W);
	UPROPERTY(Transient) TArray<TObjectPtr<class APlanetWaypoint>> Waypoints;
	bool bWaypointsPlaced = false;
	UPROPERTY(Transient) TObjectPtr<class ACameraActor> MapCam;
	bool bMapOpen = false;
	float MapTime = 0.f;
	FQuat MapQ = FQuat::Identity;           // camera orientation (looking at the planet centre)
	FQuat MapQTarget = FQuat::Identity;
	bool bMapTurning = false;
	float MapDist = 0.f, MapDistTarget = 0.f;
	int32 MapSel = -1;
	FVector2D MapPressPos = FVector2D::ZeroVector, MapLastMouse = FVector2D::ZeroVector;
	bool bMapPressed = false, bMapDragged = false;
	int32 TeleportTo = -1;
	int32 TeleportPhase = 0;                // 1 fading out, 2 fading in
	float TeleportFade = 0.f;

	FString ToastText;
	float ToastTime = 0.f;

	// ---------- Scripting API (PlanetApi.cpp): commands from the console, HTTP or Blueprints ----------
	friend class FPlanetApi;
	/** Movement, driving and walking that an API call asked to keep going for a while. */
	void ApiTick(float DeltaSeconds);
	TSharedPtr<struct FPlanetApiDrive> ApiDrive;

	// ---------- Daily activities (PlanetDaily.cpp): keys 1-8, shown as a bar by the HUD ----------
	friend class APlanetHUD;
	friend class APlanetPlayerController;
	void BuildDaily();
	void TickDaily(float DeltaSeconds);
	/** Arms, head and props for the current activity (after the walk / seat poses). */
	void PoseDaily(float DeltaSeconds);
	void UseDaily(int32 Index);
	bool CanStartDaily(int32 Index, FString* OutWhy) const;
	void StartActivity(EPlanetActivity A);
	void StopActivity();
	void DailyMessage(const FString& Msg, const FLinearColor& Color = FLinearColor(1.f, 0.95f, 0.85f));
	bool IsPhotoMode() const { return Activity == EPlanetActivity::Photo; }
	bool ActivityUsesHands() const;
	void TakePhoto();
	void ToggleStickyNote();
	void LoadStickyNotes();
	void SaveStickyNotes();
	void DrawLaptopScreen();
	void PoseArm(int32 Side, const FVector& WorldTarget, const FVector& Pole, float Twist, float Alpha);
	/** Two-bone leg IK: the ankle to WorldAnkle (knee forward), the foot turned to FootWorld. PlanetRiding.cpp */
	void PoseLeg(int32 Side, const FVector& WorldAnkle, const FQuat& FootWorld);
	/** Aboard a vehicle that shows its driver: sitting, pedalling or standing in the basket. */
	void PoseRiding(float DeltaSeconds);
	/** Under the sea surface the view turns blue-green and darker with depth. */
	void UpdateUnderwaterView();
	void SpawnPuff(const FVector& Pos, const FVector& Vel, float Size0, float Size1, float Life, float Opacity, const FLinearColor& Color, float Glow);
	void TickPuffs(float DeltaSeconds);
	void ShowProp(UStaticMeshComponent* C, bool bShow, const FTransform& Xf);

	// Action bar (page 0: dash, pick up, backpack, put down, throw, jump, use) and the backpack
	int32 BarPage = 0;
	void UseAction(int32 Index);
	bool CanUseAction(int32 Index, FString* OutWhy) const;
	void TickActions(float DeltaSeconds);
	class APlanetProp* FindNearbyProp() const;
	bool StashHeld();
	bool TakeOutLast(bool bQuiet = false);
	void PutDownHeld();
	FTransform HandsXf(float Radius) const;
	float ActionCD[8] = {};
	float ActionFlash[8] = {};
	float ActionDenied[8] = {};
	float DashTime = 0.f;
	FVector DashDir = FVector::ZeroVector;
	FVector DashLastPos = FVector::ZeroVector;
	float DashPuffTimer = 0.f;
	float JumpTapTimer = 0.f;
	TArray<TWeakObjectPtr<class APlanetProp>> Backpack;
	float BackpackFlash = 0.f;

	EPlanetActivity Activity = EPlanetActivity::None;
	EPlanetActivity PosedActivity = EPlanetActivity::None;   // still posed while blending out
	float ActivityTime = 0.f;
	float ActivityBlend = 0.f;
	float DailyCD[8] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
	float DailyFlash[8] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
	float DailyDenied[8] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
	FString DailyMsg;
	FLinearColor DailyMsgColor = FLinearColor::White;
	float DailyMsgTime = 0.f;

	// Today's tally (shown on the watch)
	float WalkedCm = 0.f;
	int32 CallsToday = 0, PhotosToday = 0, CoffeesToday = 0, TypedToday = 0;
	float SweptM2 = 0.f;

	// Phone call
	int32 CallContact = -1;
	int32 NextContact = 0;
	int32 CallLine = -1;
	float CallLineTime = 0.f;
	bool bCallConnected = false;
	bool bCallEnded = false;
	float CallSeconds = 0.f;

	// Camera
	float PhotoFOV = 70.f;
	bool bFirstPersonBeforePhoto = false;
	float ShutterFlash = 0.f;
	FString PendingPhoto;
	float PendingPhotoTime = 0.f;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> PhotoThumb;
	float PhotoThumbTime = 0.f;
	FString LastPhotoName;

	// Laptop
	int32 LaptopDoc = 0;
	int32 LaptopChars = 0;
	float TypeTimer = 0.f;
	float LaptopRedraw = 0.f;
	float LidOpen = 0.f;
	UPROPERTY(Transient) TObjectPtr<class UTextureRenderTarget2D> LaptopRT;

	// Broom
	float SweepPhase = 0.f;
	FVector LastBroomHead = FVector::ZeroVector;
	float DustTimer = 0.f;
	float NudgeTimer = 0.f;

	// Coffee
	float SteamTimer = 0.f;

	// Sticky notes (persisted in Saved/Boards/StickyNotes.txt)
	struct FNoteRec { FString Key; FTransform Xf; int32 Color = 0; TWeakObjectPtr<class APlanetBoard> Board; };
	TArray<FNoteRec> Notes;
	bool bNotesLoaded = false;
	class APlanetBoard* SpawnStickyNote(const FString& Key, const FTransform& Surface, int32 Color);

	// Props held during activities (absolute transforms, placed every frame)
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PhoneComp;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> PhoneScreen;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> CupComp;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> LaptopBase;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> LaptopLid;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> LaptopScreen;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> BroomComp;
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> PropMID;
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> PhoneScreenMID;
	float PropOcclusion = -1.f;

	// Small translucent puffs: coffee steam, dust from the broom
	struct FPuff
	{
		bool bActive = false;
		FVector Pos = FVector::ZeroVector, Vel = FVector::ZeroVector;
		float Age = 0.f, Life = 1.f, S0 = 1.f, S1 = 2.f, Opacity = 0.2f;
	};
	TArray<FPuff> Puffs;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> PuffComps;
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> PuffMIDs;


	void SetFlying(bool bFly);
	void ApplySpeeds();

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY(Transient) TObjectPtr<UInputAction> MoveAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> LookAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ZoomAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> JumpAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> UpDownAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> FlyAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> SprintAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> QuitAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> TimeAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> HomeAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> BoatAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> PlaneAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> SkyAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> RocketAction;
	TWeakObjectPtr<AActor> RocketRide;
	UPROPERTY(Transient) TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(Transient) TObjectPtr<APlanetVehicle> DrivenCar;
	FVector LastCarForward = FVector::ZeroVector;
	/** Seconds since the mouse last turned the view (the plane's camera only tilts by itself when left alone). */
	float LookIdleTime = 10.f;
	float ArmLengthBeforeDriving = 650.f;

	// Body parts
	UStaticMeshComponent* AddPart(const TCHAR* Name, USceneComponent* Parent, class UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FRotator& Rot = FRotator::ZeroRotator);

	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> VisualRoot;
	/**
	 * The body as a solid for flying objects: a capsule 9 cm inside the walking capsule, physics only, blocking only
	 * loose physics objects. Walking never reaches it (the movement capsule stops first), so it never shoves things
	 * you walk into; only things moving faster than you get in and bounce off.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<class UCapsuleComponent> BodyBlocker;
	float FlinchTime = 0.f, FlinchStrength = 0.f;
	FVector FlinchDir = FVector::ZeroVector;
	bool bFlinchPosed = false;
	void TickFlinch(float DeltaSeconds);
	/** First person: the camera sits at the explorer's eyes (or the driver's eyes in the car) and follows the head. */
	FVector FPEye = FVector::ZeroVector;
	bool bFPEyeValid = false;
	void UpdateFirstPersonCamera(float DeltaSeconds);
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> BodyPivot;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> LegL;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> LegR;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> ArmL;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> ArmR;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> HeadPivot;

	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> KneeL;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> KneeR;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> AnkleL;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> AnkleR;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> ElbowL;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> ElbowR;

	/** Builds the sculpted body meshes (see HumanBody.h) and paints them. */
	void BuildBody();

	// The skinned human body (see PlanetSkinnedBody.cpp). When Content/Character/SK_Explorer exists it replaces the
	// sculpted body (only the jetpack and wrist computer stay), and follows the same joints every frame.
	void BuildSkinnedBody(class USkeletalMesh* Mesh);
	// The cartoon style has its own version of the body (SK_ExplorerToon); the body is rebuilt when the style changes.
	void RefreshSkinStyle();
	UPROPERTY(Transient) TObjectPtr<class USkeletalMesh> SkinAssetReal;
	UPROPERTY(Transient) TObjectPtr<class USkeletalMesh> SkinAssetToon;
	bool bSkinToon = false;
	void UpdateSkinnedBody();
	UPROPERTY(Transient) TObjectPtr<class UPoseableMeshComponent> SkinMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> SkinMIDs;
	TSharedPtr<struct FPlanetSkinRig> SkinRig;
	bool bSkinHeadHidden = false;
	TArray<float> SkinAmbient;
	float SkinAmbientDay = -1.f;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> BodyParts;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Flames;
	// Glide wings (PlanetGlideWings.cpp): shoulder joints on the jetpack, wrist joints, and the feathered
	// meshes in the order left arm, left hand, right arm, right hand
	UPROPERTY(Transient) TObjectPtr<USceneComponent> WingL;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> WingR;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> WingHandL;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> WingHandR;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> WingMeshes;
	void BuildGlideWings(class UMaterialInterface* Lit);
	void UpdateGlideWings(float DeltaSeconds, bool bGliding);
	float LastWingYaw = 0.f;
	float WingBank = 0.f;

	float WalkPhase = 0.f;
	float Swing = 0.f;
	float TargetArmLength = 650.f;
	// The way in (PlanetCharacter.cpp, TickIntro): -1 not started, 0..1 playing, 1 done
	float IntroT = -1.f;
	float IntroHoldAt = -1.f;
	FRotator IntroRel = FRotator::ZeroRotator;   // the view it lands on, relative to gravity
	void TickIntro(float DeltaSeconds);
	void EndIntro();
	float VerticalInput = 0.f;
	float BaseFOV = 85.f;
	bool bSprinting = false;
	/** Space is held: the jetpack lifts you for as long as it stays held (see TickJetpack). */
	bool bJetpackHold = false;
	float JetHeldTime = 0.f;      // how long Space has been held
	float JetDelay = 0.f;         // a press on the ground is a plain jump for this long, then the jetpack takes over
	bool bJetting = false;        // the jetpack is lifting you this frame
	bool bJetGlide = false;       // after a jetpack climb the wings open on the way down
	/** Climb speed of the jetpack (cm/s), and the height above the ground where it fades out (m). */
	static constexpr float JetClimbSpeed = 750.f;
	static constexpr float JetCeilingM = 150.f;
	/** Upward speed of the jetpack leap out of the water (cm/s; ~3 m high at the normal gravity) */
	static constexpr float WaterLeapSpeed = 1000.f;
	float GlideBlend = 0.f;
	void TickJetpack(float DeltaSeconds);
	/** Walking into ground too steep to walk on climbs it (cliffs, the banks of the channels). */
	bool bClimbing = false;
	float ClimbPhase = 0.f;
	static constexpr float ClimbSpeed = 300.f;
	/** The last thing the capsule bumped into while moving (climbing looks at it as well as probing ahead). */
	TWeakObjectPtr<UPrimitiveComponent> LastBumpComp;
	FVector LastBumpNormal = FVector::ZeroVector;
	double LastBumpTime = -1.0;
	void TickClimb(float DeltaSeconds);
	bool bWantsFly = false;

	// Swimming (see PlanetSwim.cpp): in water deeper than about chest height the explorer floats at the
	// surface (movement mode Flying, held at the waterline) and swims: treading water when idle, front crawl
	// when moving. Shallower than that they stand up again.
	void UpdateSwimming(float DeltaSeconds);
	void SetSwimming(bool bSwim);
	void PoseSwimming(float DeltaSeconds, float GroundSpeed);
	/** Two-bone arm IK: puts the palm at Target (BodyPivot space, relative to the shoulder), elbow towards Pole. */
	void ArmIK(int32 Side, const FVector& Target, const FVector& Pole, FQuat& OutArm, FQuat& OutElbow) const;
	bool bSwimming = false;
	float SwimCycle = 0.f;     // front crawl: arm cycle position (0..1, left arm; the right is half a cycle behind)
	float TreadCycle = 0.f;    // treading water: sculling / eggbeater cycle
	float SwimBlend = 0.f;     // 0 treading upright .. 1 swimming flat
	/** Capsule centre height above sea level while swimming. */
	float SwimFloatHeight = -20.f;

	// Water effects: a small pool of ripple rings and foam patches lying on the sea surface
	struct FWaterFx
	{
		bool bActive = false;
		bool bFoam = false;
		FVector Pos = FVector::ZeroVector;   // on the sea surface
		float Age = 0.f, Life = 1.f, R0 = 10.f, R1 = 50.f, Alpha = 0.3f, Spin = 0.f;
	};
	void BuildWaterFx();
	void SpawnWaterFx(const FVector& WorldPos, bool bFoam, float R0, float R1, float Life, float Alpha);
	void TickWaterFx(float DeltaSeconds);
	void EmitSwimFx(float DeltaSeconds, float Depth, bool bWading);
	TArray<FWaterFx> WaterFx;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> WaterFxComps;
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> WaterFxMIDs;
	UPROPERTY(Transient) TObjectPtr<class UStaticMesh> RippleMesh;
	UPROPERTY(Transient) TObjectPtr<class UStaticMesh> FoamMesh;
	float RippleTimer = 0.f;
	float PrevCycle = 0.f;

	// Splash: drops of water thrown up when you fall in (or leap out), flying and falling back under the planet's
	// pull; one instanced mesh for all of them
	struct FWaterDrop
	{
		FVector Pos = FVector::ZeroVector, Vel = FVector::ZeroVector;
		float Age = 0.f, Life = 1.f, Size = 5.f;
	};
public:
	/** Throws up a splash of drops from the water surface at At; Strength about 0.2 (a hop) .. 1.2 (a long fall). */
	void SpawnSplash(const FVector& At, float Strength);
private:
	void TickDrops(float DeltaSeconds);
	TArray<FWaterDrop> Drops;
	UPROPERTY(Transient) TObjectPtr<class UInstancedStaticMeshComponent> DropsMesh;
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> DropsMID;

	// ---------- Sound (PlanetCharacterAudio.cpp) ----------
	// Footsteps by what is underfoot, jumps and landings, splashes and strokes in the water, the jetpack, the rush
	// of air when moving fast, and the ambience of where you are: wind, waves near the sea, birds by day
	// (quieter indoors), the lava planet's rumble.
	void TickAudio(float DeltaSeconds, bool bGliding);
	void MakeAudioLoops();
	const TCHAR* StepSound(float& OutVolume) const;
	float StepDistance = 0.f;          // the walk cycle's half turn at the last footstep
	float AudioSwimCycle = 0.f;
	float BirdTimer = 4.f;
	float AudioStartDelay = 1.5f;      // no landing thump for the drop onto the planet at the start
	bool bAudioWasSwimming = false;
	bool bAudioMadeLoops = false;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> JetLoop;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> AirLoop;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> WindLoop;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> WavesLoop;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> RumbleLoop;
	float WavesNear = 0.f;             // 0..1, re-measured every half second
	float WavesTimer = 0.f;
};
