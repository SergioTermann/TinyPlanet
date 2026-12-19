#include "PlanetCharacter.h"
#include "PlanetAudio.h"
#include "PlanetRocket.h"
#include "PlanetSkyDeck.h"
#include "PlanetDaily.h"

#include "PlanetMovementComponent.h"
#include "PlanetPlayerController.h"
#include "PlanetWorld.h"
#include "PlanetCar.h"
#include "PlanetBoat.h"
#include "PlanetPlane.h"
#include "HumanBody.h"
#include "PlanetInteract.h"
#include "PhysicsEngine/PhysicsHandleComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/LocalPlayer.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PlanetExit.h"
#include "Misc/CommandLine.h"
#include "PlanetUser.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

APlanetCharacter::APlanetCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPlanetMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(40.f, 90.f);
	// Query only: walking, standing and step checks still use the capsule, but the physics solver never sees it as a solid
	// body. Otherwise it shoves loose objects out of the way with unlimited force (a low box touched by the round bottom
	// of the capsule went through the floor at 12 m/s); UPlanetMovementComponent pushes them instead, by their weight.
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryOnly);

	BodyBlocker = CreateDefaultSubobject<UCapsuleComponent>(TEXT("BodyBlocker"));
	BodyBlocker->SetupAttachment(GetCapsuleComponent());
	BodyBlocker->InitCapsuleSize(31.f, 81.f);
	BodyBlocker->SetCollisionObjectType(ECC_Pawn);
	BodyBlocker->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	BodyBlocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	BodyBlocker->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	BodyBlocker->SetCanEverAffectNavigation(false);
	BodyBlocker->SetGenerateOverlapEvents(false);
	BodyBlocker->CanCharacterStepUpOn = ECB_No;
	GetMesh()->SetVisibility(false);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->MaxWalkSpeed = WalkSpeed;
	Move->MaxFlySpeed = FlySpeed;
	Move->MaxAcceleration = 4000.f;
	Move->BrakingDecelerationWalking = 4000.f;
	Move->BrakingDecelerationFlying = 4000.f;
	Move->JumpZVelocity = 800.f;
	Move->AirControl = 0.7f;
	Move->GravityScale = 1.7f;
	Move->MaxStepHeight = 60.f;
	Move->SetWalkableFloorAngle(50.f);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, 70.f));
	CameraBoom->TargetArmLength = TargetArmLength;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 12.f;
	CameraBoom->ProbeSize = 16.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->SetFieldOfView(BaseFOV);

	// ---- Body (+X is forward, feet at Z=0 of VisualRoot) ----
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
	UStaticMesh* Con = ConeMesh.Object;

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(RootComponent);
	VisualRoot->SetRelativeLocation(FVector(0.f, 0.f, -90.f));

	// ---- The explorer, ~1.8 m tall: feet at Z=0 of VisualRoot, hip joints at 92 cm.
	// Only the joints are created here; the sculpted meshes are generated in BeginPlay (HumanBody.cpp).
	BodyPivot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyPivot"));
	BodyPivot->SetupAttachment(VisualRoot);
	BodyPivot->SetRelativeLocation(FVector(0.f, 0.f, 92.f));

	HeadPivot = CreateDefaultSubobject<USceneComponent>(TEXT("HeadPivot"));
	HeadPivot->SetupAttachment(BodyPivot);
	HeadPivot->SetRelativeLocation(FVector(0, 0, HumanBody::HeadZ));

	auto MakeJoint = [&](const TCHAR* Name, USceneComponent* Parent, const FVector& Loc)
	{
		USceneComponent* J = CreateDefaultSubobject<USceneComponent>(Name);
		J->SetupAttachment(Parent);
		J->SetRelativeLocation(Loc);
		return J;
	};
	LegL = MakeJoint(TEXT("LegL"), BodyPivot, FVector(0, HumanBody::HipY, 0));
	LegR = MakeJoint(TEXT("LegR"), BodyPivot, FVector(0, -HumanBody::HipY, 0));
	KneeL = MakeJoint(TEXT("LegLKnee"), LegL, FVector(0, 0, HumanBody::KneeZ));
	KneeR = MakeJoint(TEXT("LegRKnee"), LegR, FVector(0, 0, HumanBody::KneeZ));
	AnkleL = MakeJoint(TEXT("LegLAnkle"), KneeL, FVector(0, 0, HumanBody::AnkleZ));
	AnkleR = MakeJoint(TEXT("LegRAnkle"), KneeR, FVector(0, 0, HumanBody::AnkleZ));
	ArmL = MakeJoint(TEXT("ArmL"), BodyPivot, FVector(0, HumanBody::ShoulderY, HumanBody::ShoulderZ));
	ArmR = MakeJoint(TEXT("ArmR"), BodyPivot, FVector(0, -HumanBody::ShoulderY, HumanBody::ShoulderZ));
	ElbowL = MakeJoint(TEXT("ArmLElbow"), ArmL, FVector(0, 0, HumanBody::ElbowZ));
	ElbowR = MakeJoint(TEXT("ArmRElbow"), ArmR, FVector(0, 0, HumanBody::ElbowZ));

	Handle = CreateDefaultSubobject<UPhysicsHandleComponent>(TEXT("CarryHandle"));
	Handle->LinearStiffness = 1400.f;
	Handle->LinearDamping = 160.f;
	Handle->AngularStiffness = 1800.f;
	Handle->AngularDamping = 300.f;
	Handle->InterpolationSpeed = 30.f;

	// Jetpack flames (shown while thrusting)
	using namespace HumanBody;
	Flames.Add(AddPart(TEXT("FlameL"), BodyPivot, Con, FVector(NozzleX, NozzleY, NozzleZ - 18.f), FVector(0.06f, 0.06f, 0.35f), FRotator(180, 0, 0)));
	Flames.Add(AddPart(TEXT("FlameR"), BodyPivot, Con, FVector(NozzleX, -NozzleY, NozzleZ - 18.f), FVector(0.06f, 0.06f, 0.35f), FRotator(180, 0, 0)));

	// Glide wings: the shoulder joints sit on the top corners of the jetpack, the wrists at the end of the arm
	// meshes; the meshes themselves are built in BeginPlay (PlanetGlideWings.cpp)
	WingL = MakeJoint(TEXT("GlideWingL"), BodyPivot, FVector(-21.f, 11.f, HumanBody::ShoulderZ - 5.f));
	WingR = MakeJoint(TEXT("GlideWingR"), BodyPivot, FVector(-21.f, -11.f, HumanBody::ShoulderZ - 5.f));
	WingHandL = MakeJoint(TEXT("GlideWingHandL"), WingL, FVector(2.f, 55.f, 0.f));
	WingHandR = MakeJoint(TEXT("GlideWingHandR"), WingR, FVector(2.f, -55.f, 0.f));
	WingMeshes.Add(AddPart(TEXT("GlideWingArmL"), WingL, nullptr, FVector::ZeroVector, FVector::OneVector, FRotator::ZeroRotator));
	WingMeshes.Add(AddPart(TEXT("GlideWingHandMeshL"), WingHandL, nullptr, FVector::ZeroVector, FVector::OneVector, FRotator::ZeroRotator));
	WingMeshes.Add(AddPart(TEXT("GlideWingArmR"), WingR, nullptr, FVector::ZeroVector, FVector::OneVector, FRotator::ZeroRotator));
	WingMeshes.Add(AddPart(TEXT("GlideWingHandMeshR"), WingHandR, nullptr, FVector::ZeroVector, FVector::OneVector, FRotator::ZeroRotator));
}

UStaticMeshComponent* APlanetCharacter::AddPart(const TCHAR* Name, USceneComponent* Parent, UStaticMesh* PartMesh, const FVector& Loc, const FVector& Scale, const FRotator& Rot)
{
	UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	C->SetupAttachment(Parent);
	C->SetStaticMesh(PartMesh);
	C->SetRelativeLocation(Loc);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(Scale);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->CanCharacterStepUpOn = ECB_No;
	// Also receive the villa's interior fill lights (lighting channel 1)
	C->LightingChannels.bChannel1 = true;
	return C;
}

UPlanetMovementComponent* APlanetCharacter::GetPlanetMovement() const
{
	return Cast<UPlanetMovementComponent>(GetCharacterMovement());
}

void APlanetCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (bLiveRemote)
	{
		// someone else in the live room: just the body, posed from the network (PlanetLive.cpp)
		BeginLiveRemote();
		return;
	}

	BuildBody();
	BuildWaterFx();
	BuildDaily();

	TargetArmLength = CameraBoom->TargetArmLength;
	ApplySpeeds();
}

void APlanetCharacter::BuildBody()
{
	using namespace HumanBody;

	UMaterialInterface* Lit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Lit.M_Lit"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Lit) Lit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Glow) Glow = Lit;
	BuildGlideWings(Lit);
	auto LoadOr = [Lit](const TCHAR* Path)
	{
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		return M ? M : Lit;
	};
	// Skin scatters light under the surface, fabric has a weave and a soft sheen, hair has strands
	UMaterialInterface* SkinMat = LoadOr(TEXT("/Game/Materials/M_Skin.M_Skin"));
	UMaterialInterface* Cloth = LoadOr(TEXT("/Game/Materials/M_Cloth.M_Cloth"));
	UMaterialInterface* HairMat = LoadOr(TEXT("/Game/Materials/M_Hair.M_Hair"));

	auto MakeMID = [this](UMaterialInterface* Base, const FLinearColor& Color, float Rough, float Metal, float Intensity = 0.f)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
		MID->SetScalarParameterValue(TEXT("Metallic"), Metal);
		MID->SetScalarParameterValue(TEXT("Intensity"), Intensity);
		return MID;
	};

	// Linear colours, one material per body material
	UMaterialInterface* Mats[int32(EMat::Count)] = {};
	const FLinearColor SkinTone(0.78f, 0.50f, 0.34f);
	Mats[int32(EMat::Skin)]       = MakeMID(SkinMat, SkinTone, 0.55f, 0.f);
	// A faint warm glow stands in for the bounce light that keeps skin under the nose and jaw from going blue
	if (UMaterialInstanceDynamic* SkinMID = Cast<UMaterialInstanceDynamic>(Mats[int32(EMat::Skin)]))
	{
		SkinMID->SetVectorParameterValue(TEXT("Emissive"), SkinTone * 0.05f);
		SkinMID->SetVectorParameterValue(TEXT("Subsurface"), FLinearColor(0.85f, 0.24f, 0.13f));
	}
	Mats[int32(EMat::Hair)]       = MakeMID(HairMat, FLinearColor(0.022f, 0.017f, 0.014f), 0.4f, 0.f);
	Mats[int32(EMat::Jacket)]     = MakeMID(Cloth, FLinearColor(0.12f, 0.32f, 0.48f), 0.76f, 0.f);
	Mats[int32(EMat::JacketDark)] = MakeMID(Cloth, FLinearColor(0.025f, 0.045f, 0.075f), 0.7f, 0.f);
	Mats[int32(EMat::Pants)]      = MakeMID(Cloth, FLinearColor(0.045f, 0.075f, 0.14f), 0.8f, 0.f);
	Mats[int32(EMat::Boot)]       = MakeMID(Lit, FLinearColor(0.11f, 0.06f, 0.032f), 0.5f, 0.f);
	Mats[int32(EMat::Sole)]       = MakeMID(Lit, FLinearColor(0.55f, 0.53f, 0.50f), 0.85f, 0.f);
	Mats[int32(EMat::Gear)]       = MakeMID(Lit, FLinearColor(0.05f, 0.055f, 0.06f), 0.5f, 0.2f);
	Mats[int32(EMat::Metal)]      = MakeMID(Lit, FLinearColor(0.6f, 0.6f, 0.62f), 0.3f, 0.9f);
	Mats[int32(EMat::EyeWhite)]   = MakeMID(Lit, FLinearColor(0.75f, 0.73f, 0.70f), 0.2f, 0.f);
	Mats[int32(EMat::Iris)]       = MakeMID(Lit, FLinearColor(0.03f, 0.016f, 0.008f), 0.15f, 0.f);
	Mats[int32(EMat::Pupil)]      = MakeMID(Lit, FLinearColor(0.004f, 0.004f, 0.004f), 0.1f, 0.f);
	Mats[int32(EMat::Lips)]       = MakeMID(Lit, FLinearColor(0.55f, 0.24f, 0.20f), 0.45f, 0.f);
	Mats[int32(EMat::Stripe)]     = MakeMID(Lit, FLinearColor(0.70f, 0.72f, 0.75f), 0.3f, 0.4f);
	Mats[int32(EMat::Lace)]       = MakeMID(Lit, FLinearColor(0.45f, 0.40f, 0.30f), 0.8f, 0.f);
	Mats[int32(EMat::Screen)]     = MakeMID(Glow, FLinearColor(0.15f, 0.75f, 1.f), 0.f, 0.f, 4.f);
	Mats[int32(EMat::SkinSoft)]   = Mats[int32(EMat::Skin)];
	Mats[int32(EMat::Brow)]       = Mats[int32(EMat::Hair)];

	FPivots Piv;
	Piv.Body = BodyPivot; Piv.Head = HeadPivot;
	Piv.Hip[0] = LegL; Piv.Hip[1] = LegR;
	Piv.Knee[0] = KneeL; Piv.Knee[1] = KneeR;
	Piv.Ankle[0] = AnkleL; Piv.Ankle[1] = AnkleR;
	Piv.Shoulder[0] = ArmL; Piv.Shoulder[1] = ArmR;
	Piv.Elbow[0] = ElbowL; Piv.Elbow[1] = ElbowR;
	// A rigged human replaces the sculpted body when the asset is there (Tools/Character builds it)
	SkinAssetReal = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Character/SK_Explorer.SK_Explorer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	SkinAssetToon = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Character/SK_ExplorerToon.SK_ExplorerToon"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	// (the cartoon style is the default; RefreshSkinStyle swaps to the other body if the saved style says so)
	bSkinToon = SkinAssetToon != nullptr;
	USkeletalMesh* SkinAsset = bSkinToon ? SkinAssetToon.Get() : SkinAssetReal.Get();
	TArray<FPart> Parts;
	HumanBody::Build(this, Piv, Parts, SkinAsset != nullptr);

	for (const FPart& Part : Parts)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Part.Mesh);
		C->SetMaterial(0, Mats[int32(Part.Mat)]);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->CanCharacterStepUpOn = ECB_No;
		C->LightingChannels.bChannel1 = true;   // also lit by the villa's interior fill lights
		const bool bTiny = Part.Mat == EMat::EyeWhite || Part.Mat == EMat::Iris || Part.Mat == EMat::Pupil
			|| Part.Mat == EMat::Lips || Part.Mat == EMat::Lace || Part.Mat == EMat::Screen
			|| Part.Mat == EMat::SkinSoft || Part.Mat == EMat::Brow;
		C->SetCastShadow(!bTiny);
		C->SetupAttachment(Part.Pivot);
		C->RegisterComponent();
		BodyParts.Add(C);
	}
	BuildSkinnedBody(SkinAsset);
	if (SkinMesh)
	{
		for (UStaticMeshComponent* F : Flames) F->AddRelativeLocation(FVector(-GearBackShift, 0.f, 0.f));
	}
	VisualRoot->SetVisibility(!IsDriving(), true);

	UMaterialInstanceDynamic* FlameMID = MakeMID(Glow, FLinearColor(1.f, 0.38f, 0.08f), 0.f, 0.f, 14.f);
	for (UStaticMeshComponent* F : Flames)
	{
		F->SetMaterial(0, FlameMID);
		F->SetVisibility(false);
		F->SetCastShadow(false);
	}
}

// ------------------------------------------------------------------------------------------
// Input
// ------------------------------------------------------------------------------------------

void APlanetCharacter::EnsureInput()
{
	if (Mapping) return;

	Mapping = NewObject<UInputMappingContext>(this, TEXT("IMC_Planet"));

	auto NewAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* A = NewObject<UInputAction>(this, Name);
		A->ValueType = Type;
		return A;
	};
	MoveAction   = NewAction(TEXT("IA_Move"), EInputActionValueType::Axis2D);
	LookAction   = NewAction(TEXT("IA_Look"), EInputActionValueType::Axis2D);
	ZoomAction   = NewAction(TEXT("IA_Zoom"), EInputActionValueType::Axis1D);
	JumpAction   = NewAction(TEXT("IA_Jump"), EInputActionValueType::Boolean);
	UpDownAction = NewAction(TEXT("IA_UpDown"), EInputActionValueType::Axis1D);
	FlyAction    = NewAction(TEXT("IA_Fly"), EInputActionValueType::Boolean);
	SprintAction = NewAction(TEXT("IA_Sprint"), EInputActionValueType::Boolean);
	QuitAction   = NewAction(TEXT("IA_Quit"), EInputActionValueType::Boolean);
	TimeAction   = NewAction(TEXT("IA_Time"), EInputActionValueType::Boolean);
	HomeAction   = NewAction(TEXT("IA_Home"), EInputActionValueType::Boolean);
	BoatAction   = NewAction(TEXT("IA_Boat"), EInputActionValueType::Boolean);
	PlaneAction  = NewAction(TEXT("IA_Plane"), EInputActionValueType::Boolean);
	SkyAction    = NewAction(TEXT("IA_Sky"), EInputActionValueType::Boolean);
	RocketAction = NewAction(TEXT("IA_Rocket"), EInputActionValueType::Boolean);
	InteractAction = NewAction(TEXT("IA_Interact"), EInputActionValueType::Boolean);

	auto Map = [this](UInputAction* A, const FKey& Key, bool bSwizzle = false, bool bNegate = false)
	{
		FEnhancedActionKeyMapping& M = Mapping->MapKey(A, Key);
		if (bSwizzle) M.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Mapping));
		if (bNegate)  M.Modifiers.Add(NewObject<UInputModifierNegate>(Mapping));
	};

	// WASD -> X = right, Y = forward
	Map(MoveAction, EKeys::W, true);
	Map(MoveAction, EKeys::S, true, true);
	Map(MoveAction, EKeys::D);
	Map(MoveAction, EKeys::A, false, true);
	Map(MoveAction, EKeys::Gamepad_Left2D);

	// Mouse: negate Y so moving the mouse up looks up (same as the UE templates)
	{
		FEnhancedActionKeyMapping& M = Mapping->MapKey(LookAction, EKeys::Mouse2D);
		UInputModifierNegate* NegY = NewObject<UInputModifierNegate>(Mapping);
		NegY->bX = false; NegY->bZ = false;
		M.Modifiers.Add(NegY);
	}
	Map(LookAction, EKeys::Gamepad_Right2D);

	Map(ZoomAction, EKeys::MouseWheelAxis);
	Map(JumpAction, EKeys::SpaceBar);
	Map(JumpAction, EKeys::Gamepad_FaceButton_Bottom);
	Map(UpDownAction, EKeys::SpaceBar);
	Map(UpDownAction, EKeys::E);
	Map(UpDownAction, EKeys::LeftControl, false, true);
	Map(UpDownAction, EKeys::Q, false, true);
	Map(FlyAction, EKeys::F);
	Map(FlyAction, EKeys::Gamepad_FaceButton_Top);
	Map(SprintAction, EKeys::LeftShift);
	Map(SprintAction, EKeys::Gamepad_LeftThumbstick);
	Map(QuitAction, EKeys::Escape);
	Map(TimeAction, EKeys::T);
	Map(HomeAction, EKeys::H);
	Map(BoatAction, EKeys::B);
	Map(PlaneAction, EKeys::J);
	Map(SkyAction, EKeys::K);
	Map(RocketAction, EKeys::L);
	Map(InteractAction, EKeys::E);   // get in / out of the car (E is also "up" while flying)
	Map(InteractAction, EKeys::Gamepad_FaceButton_Left);
}

void APlanetCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();
	EnsureInput();
	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Sub->AddMappingContext(Mapping, 0);
		}
	}
}

void APlanetCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	EnsureInput();
	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &APlanetCharacter::Move);
		EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &APlanetCharacter::Look);
		EIC->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &APlanetCharacter::Zoom);
		EIC->BindAction(JumpAction, ETriggerEvent::Started, this, &APlanetCharacter::JumpPressed);
		EIC->BindAction(JumpAction, ETriggerEvent::Completed, this, &APlanetCharacter::JumpReleased);
		EIC->BindAction(UpDownAction, ETriggerEvent::Triggered, this, &APlanetCharacter::VerticalFly);
		EIC->BindAction(UpDownAction, ETriggerEvent::Completed, this, &APlanetCharacter::VerticalStopped);
		EIC->BindAction(FlyAction, ETriggerEvent::Started, this, &APlanetCharacter::ToggleFly);
		EIC->BindAction(SprintAction, ETriggerEvent::Started, this, &APlanetCharacter::SprintOn);
		EIC->BindAction(SprintAction, ETriggerEvent::Completed, this, &APlanetCharacter::SprintOff);
		EIC->BindAction(QuitAction, ETriggerEvent::Started, this, &APlanetCharacter::QuitGame);
		EIC->BindAction(TimeAction, ETriggerEvent::Started, this, &APlanetCharacter::TimeSkipOn);
		EIC->BindAction(TimeAction, ETriggerEvent::Completed, this, &APlanetCharacter::TimeSkipOff);
		EIC->BindAction(HomeAction, ETriggerEvent::Started, this, &APlanetCharacter::GoHome);
		EIC->BindAction(BoatAction, ETriggerEvent::Started, this, &APlanetCharacter::GoToBoat);
		EIC->BindAction(PlaneAction, ETriggerEvent::Started, this, &APlanetCharacter::GoToPlane);
		EIC->BindAction(SkyAction, ETriggerEvent::Started, this, &APlanetCharacter::GoToSkyDeck);
		EIC->BindAction(RocketAction, ETriggerEvent::Started, this, &APlanetCharacter::GoToRocketStation);
		EIC->BindAction(InteractAction, ETriggerEvent::Started, this, &APlanetCharacter::Interact);
		EIC->BindAction(MoveAction, ETriggerEvent::Completed, this, &APlanetCharacter::MoveStopped);
	}
}

void APlanetCharacter::Move(const FInputActionValue& Value)
{
	if (IsOnRocket()) return;
	const FVector2D In = Value.Get<FVector2D>();
	if (!LiveFollow.IsEmpty() && In.SizeSquared() > 0.04f) FollowLive(FString());   // taking over: stop following
	if (DrivenCar)
	{
		if (bMapOpen) { DrivenCar->SetDriveInput(0.f, 0.f); return; }   // WASD turns the globe then
		DrivenCar->SetDriveInput(In.Y, In.X);   // W/S throttle & brake, A/D steer
		return;
	}
	if (!Controller || Seat.IsValid() || Board.IsValid() || IsPanelOpen()) return;
	if (IsInspectingInHand()) return;   // standing still, turning the thing over in your hands

	const FVector GravDir = GetCharacterMovement()->GetGravityDirection();
	const FRotator Rel = APlanetPlayerController::GetGravityRelativeRotation(Controller->GetControlRotation(), GravDir);
	const FQuat Yaw = APlanetPlayerController::GetGravityWorldRotation(FRotator(0.f, Rel.Yaw, 0.f), GravDir).Quaternion();

	AddMovementInput(Yaw.GetForwardVector(), In.Y);
	AddMovementInput(Yaw.GetRightVector(), In.X);
}

void APlanetCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D In = Value.Get<FVector2D>();
	if (Board.IsValid() || IsPanelOpen()) return;   // the mouse is a pen / pointer then
	if (IsInspectingInHand())
	{
		// The mouse turns what you hold in front of your eyes (moving it up gives a negative Y here)
		InspectTurn(In.X * 2.2f, -In.Y * 2.2f);
		return;
	}
	if (bRotatingHeld)
	{
		// R + mouse turns what you are holding
		HoldRot = FQuat(FVector::UpVector, FMath::DegreesToRadians(In.X * 2.5f)) * FQuat(FVector::RightVector, FMath::DegreesToRadians(-In.Y * 2.5f)) * HoldRot;
		return;
	}
	if (!In.IsNearlyZero(0.01f)) LookIdleTime = 0.f;
	AddControllerYawInput(In.X);
	AddControllerPitchInput(In.Y);
}

void APlanetCharacter::Zoom(const FInputActionValue& Value)
{
	const float V = Value.Get<float>();
	if (bMapOpen) { MapZoom(V); return; }
	if (bClockPanel) return;
	if (IsPhotoMode())
	{
		PhotoFOV = FMath::Clamp(PhotoFOV * (V > 0.f ? 0.88f : 1.13f), 15.f, 100.f);
		return;
	}
	if (APlanetBoard* B = Board.Get())
	{
		B->WidthScale = FMath::Clamp(B->WidthScale * (V > 0.f ? 1.15f : 0.87f), 0.35f, 5.f);
		return;
	}
	if (bInspecting)
	{
		InspectZoomBy(V > 0.f ? 1.f : -1.f);
		return;
	}
	if (Held.IsValid())
	{
		HoldDist = FMath::Clamp(HoldDist + (V > 0.f ? 8.f : -8.f), -5.f, 110.f);
		return;
	}
	// Zooming all the way in switches to first person, zooming out of it goes back to third person
	if (bFirstPerson)
	{
		if (V < 0.f) SetFirstPerson(false);
		return;
	}
	if (V > 0.f && TargetArmLength <= 251.f)
	{
		SetFirstPerson(true);
		return;
	}
	TargetArmLength = FMath::Clamp(TargetArmLength * (V > 0.f ? 0.88f : 1.14f), 250.f, 8000.f);
	// (driving: zooming in past the chase camera also lands in the driver's seat view)
}

void APlanetCharacter::VerticalFly(const FInputActionValue& Value)
{
	VerticalInput = Value.Get<float>();
	if (IsOnRocket()) { VerticalInput = 0.f; return; }
	if (DrivenCar) { DrivenCar->SetLift(bMapOpen ? 0.f : VerticalInput); return; }   // plane / balloon / sub: Space up, Ctrl down
	if (!IsFlyingMode()) return;

	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	AddMovementInput(Up, VerticalInput);

	// Descending close to the ground: land and walk again
	if (VerticalInput < -0.1f)
	{
		FHitResult Hit;
		const FVector Start = GetActorLocation();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetLand), false, this);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - Up * 160.f, ECC_Visibility, Params))
		{
			SetFlying(false);
		}
	}
}

void APlanetCharacter::VerticalStopped(const FInputActionValue& Value)
{
	VerticalInput = 0.f;
	if (DrivenCar) DrivenCar->SetLift(0.f);
}

void APlanetCharacter::JumpPressed()
{
	if (IsOnRocket()) return;
	if (DrivenCar) { DrivenCar->SetHandbrake(true); return; }
	if (Board.IsValid() || IsPanelOpen()) return;
	if (Seat.IsValid()) { StandUp(); return; }
	if (IsFlyingMode()) return;
	// Space held = the jetpack lifts you until it is released. A short press on the ground stays a plain jump,
	// in the air it lifts at once, in the water it first leaps you out.
	JetHeldTime = 0.f;
	bJetGlide = false;
	if (bSwimming)
	{
		SetSwimming(false);
		LaunchCharacter(-GetCharacterMovement()->GetGravityDirection() * WaterLeapSpeed, false, true);
		JetDelay = 0.25f;
	}
	else if (GetCharacterMovement()->IsFalling()) JetDelay = 0.f;
	else
	{
		JetDelay = 0.3f;
		Jump();
	}
	bJetpackHold = true;
}

void APlanetCharacter::JumpReleased()
{
	if (DrivenCar) { DrivenCar->SetHandbrake(false); return; }
	StopJumping();
	// Releasing Space ends the climb; after a real jetpack climb the wings open for the way down
	if (bJetpackHold && JetHeldTime > JetDelay + 0.15f && GetCharacterMovement()->IsFalling()) bJetGlide = true;
	bJetpackHold = false;
}

void APlanetCharacter::ToggleFly()
{
	if (DrivenCar || Seat.IsValid() || Board.IsValid() || IsOnRocket()) return;
	bJetpackHold = false;
	SetFlying(!IsFlyingMode());
}

void APlanetCharacter::TimeSkipOn()
{
	if (UPlanetMovementComponent* M = GetPlanetMovement()) if (APlanetWorld* P = M->GetHomePlanet()) P->SetTimeFastForward(true);
}

void APlanetCharacter::TimeSkipOff()
{
	if (UPlanetMovementComponent* M = GetPlanetMovement()) if (APlanetWorld* P = M->GetHomePlanet()) P->SetTimeFastForward(false);
}

void APlanetCharacter::GoHome()
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!P || !P->HasHome() || bMapOpen || IsOnRocket()) return;

	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);
	const FVector Spot = P->GetHomeDoorstep();
	const FVector Up = (Spot - P->GetPlanetCenter()).GetSafeNormal();
	const FRotator Facing = FRotationMatrix::MakeFromXZ(P->GetHomeLocation() - Spot, Up).Rotator();
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Spot, Facing, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Facing, -Up);
	else if (Controller) Controller->SetControlRotation(Facing);
}

void APlanetCharacter::GoToBoat()
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	FVector Spot, Facing;
	if (!P || bMapOpen || IsOnRocket() || !P->GetDockSpot(Spot, Facing)) return;

	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);
	const FVector Up = (Spot - P->GetPlanetCenter()).GetSafeNormal();
	// If the boat has been taken out, face wherever it is now
	if (const APlanetBoat* Boat = P->GetBoat())
	{
		const FVector ToBoat = FVector::VectorPlaneProject(Boat->GetActorLocation() - Spot, Up);
		if (ToBoat.Size() > 50.f) Facing = ToBoat;
	}
	const FRotator Rot = FRotationMatrix::MakeFromXZ(Facing, Up).Rotator();
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Spot, Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Rot, -Up);
	else if (Controller) Controller->SetControlRotation(Rot);
}

void APlanetCharacter::GoToPlane()
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	const APlanetPlane* Pl = P ? P->GetPlane() : nullptr;
	if (!Pl || bMapOpen || DrivenCar == Pl || IsOnRocket()) return;

	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);
	// Beside the cabin door (left side), on whatever is underneath
	const FVector Center = P->GetPlanetCenter();
	const FVector Near = Pl->GetActorLocation() - Pl->GetActorRightVector() * (APlanetPlane::HalfWidth + 150.f) + Pl->GetActorForwardVector() * 40.f;
	const FVector Up = (Near - Center).GetSafeNormal();
	const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FVector Spot = P->GetSurfacePoint(Up) + Up * (HalfH + 5.f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetGoToPlane), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Near + Up * 600.f, Near - Up * 3000.f, ECC_Visibility, Params)) Spot = Hit.ImpactPoint + Up * (HalfH + 5.f);
	const FVector Facing = FVector::VectorPlaneProject(Pl->GetActorLocation() - Spot, Up);
	const FRotator Rot = FRotationMatrix::MakeFromXZ(Facing.IsNearlyZero() ? Pl->GetActorForwardVector() : Facing, Up).Rotator();
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Spot, Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Rot, -Up);
	else if (Controller) Controller->SetControlRotation(Rot);
}

void APlanetCharacter::GoToSkyDeck()
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	const APlanetSkyDeck* Deck = P ? P->GetSkyDeck() : nullptr;
	if (!Deck || bMapOpen || Deck->IsLifting() || IsOnRocket()) return;

	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);
	FVector Facing;
	const FVector Feet = Deck->GetArrivalFeet(Facing);
	const FVector Up = (Feet - P->GetPlanetCenter()).GetSafeNormal();
	const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FRotator Rot = FRotationMatrix::MakeFromXZ(FVector::VectorPlaneProject(Facing, Up), Up).Rotator();
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Feet + Up * (HalfH + 5.f), Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Rot, -Up);
	else if (Controller) Controller->SetControlRotation(Rot);
}

void APlanetCharacter::GoToRocketStation()
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	if (P && !P->GetRocketStation()) P = M->GetHomePlanet();
	const APlanetRocketStation* St = P ? P->GetRocketStation() : nullptr;
	if (!St || bMapOpen || IsOnRocket()) return;

	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);
	FVector Facing;
	const FVector Feet = St->GetVisitorFeet(Facing);
	const FVector Up = (Feet - P->GetPlanetCenter()).GetSafeNormal();
	const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FRotator Rot = FRotationMatrix::MakeFromXZ(FVector::VectorPlaneProject(Facing, Up), Up).Rotator();
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Feet + Up * (HalfH + 5.f), Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Rot, -Up);
	else if (Controller) Controller->SetControlRotation(Rot);
}

void APlanetCharacter::BoardRocket(AActor* Rocket)
{
	if (!Rocket || IsOnRocket()) return;
	if (bMapOpen) ToggleMap();
	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);
	bJetting = false;
	bJetGlide = false;
	bClimbing = false;
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->StopMovementImmediately();
	M->SetMovementMode(MOVE_None);
	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);
	AttachToActor(Rocket, FAttachmentTransformRules::KeepWorldTransform);
	SetActorRelativeLocation(FVector(0.f, 0.f, 930.f));   // in the cabin
	RocketRide = Rocket;
}

void APlanetCharacter::LeaveRocket(const FVector& Feet, const FVector& Facing)
{
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	RocketRide = nullptr;
	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = APlanetWorld::FindNearest(this, Feet);
	const FVector Up = P ? (Feet - P->GetPlanetCenter()).GetSafeNormal() : FVector::UpVector;
	const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FVector F = FVector::VectorPlaneProject(Facing, Up);
	if (F.IsNearlyZero()) F = FVector::VectorPlaneProject(FVector::ForwardVector, Up);
	const FRotator Rot = FRotationMatrix::MakeFromXZ(F, Up).Rotator();
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	SetActorLocationAndRotation(Feet + Up * (HalfH + 5.f), Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (M)
	{
		M->Velocity = FVector::ZeroVector;
		M->SetGravityDirection(-Up);
		M->SetMovementMode(MOVE_Falling);
		M->UpdatePlanetGravity();
	}
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller))
	{
		PPC->SetViewTargetWithBlend(this, 1.f, VTBlend_Cubic);
		PPC->SnapView(Rot, -Up);
	}
	else if (Controller) Controller->SetControlRotation(Rot);
}

void APlanetCharacter::SprintOn()  { bSprinting = true;  ApplySpeeds(); if (DrivenCar) DrivenCar->SetBoost(true); }
void APlanetCharacter::SprintOff() { bSprinting = false; ApplySpeeds(); if (DrivenCar) DrivenCar->SetBoost(false); }

// ------------------------------------------------------------------------------------------
// Car
// ------------------------------------------------------------------------------------------

APlanetVehicle* APlanetCharacter::FindNearbyVehicle() const
{
	const UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetHomePlanet() : nullptr;
	if (!P) return nullptr;
	APlanetVehicle* Best = nullptr;
	float BestDist = BIG_NUMBER;
	for (APlanetVehicle* V : P->GetVehicles())
	{
		if (V->GetDriver()) continue;
		const float Dist = FVector::Dist(V->GetActorLocation(), GetActorLocation());
		if (Dist < V->GetEnterRadius() && Dist < BestDist) { Best = V; BestDist = Dist; }
	}
	return Best;
}

APlanetVehicle* APlanetCharacter::GetEnterableVehicle() const
{
	return (!DrivenCar && !IsFlyingMode()) ? FindNearbyVehicle() : nullptr;
}

void APlanetCharacter::Interact()
{
	if (IsOnRocket()) return;
	if (Board.IsValid()) { StopWriting(); return; }
	if (bClockPanel) { ToggleClockPanel(); return; }
	if (Seat.IsValid())
	{
		// Seated: use what is in reach (turn on the TV, write at the desk); with nothing there, stand up (space always does)
		APlanetInteractable* F = Focus.Get();
		if (F && !F->GetUsePrompt(this).IsEmpty()) F->Use(this);
		else StandUp();
		return;
	}
	if (DrivenCar) { ExitCar(); return; }
	if (APlanetProp* H = Held.Get())
	{
		// Use what is in your hands (eat the apple, drink, read, press the remote)
		if (!H->GetUsePrompt(this).IsEmpty())
		{
			if (H->CanCarry() && FString(H->GetUsePrompt(this)) == TEXT("吃掉")) Release(false);
			H->Use(this);
		}
		return;
	}
	if (APlanetInteractable* F = Focus.Get())
	{
		if (!F->GetUsePrompt(this).IsEmpty())
		{
			F->Use(this);
			return;
		}
	}
	if (!IsFlyingMode())
	{
		if (APlanetVehicle* Car = FindNearbyVehicle()) EnterCar(Car);
	}
}

void APlanetCharacter::MoveStopped(const FInputActionValue& Value)
{
	if (DrivenCar) DrivenCar->SetDriveInput(0.f, 0.f);
}

void APlanetCharacter::EnterCar(APlanetVehicle* Car)
{
	if (Car && !DrivenCar && Car->HasDoors()) PlanetAudio::Play(this, TEXT("DoorClose"), Car->GetActorLocation(), 0.45f, 1.25f, 2000.f);
	LeaveInteractions();
	DrivenCar = Car;
	bSwimming = false;
	Car->SetDriver(this);
	Car->SetBoost(bSprinting);
	bJetpackHold = false;

	UCharacterMovementComponent* M = GetCharacterMovement();
	M->StopMovementImmediately();
	M->DisableMovement();
	SetActorEnableCollision(false);
	VisualRoot->SetVisibility(Car->ShowsDriver(), true);
	AttachToComponent(Car->GetSeatParent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	SetActorRelativeLocation(Car->GetSeatOffset());
	SetActorRelativeRotation(FRotator::ZeroRotator);

	// First person stays first person: the driver's view. Otherwise the chase camera pulls back.
	if (bFirstPerson)
	{
		ArmLengthBeforeDriving = ArmBeforeFirstPerson;
		ArmBeforeFirstPerson = FMath::Max(ArmBeforeFirstPerson, Car->GetChaseDistance());
		bFPEyeValid = false;
	}
	else
	{
		ArmLengthBeforeDriving = TargetArmLength;
		TargetArmLength = FMath::Max(TargetArmLength, Car->GetChaseDistance());
	}
	LastCarForward = FVector::ZeroVector;
	if (Controller)
	{
		// Look along the car
		const FVector Up = Car->GetActorUpVector();
		Controller->SetControlRotation(FRotationMatrix::MakeFromXZ(Car->GetActorForwardVector() - Up * 0.25f, Up).Rotator());
	}
}

void APlanetCharacter::ExitCar()
{
	if (DrivenCar && DrivenCar->HasDoors()) PlanetAudio::Play(this, TEXT("DoorOpen"), DrivenCar->GetActorLocation(), 0.4f, 1.25f, 2000.f);
	APlanetVehicle* Car = DrivenCar;
	if (!Car) return;
	UCapsuleComponent* Cap = GetCapsuleComponent();
	const FVector Spot = Car->FindExitSpot(Cap->GetScaledCapsuleRadius(), Cap->GetScaledCapsuleHalfHeight());
	const FVector CarForward = Car->GetActorForwardVector();
	Car->SetDriver(nullptr);
	DrivenCar = nullptr;

	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	UPlanetMovementComponent* M = GetPlanetMovement();
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	const FVector Up = P ? (Spot - P->GetPlanetCenter()).GetSafeNormal() : Car->GetActorUpVector();
	SetActorEnableCollision(true);
	VisualRoot->SetVisibility(true, true);
	if (M)
	{
		M->SetGravityDirection(-Up);
		M->Velocity = FVector::ZeroVector;
		M->SetMovementMode(MOVE_Falling);
	}
	SetActorLocationAndRotation(Spot, FRotationMatrix::MakeFromXZ(FVector::VectorPlaneProject(CarForward, Up), Up).Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
	if (bFirstPerson) { ArmBeforeFirstPerson = ArmLengthBeforeDriving; bFPEyeValid = false; }
	else TargetArmLength = ArmLengthBeforeDriving;
	ApplySpeeds();
}

void APlanetCharacter::QuitGame()
{
	// Esc first backs out of whatever you are doing
	if (IsGodOpen()) { CloseGod(); return; }
	if (IsSettingsOpen()) { CloseSettings(); return; }
	if (IsPlanetsOpen()) { ClosePlanets(); return; }
	if (bMapOpen) { ToggleMap(); return; }
	if (bClockPanel) { ToggleClockPanel(); return; }
	if (Board.IsValid()) { StopWriting(); return; }
	if (Activity != EPlanetActivity::None) { StopActivity(); return; }
	if (Seat.IsValid()) { StandUp(); return; }
	if (bInspecting) { StopInspect(); return; }
	if (Held.IsValid()) { Release(false); return; }
	// In Play-In-Editor, Esc already stops the session; "quit" here would close the whole editor.
	// On a phone the "back" button never quits either (apps are closed by the system).
	if ((GetWorld() && GetWorld()->WorldType == EWorldType::PIE) || PLATFORM_IOS || PLATFORM_ANDROID)
	{
		return;
	}
	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false);
	}
}

void APlanetCharacter::ExitGame()
{
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: quitting (退出游戏)"));
	// Everything is saved as it changes; a memo being written is saved when it is put away
	if (Board.IsValid()) StopWriting();
	if (IsGodOpen()) CloseGod();
	if (IsSettingsOpen()) CloseSettings();
	if (IsPlanetsOpen()) ClosePlanets();
	// In Play-In-Editor "quit" would close the whole editor: the editor's own Stop button ends the session
	if (GetWorld() && GetWorld()->WorldType == EWorldType::PIE) return;
	if (PlanetExit::LeaveNow()) return;   // phones: straight back to the home screen (PlanetExit.cpp)
#if PLATFORM_ANDROID
	FPlatformMisc::RequestExit(false, TEXT("TinyPlanet 退出游戏"));
#else
	UKismetSystemLibrary::QuitGame(this, Cast<APlayerController>(Controller), EQuitPreference::Quit, false);
#endif
}

// ---- The way in: the camera starts far out in space, looking down at the whole little planet, and spirals in to you ----

namespace PlanetIntroDetail
{
	constexpr float Seconds = 3.2f;
	constexpr float FarRadii = 3.4f;     // how far out it starts, in planet radii
	constexpr float StartPitch = -58.f;  // looking down onto the globe
	constexpr float Swirl = 150.f;       // degrees it turns round you on the way down
}

void APlanetCharacter::TickIntro(float DeltaSeconds)
{
	using namespace PlanetIntroDetail;
	if (IntroT >= 1.f) return;
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (IntroT < 0.f)
	{
		// once, when this person's planet is there: not under the login screen, not in a survey world
		if (!PC || !PlanetUser::IsLoggedIn() || IsLoginOpen() || !GetWorld() || !GetWorld()->IsGameWorld()) return;
		if (FParse::Param(FCommandLine::Get(), TEXT("NoIntro")) || bFirstPerson) { IntroT = 1.f; return; }
		IntroT = 0.f;
		IntroRel = APlanetPlayerController::GetGravityRelativeRotation(PC->GetControlRotation(), GetCharacterMovement()->GetGravityDirection());
		CameraBoom->bDoCollisionTest = false;
		CameraBoom->bEnableCameraLag = false;
		// (no step this frame: the first one after a load is often a long one)
	}
	else if (IntroT < 1.f)
	{
		IntroT = IntroHoldAt >= 0.f ? IntroHoldAt : FMath::Min(1.f, IntroT + FMath::Min(DeltaSeconds, 1.f / 15.f) / Seconds);
		if (IntroT >= 1.f) { EndIntro(); return; }
	}

	if (PC && (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) || PC->WasInputKeyJustPressed(EKeys::SpaceBar) || PC->WasInputKeyJustPressed(EKeys::Escape)))
	{
		SkipIntro();
		return;
	}
	const APlanetWorld* PW = GetPlanetMovement() ? GetPlanetMovement()->GetPlanet() : nullptr;
	const float Far = (PW ? PW->GetRadius() : 15000.f) * FarRadii;
	const float Near = FMath::Max(TargetArmLength, 250.f);
	// it lingers out in space, falls, and lands softly (in log space, so every halving of the distance takes about as long)
	const float Out = FMath::InterpEaseInOut(0.f, 1.f, IntroT, 2.2f);
	CameraBoom->TargetArmLength = FMath::Exp(FMath::Lerp(FMath::Loge(Far), FMath::Loge(Near), Out));
	// it keeps looking down until well on the way, then levels out behind you
	const float Level = FMath::SmoothStep(0.45f, 1.f, IntroT);
	FRotator Rel = IntroRel;
	Rel.Pitch = FMath::Lerp(StartPitch, IntroRel.Pitch, Level);
	Rel.Yaw = IntroRel.Yaw + Swirl * (1.f - Out);
	Rel.Roll = 0.f;
	if (PC) PC->SetControlRotation(APlanetPlayerController::GetGravityWorldRotation(Rel, GetCharacterMovement()->GetGravityDirection()));
}

void APlanetCharacter::SkipIntro()
{
	if (!IsIntroPlaying()) return;
	EndIntro();   // from wherever the camera is, the usual zoom glides it in
}

void APlanetCharacter::EndIntro()
{
	IntroT = 1.f;
	if (CameraBoom && !bFirstPerson)
	{
		CameraBoom->bDoCollisionTest = true;
		CameraBoom->bEnableCameraLag = true;
	}
}

void APlanetCharacter::SetFlying(bool bFly)
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	if (bFly)
	{
		bSwimming = false;
		M->SetMovementMode(MOVE_Flying);
		// small hop so take-off from the ground feels good
		M->Velocity += -M->GetGravityDirection() * 400.f;
	}
	else
	{
		bSwimming = false;
		M->SetMovementMode(MOVE_Falling);
	}
	ApplySpeeds();
}

void APlanetCharacter::ApplySpeeds()
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	// Load slows walking, running, swimming, flying and jumping; no sprinting with a heavy thing in your arms
	const float K = GetLoadSpeedFactor();
	const bool bRun = bSprinting && GetHeldMass() <= PlanetActions::NoSprintMass;
	M->MaxWalkSpeed = (bRun ? SprintSpeed : WalkSpeed) * K;
	M->MaxFlySpeed = (bSwimming ? (bRun ? SwimSprintSpeed : SwimSpeed) : (bRun ? FlyBoostSpeed : FlySpeed)) * K;
	M->JumpZVelocity = 800.f * FMath::Lerp(1.f, K, 0.7f);
	M->MaxAcceleration = bSwimming ? 900.f : (IsFlyingMode() && bSprinting) ? 9000.f : 4000.f;
	M->BrakingDecelerationFlying = bSwimming ? 500.f : 4000.f;
}

void APlanetCharacter::TickJetpack(float DeltaSeconds)
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	bJetting = false;
	if (!bJetpackHold) return;
	JetHeldTime += DeltaSeconds;
	if (DrivenCar || Seat.IsValid() || Board.IsValid() || IsFlyingMode() || bSwimming || JetHeldTime < JetDelay) return;
	const FVector Up = -M->GetGravityDirection();
	if (M->IsMovingOnGround())
	{
		// Still holding after landing (or the jump was blocked): lift off again
		M->Velocity += Up * 350.f;
		M->SetMovementMode(MOVE_Falling);
	}
	if (!M->IsFalling()) return;
	// Climb at a steady speed (gravity is off while lifting), fading out high above the ground
	const float Target = JetClimbSpeed * (1.f - FMath::SmoothStep(JetCeilingM * 0.7f, JetCeilingM, GetAltitudeMeters()));
	const float Vv = FVector::DotProduct(M->Velocity, Up);
	const float NewV = Vv < Target ? FMath::Min(Vv + 2600.f * DeltaSeconds, Target) : FMath::Max(Vv - 1700.f * DeltaSeconds, Target);
	M->Velocity += Up * (NewV - Vv);
	bJetting = true;
}

void APlanetCharacter::TickClimb(float DeltaSeconds)
{
	UPlanetMovementComponent* M = GetPlanetMovement();
	const bool bWas = bClimbing;
	bClimbing = false;
	const APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	if (!P || DrivenCar || Seat.IsValid() || Board.IsValid() || IsFlyingMode() || bJetting || (Held.IsValid() && GetHeldMass() > PlanetActions::NoSprintMass)) return;
	if (!M->IsMovingOnGround() && !M->IsFalling() && !bSwimming) return;
	const FVector Up = -M->GetGravityDirection();
	const FVector Want = FVector::VectorPlaneProject(M->GetCurrentAcceleration(), Up).GetSafeNormal();
	if (Want.IsNearlyZero()) return;

	// Is there ground too steep to walk on right in front, in the direction you are pushing?
	// Either the capsule just bumped into it, or a short probe ahead finds it.
	const float MaxNUp = M->GetWalkableFloorZ();   // exactly where walking gives up
	auto Climbable = [&](const UPrimitiveComponent* Comp, const FVector& Nrm)
	{
		if (!P->IsTerrain(Comp)) return false;                                  // rock faces only, not the walls of the villa
		const float NUp = FVector::DotProduct(Nrm, Up);
		if (NUp >= MaxNUp || NUp < -0.5f) return false;                          // walkable, or an overhang
		return FVector::DotProduct(FVector::VectorPlaneProject(Nrm, Up).GetSafeNormal(), Want) < -0.35f;   // facing it
	};
	FVector WallNormal = FVector::ZeroVector;
	if (GetWorld()->GetTimeSeconds() - LastBumpTime < 0.2 && Climbable(LastBumpComp.Get(), LastBumpNormal)) WallNormal = LastBumpNormal;
	else
	{
		const UCapsuleComponent* Cap = GetCapsuleComponent();
		const float R = Cap->GetScaledCapsuleRadius(), HH = Cap->GetScaledCapsuleHalfHeight();
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetClimb), false, this);
		const FVector Start = GetActorLocation() + Up * 10.f;
		const bool bHit = GetWorld()->SweepSingleByChannel(Hit, Start, Start + Want * 45.f, GetActorQuat(), ECC_Pawn, FCollisionShape::MakeCapsule(R * 0.9f, HH * 0.85f), Q);
		if (bHit && !Hit.bStartPenetrating && Climbable(Hit.GetComponent(), Hit.ImpactNormal)) WallNormal = Hit.ImpactNormal;
	}
	if (WallNormal.IsZero())
	{
		// Over the top: a little hop forward onto the ledge
		if (bWas && M->IsFalling()) M->Velocity = Up * 380.f + Want * 260.f;
		return;
	}
	const FVector WallOut = FVector::VectorPlaneProject(WallNormal, Up).GetSafeNormal();

	// Climb: straight up the face, pressed lightly against it, a little faster when sprinting
	if (bSwimming) SetSwimming(false);
	if (!M->IsFalling()) M->SetMovementMode(MOVE_Falling);
	const float Speed = ClimbSpeed * (bSprinting ? 1.5f : 1.f) * GetLoadSpeedFactor();
	M->Velocity = Up * Speed - WallOut * 60.f;
	ClimbPhase += DeltaSeconds * Speed / 30.f;
	bClimbing = true;
	if (!bWas) bJetGlide = false;
}

bool APlanetCharacter::IsFlyingMode() const
{
	return GetCharacterMovement() && GetCharacterMovement()->MovementMode == MOVE_Flying && !bSwimming;
}

void APlanetCharacter::NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp, bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit)
{
	Super::NotifyHit(MyComp, Other, OtherComp, bSelfMoved, HitLocation, HitNormal, NormalImpulse, Hit);
	if (!bSelfMoved || !OtherComp) return;
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	if (FVector::DotProduct(Hit.ImpactNormal, Up) > 0.75f) return;   // the floor
	LastBumpComp = OtherComp;
	LastBumpNormal = Hit.ImpactNormal;
	LastBumpTime = GetWorld()->GetTimeSeconds();
}

void APlanetCharacter::Landed(const FHitResult& Hit)
{
	// the fall speed is still in the velocity here
	const float Fall = -FVector::DotProduct(GetCharacterMovement()->Velocity, -GetCharacterMovement()->GetGravityDirection());
	Super::Landed(Hit);
	bJetGlide = false;
	if (AudioStartDelay <= 0.f && Fall > 250.f)
	{
		const FVector Feet = GetActorLocation() + GetCharacterMovement()->GetGravityDirection() * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		PlanetAudio::Play(this, Fall > 1100.f ? TEXT("LandHard") : TEXT("Land"), Feet, FMath::Clamp(Fall / 1200.f, 0.35f, 1.f), FMath::FRandRange(0.95f, 1.05f), 2000.f);
	}
	// landing in shallow water (too shallow to swim) still throws up a splash
	const UPlanetMovementComponent* PM = GetPlanetMovement();
	if (const APlanetWorld* P = PM ? PM->GetPlanet() : nullptr; P && Fall > 200.f)
	{
		const FVector Feet = GetActorLocation() + GetCharacterMovement()->GetGravityDirection() * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (P->GetGroundHeight(Feet) < -20.f && (Feet - P->GetPlanetCenter()).Size() < P->GetRadius())
		{
			SpawnSplash(Feet, FMath::Clamp(Fall / 1000.f, 0.2f, 1.f));
			PlanetAudio::Play(this, TEXT("SplashSmall"), Feet, FMath::Clamp(0.4f + Fall / 1500.f, 0.4f, 0.9f), 1.f, 2500.f);
		}
	}
}

float APlanetCharacter::GetAltitudeMeters() const
{
	if (const UPlanetMovementComponent* M = GetPlanetMovement())
	{
		if (const APlanetWorld* P = M->GetPlanet())
		{
			const FVector D = (GetActorLocation() - P->GetPlanetCenter());
			const float Ground = (P->GetSurfacePoint(D) - P->GetPlanetCenter()).Size();
			return (D.Size() - Ground - GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) / 100.f;
		}
	}
	return 0.f;
}

// ------------------------------------------------------------------------------------------
// Procedural animation & camera
// ------------------------------------------------------------------------------------------

void APlanetCharacter::Tick(float DeltaSeconds)
{
	if (bLiveRemote)
	{
		TickLiveRemote(DeltaSeconds);
		return;
	}
	Super::Tick(DeltaSeconds);
	ApiTick(DeltaSeconds);
	if (IsOnRocket())
	{
		// Strapped in: the rocket flies and its camera shows it; only the messages keep counting down
		if (ToastTime > 0.f) ToastTime -= DeltaSeconds;
		TickLive(DeltaSeconds);           // the others still see the rocket go
		TickAudio(DeltaSeconds, false);   // (fades the ambience out)
		// ...and the wish box still opens
		TickGod();
		const APlayerController* RocketPC = Cast<APlayerController>(Controller);
		if (!IsGodOpen() && RocketPC && RocketPC->WasInputKeyJustPressed(EKeys::Y)) OpenGod();
		return;
	}
	TickInteraction(DeltaSeconds);
	TickDaily(DeltaSeconds);
	TickWaypoints(DeltaSeconds);
	UpdateSwimming(DeltaSeconds);

	UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector Up = -M->GetGravityDirection();
	const FVector Vel = M->Velocity;
	const FVector Horizontal = FVector::VectorPlaneProject(Vel, Up);
	const float GroundSpeed = Horizontal.Size();
	const bool bFlying = IsFlyingMode();
	TickJetpack(DeltaSeconds);
	TickClimb(DeltaSeconds);
	// The wings open on the way down after a jetpack climb (Ctrl / Q folds them to drop faster)
	if (bJetGlide && (bSwimming || bFlying || DrivenCar || Seat.IsValid() || M->IsMovingOnGround() || VerticalInput < -0.1f)) bJetGlide = false;
	const bool bGliding = bJetGlide && M->IsFalling() && !bJetting && !bClimbing && FVector::DotProduct(M->Velocity, -M->GetGravityDirection()) < 0.f;
	GlideBlend = FMath::FInterpTo(GlideBlend, bGliding ? 1.f : 0.f, DeltaSeconds, bGliding ? 5.f : 3.f);
	// (银月星 pulls about a third as hard: the same jump goes three times as high)
	const float PlanetPull = GetPlanetMovement() && GetPlanetMovement()->GetPlanet() ? GetPlanetMovement()->GetPlanet()->GetGravityFactor() : 1.f;
	M->GravityScale = (bJetting || bClimbing) ? 0.f : FMath::Lerp(1.7f, 0.18f, GlideBlend) * PlanetPull;
	if (bGliding)
	{
		const FVector GlideUp = -M->GetGravityDirection();
		FVector GlideVelocity = M->Velocity;
		FVector GlideForward = FVector::VectorPlaneProject(GetActorForwardVector(), GlideUp).GetSafeNormal();
		FVector GlideHorizontal = FVector::VectorPlaneProject(GlideVelocity, GlideUp) + GlideForward * 520.f * DeltaSeconds;
		GlideHorizontal = GlideHorizontal.GetClampedToMaxSize(1250.f);
		const float VerticalSpeed = FVector::DotProduct(GlideVelocity, GlideUp);
		M->Velocity = GlideHorizontal + GlideUp * FMath::Max(VerticalSpeed, -260.f);
	}
	UpdateGlideWings(DeltaSeconds, bGliding);
	const bool bAir = bFlying || M->IsFalling();

	// Leg / arm swing
	const float SpeedAlpha = FMath::Clamp(GroundSpeed / WalkSpeed, 0.f, 1.6f);
	if (!bAir)
	{
		WalkPhase += DeltaSeconds * GroundSpeed / 55.f;
		Swing = FMath::FInterpTo(Swing, FMath::Sin(WalkPhase) * 38.f * FMath::Min(SpeedAlpha, 1.2f), DeltaSeconds, 20.f);
	}
	else
	{
		Swing = FMath::FInterpTo(Swing, 0.f, DeltaSeconds, 6.f);
	}

	const float Tuck = bAir ? (bFlying ? -25.f : -12.f) : 0.f;
	const float LegKick = bFlying ? FMath::Sin(GetGameTimeSinceCreation() * 3.f) * 4.f : 0.f;
	LegL->SetRelativeRotation(FMath::RInterpTo(LegL->GetRelativeRotation(), FRotator(Swing + Tuck + LegKick, 0, 0), DeltaSeconds, 15.f));
	LegR->SetRelativeRotation(FMath::RInterpTo(LegR->GetRelativeRotation(), FRotator(-Swing + Tuck - LegKick, 0, 0), DeltaSeconds, 15.f));
	const float ArmOut = bAir ? 25.f : 7.f;
	ArmL->SetRelativeRotation(FMath::RInterpTo(ArmL->GetRelativeRotation(), FRotator(-Swing * 0.8f, 0, -ArmOut), DeltaSeconds, 12.f));
	ArmR->SetRelativeRotation(FMath::RInterpTo(ArmR->GetRelativeRotation(), FRotator(Swing * 0.8f, 0, ArmOut), DeltaSeconds, 12.f));

	// Knees bend while a leg swings forward; elbows bend more when running; both tuck in the air
	const float Gait = FMath::Min(SpeedAlpha, 1.3f);
	const float KneeBaseAir = bAir ? (bFlying ? -45.f : -30.f) : 0.f;
	const float KneeLT = bAir ? KneeBaseAir : -FMath::Max(FMath::Cos(WalkPhase), 0.f) * 55.f * Gait - 4.f * Gait;
	const float KneeRT = bAir ? KneeBaseAir : -FMath::Max(-FMath::Cos(WalkPhase), 0.f) * 55.f * Gait - 4.f * Gait;
	KneeL->SetRelativeRotation(FMath::RInterpTo(KneeL->GetRelativeRotation(), FRotator(KneeLT, 0, 0), DeltaSeconds, 18.f));
	const FRotator AnkleT(bAir ? -22.f : 0.f, 0.f, 0.f);   // toes point a little while airborne
	AnkleL->SetRelativeRotation(FMath::RInterpTo(AnkleL->GetRelativeRotation(), AnkleT, DeltaSeconds, 10.f));
	AnkleR->SetRelativeRotation(FMath::RInterpTo(AnkleR->GetRelativeRotation(), AnkleT, DeltaSeconds, 10.f));
	KneeR->SetRelativeRotation(FMath::RInterpTo(KneeR->GetRelativeRotation(), FRotator(KneeRT, 0, 0), DeltaSeconds, 18.f));
	const float ElbowT = bAir ? 30.f : 10.f + 35.f * FMath::Clamp(SpeedAlpha - 0.3f, 0.f, 1.f);
	ElbowL->SetRelativeRotation(FMath::RInterpTo(ElbowL->GetRelativeRotation(), FRotator(ElbowT, 0, 0), DeltaSeconds, 10.f));
	ElbowR->SetRelativeRotation(FMath::RInterpTo(ElbowR->GetRelativeRotation(), FRotator(ElbowT, 0, 0), DeltaSeconds, 10.f));


	// Body bob and lean
	const float Bob = bAir ? FMath::Sin(GetGameTimeSinceCreation() * 2.f) * 3.f : FMath::Abs(FMath::Sin(WalkPhase)) * 4.f * FMath::Min(SpeedAlpha, 1.f);
	const float Breath = FMath::Sin(GetGameTimeSinceCreation() * 1.6f) * 1.2f;
	BodyPivot->SetRelativeLocation(FVector(0.f, 0.f, 92.f + Bob * 0.6f + Breath * 0.4f));
	// The head turns a little towards where the camera looks and nods with the steps
	if (Controller && !DrivenCar)
	{
		const FVector LookDir = FVector::VectorPlaneProject(Controller->GetControlRotation().Vector(), Up).GetSafeNormal();
		const FVector Fwd = GetActorForwardVector();
		const float LookYaw = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Fwd, LookDir), Up), FVector::DotProduct(Fwd, LookDir)));
		const float HeadYaw = FMath::Clamp(LookYaw, -45.f, 45.f) * (FMath::Abs(LookYaw) < 110.f ? 0.45f : 0.f);
		const float Nod = bAir ? -6.f : FMath::Sin(WalkPhase * 2.f) * 1.5f * FMath::Min(SpeedAlpha, 1.f);
		HeadPivot->SetRelativeRotation(FMath::RInterpTo(HeadPivot->GetRelativeRotation(), FRotator(Nod, HeadYaw, 0.f), DeltaSeconds, 5.f));
	}
	const float Lean = bFlying ? FMath::Clamp(GroundSpeed / FlySpeed, 0.f, 1.5f) * -18.f : SpeedAlpha * -6.f;
	BodyPivot->SetRelativeRotation(FMath::RInterpTo(BodyPivot->GetRelativeRotation(), FRotator(Lean, 0.f, 0.f), DeltaSeconds, 6.f));
	if (DrivenCar && DrivenCar->ShowsDriver()) PoseRiding(DeltaSeconds);

	// Climbing: hands reach up the rock in turn, feet push
	if (bClimbing)
	{
		const float Reach = FMath::Sin(ClimbPhase);
		ArmL->SetRelativeRotation(FRotator(150.f + Reach * 22.f, 0, -12.f));
		ArmR->SetRelativeRotation(FRotator(150.f - Reach * 22.f, 0, 12.f));
		ElbowL->SetRelativeRotation(FRotator(25.f - Reach * 20.f, 0, 0));
		ElbowR->SetRelativeRotation(FRotator(25.f + Reach * 20.f, 0, 0));
		LegL->SetRelativeRotation(FRotator(35.f - Reach * 25.f, 0, 0));
		LegR->SetRelativeRotation(FRotator(35.f + Reach * 25.f, 0, 0));
		KneeL->SetRelativeRotation(FRotator(-60.f + Reach * 25.f, 0, 0));
		KneeR->SetRelativeRotation(FRotator(-60.f - Reach * 25.f, 0, 0));
	}

	if (bSwimming) PoseSwimming(DeltaSeconds, GroundSpeed);
	if (Held.IsValid() && !bSwimming) PoseCarry();
	if (Seat.IsValid()) PoseSeated(DeltaSeconds);
	PoseDaily(DeltaSeconds);
	PoseEmote(DeltaSeconds, GroundSpeed, bAir);

	// Jetpack flames
	const bool bThrust = (bFlying || bJetting || (M->IsFalling() && Vel.Dot(Up) > 200.f)) && !bGliding && !bClimbing;
	for (UStaticMeshComponent* F : Flames)
	{
		F->SetVisibility(bThrust);
		if (bThrust)
		{
			const float Flicker = 0.85f + 0.3f * FMath::FRand();
			const float Len = (bSprinting && bFlying ? 0.7f : bJetting ? 0.55f : 0.35f) * Flicker;
			F->SetRelativeScale3D(FVector(0.08f, 0.08f, Len));
			F->SetRelativeLocation(FVector(-22.f, F->GetRelativeLocation().Y, 4.f - Len * 50.f));
		}
	}

	TickAudio(DeltaSeconds, bGliding);

	// Driving: the chase camera turns with the car
	if (DrivenCar && Controller)
	{
		const FVector CUp = DrivenCar->GetActorUpVector();
		const FVector CF = DrivenCar->GetActorForwardVector();
		if (!LastCarForward.IsZero())
		{
			const FVector A = FVector::VectorPlaneProject(LastCarForward, CUp).GetSafeNormal();
			const FVector B = FVector::VectorPlaneProject(CF, CUp).GetSafeNormal();
			const float Turn = FMath::RadiansToDegrees(FMath::Atan2((A ^ B) | CUp, A | B));
			const FVector Grav = M->GetGravityDirection();
			FRotator Rel = APlanetPlayerController::GetGravityRelativeRotation(Controller->GetControlRotation(), Grav);
			Rel.Yaw += Turn;
			// Flying high over such a small planet a level camera sees only sky: tilt it down with the altitude
			// (towards the horizon below) while the mouse is left alone
			LookIdleTime += DeltaSeconds;
			if (DrivenCar->TiltsCameraWithAltitude() && LookIdleTime > 1.5f)
			{
				const APlanetWorld* PW = GetPlanetMovement() ? GetPlanetMovement()->GetPlanet() : nullptr;
				const float R = PW ? PW->GetRadius() : 15000.f;
				const float Alt = DrivenCar->IsAirborne() ? FMath::Max(DrivenCar->GetAltitudeMeters() * 100.f, 0.f) : 0.f;
				const float Dip = FMath::RadiansToDegrees(FMath::Acos(R / (R + Alt + 300.f)));
				// From the cockpit just a little (the nose and the horizon ahead); the chase camera looks down onto the globe
				const float Target = bFirstPerson ? -(6.f + Dip * 0.6f) : -(8.f + Dip * 0.75f);
				Rel.Pitch = FMath::FInterpTo(Rel.Pitch, Target, DeltaSeconds, 1.2f);
			}
			Controller->SetControlRotation(APlanetPlayerController::GetGravityWorldRotation(Rel, Grav));
		}
		LastCarForward = CF;
	}

	// Camera zoom & speed FOV
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArmLength, DeltaSeconds, 6.f);
	const float TargetFOV = IsPhotoMode() ? PhotoFOV : bInspecting ? GetInspectFOV() : BaseFOV + (bSprinting && GroundSpeed > WalkSpeed * 1.1f ? 12.f : 0.f) + (DashTime > 0.f ? 16.f : 0.f);
	FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, IsPhotoMode() ? 10.f : bInspecting ? 8.f : DashTime > 0.f ? 14.f : 4.f));

	TickIntro(DeltaSeconds);
	TickFlinch(DeltaSeconds);
	UpdateFirstPersonCamera(DeltaSeconds);
	UpdateUnderwaterView();
	UpdateSkinnedBody();
}

