// Everyday activities on the number keys 1-8: phone calls, photos, coffee, laptop work, sweeping,
// sticky notes, checking the watch and stretching. Each one poses the arms and head procedurally
// (two-bone IK) and shows a prop built in code.

#include "PlanetDaily.h"
#include "PlanetUser.h"
#include "PlanetAudio.h"
#include "PlanetCharacter.h"
#include "PlanetWorld.h"
#include "PlanetInteract.h"
#include "PlanetMovementComponent.h"
#include "PlanetHomeKit.h"
#include "PlanetFont.h"
#include "HumanBody.h"
#include "LowPolyMeshBuilder.h"
#include "CanvasItem.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// ==========================================================================================
// Data
// ==========================================================================================

namespace PlanetDaily
{
	static const FDailyInfo Infos[Num] = {
		{ EPlanetActivity::Phone,   TEXT("打电话"),   TEXT("打电话"), TEXT("拿起手机给联系人打电话，再按一次挂断"),               FLinearColor(0.45f, 0.88f, 0.55f) },
		{ EPlanetActivity::Photo,   TEXT("拍照"),     TEXT("拍照"),   TEXT("举起手机取景，左键拍照，照片保存在 Saved/Photos"),    FLinearColor(1.0f, 0.75f, 0.4f) },
		{ EPlanetActivity::Coffee,  TEXT("喝咖啡"),   TEXT("喝咖啡"), TEXT("端一杯热咖啡，慢慢喝三口"),                         FLinearColor(0.85f, 0.62f, 0.42f) },
		{ EPlanetActivity::Laptop,  TEXT("电脑办公"), TEXT("办公"),   TEXT("打开笔记本电脑写周报、纪要和邮件（坐着时放在腿上）"), FLinearColor(0.45f, 0.72f, 1.0f) },
		{ EPlanetActivity::Sweep,   TEXT("扫地"),     TEXT("扫地"),   TEXT("拿扫帚打扫，扫起灰尘，还能把小东西扫开"),             FLinearColor(0.85f, 0.78f, 0.45f) },
		{ EPlanetActivity::Note,    TEXT("贴便签"),   TEXT("便签"),   TEXT("在对准的墙、桌面、窗户上贴一张便签并写字；对准便签再按 = 撕下"), FLinearColor(1.0f, 0.86f, 0.3f) },
		{ EPlanetActivity::Watch,   TEXT("看手表"),   TEXT("看表"),   TEXT("抬起手腕看时间、今天的日程和统计"),                   FLinearColor(0.6f, 0.9f, 1.0f) },
		{ EPlanetActivity::Stretch, TEXT("伸懒腰"),   TEXT("伸懒腰"), TEXT("举起双手伸个懒腰，左右活动一下"),                     FLinearColor(0.92f, 0.62f, 0.92f) },
	};

	const FDailyInfo& Get(int32 Index) { return Infos[FMath::Clamp(Index, 0, Num - 1)]; }

	int32 IndexOf(EPlanetActivity A)
	{
		for (int32 i = 0; i < Num; ++i) if (Infos[i].Activity == A) return i;
		return INDEX_NONE;
	}

	struct FContact { const TCHAR* Name; const TCHAR* Short; FLinearColor Color; TArray<const TCHAR*> Lines; };
	static const TArray<FContact>& Contacts()
	{
		static const TArray<FContact> C = {
			{ TEXT("妈妈"), TEXT("妈"), FLinearColor(0.95f, 0.55f, 0.5f), {
				TEXT("喂，吃饭了没有？"), TEXT(">吃了吃了，刚吃完。"), TEXT("最近降温了，记得多穿点。"),
				TEXT(">知道啦，周末回家看你。"), TEXT("好，给你做红烧肉。") } },
			{ TEXT("同事 · 小王"), TEXT("王"), FLinearColor(0.45f, 0.7f, 1.f), {
				TEXT("喂，方案初稿我发你邮箱了。"), TEXT(">好，我现在看一下。"), TEXT("下午三点评审，在会议室B。"),
				TEXT(">没问题，我把数据再核对一遍。"), TEXT("行，那下午见。") } },
			{ TEXT("客户 · 李总"), TEXT("李"), FLinearColor(0.75f, 0.6f, 1.f), {
				TEXT("合同条款我们这边看过了。"), TEXT(">好的李总，有需要调整的地方吗？"), TEXT("第五条付款周期能不能改成按季度？"),
				TEXT(">我跟财务确认一下，今天给您答复。"), TEXT("好，辛苦了。") } },
			{ TEXT("快递员"), TEXT("递"), FLinearColor(1.f, 0.75f, 0.35f), {
				TEXT("您好，您的快递到了，放门口可以吗？"), TEXT(">可以的，麻烦放门口。"), TEXT("好嘞，记得及时取。"), TEXT(">谢谢师傅！") } },
		};
		return C;
	}
	int32 NumContacts() { return Contacts().Num(); }
	const TCHAR* ContactName(int32 C) { return Contacts()[FMath::Clamp(C, 0, NumContacts() - 1)].Name; }
	const TCHAR* ContactShort(int32 C) { return Contacts()[FMath::Clamp(C, 0, NumContacts() - 1)].Short; }
	FLinearColor ContactColor(int32 C) { return Contacts()[FMath::Clamp(C, 0, NumContacts() - 1)].Color; }
	int32 NumLines(int32 C) { return Contacts()[FMath::Clamp(C, 0, NumContacts() - 1)].Lines.Num(); }
	const TCHAR* Line(int32 C, int32 I)
	{
		const TArray<const TCHAR*>& L = Contacts()[FMath::Clamp(C, 0, NumContacts() - 1)].Lines;
		return L.IsValidIndex(I) ? L[I] : TEXT("");
	}

	const TArray<FScheduleItem>& Schedule()
	{
		static const TArray<FScheduleItem> S = {
			{ 7 * 60 + 30, TEXT("起床 · 晨跑") }, { 9 * 60, TEXT("晨会") }, { 9 * 60 + 30, TEXT("写方案") },
			{ 12 * 60, TEXT("午饭") }, { 13 * 60 + 30, TEXT("午休") }, { 14 * 60, TEXT("方案评审") },
			{ 16 * 60, TEXT("回复邮件") }, { 18 * 60 + 30, TEXT("下班") }, { 19 * 60 + 30, TEXT("晚饭") },
			{ 21 * 60, TEXT("看书") }, { 23 * 60, TEXT("睡觉") },
		};
		return S;
	}

	static const TCHAR* const Docs[][2] = {
		{ TEXT("本周工作周报.docx"), TEXT("本周工作周报\n一、本周完成\n1. 完成别墅近景交互：搬东西、写字、开关灯。\n2. 修复界面中文不显示的问题。\n3. 加上世界时钟，可以切换全球城市的时间。\n二、下周计划\n1. 整理需求文档，准备方案评审。\n2. 优化夜间室内灯光。\n三、需要协调\n测试环境还需要一台机器。") },
		{ TEXT("会议纪要.docx"), TEXT("方案评审会议纪要\n时间：今天 14:00\n参会：小王、李总、我\n结论：\n1. 交互方案通过，下周开始开发。\n2. 付款周期改为按季度结算。\n待办：\n我：周五前提交详细设计。\n小王：准备测试用例。") },
		{ TEXT("邮件 - 回复李总"), TEXT("李总您好：\n合同第五条已经按您的意见改为按季度付款，修改后的版本放在附件里，请您过目。\n如果没有其他问题，我们这周就安排签字。\n祝好！") },
	};
	int32 NumDocs() { return UE_ARRAY_COUNT(Docs); }
	const TCHAR* DocTitle(int32 D) { return Docs[FMath::Clamp(D, 0, NumDocs() - 1)][0]; }
	const TCHAR* DocText(int32 D) { return Docs[FMath::Clamp(D, 0, NumDocs() - 1)][1]; }
}

namespace PlanetDailyDetail
{
	using namespace PlanetHomeDetail;
	constexpr int32 NumPuffs = 36;

	// Sticky note papers: linear colours for the render target, sRGB for the paper edge mesh
	static const FLinearColor NotePaper[4] = { FLinearColor(1.f, 0.77f, 0.16f), FLinearColor(1.f, 0.42f, 0.52f), FLinearColor(0.36f, 0.64f, 1.f), FLinearColor(0.46f, 0.83f, 0.3f) };
	static const FColor NoteEdge[4] = { FColor(235, 210, 100), FColor(235, 160, 175), FColor(150, 195, 235), FColor(165, 215, 135) };

	static float Bump(float T, float A, float B)
	{
		const float Ramp = FMath::Min(0.35f, (B - A) * 0.4f);
		return FMath::SmoothStep(A, A + Ramp, T) * (1.f - FMath::SmoothStep(B - Ramp, B, T));
	}

	// (visiting someone: their notes stay on their device; nothing of the visitor's shows there either)
	static FString BoardsDir() { return (PlanetUser::IsVisiting() ? PlanetUser::WorldDir() : PlanetUser::Dir()) / TEXT("Boards"); }
	static FString NotesFile() { return BoardsDir() / TEXT("StickyNotes.txt"); }
}
using namespace PlanetDailyDetail;

// ==========================================================================================
// Setup
// ==========================================================================================

void APlanetCharacter::BuildDaily()
{
	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glass.M_Glass"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* BoardMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Board.M_Board"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!VertexMat || !Glow || !Glass || !BoardMat || !Sphere) return;

	PropMID = UMaterialInstanceDynamic::Create(VertexMat, this);
	PropMID->SetScalarParameterValue(TEXT("SkyOcclusion"), 1.f);

	int32 MeshN = 0;
	auto Build = [&](TFunctionRef<void(FKit&, B&)> Fn)
	{
		FKit K;
		Fn(K, K.Body);
		return K.Body.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), *FString::Printf(TEXT("SM_Daily%d"), MeshN++)), VertexMat, false);
	};
	auto Comp = [&](UStaticMesh* PartMesh, UMaterialInterface* Mat, USceneComponent* Parent)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(PartMesh);
		C->SetMaterial(0, Mat);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetLightingChannels(true, true, false);
		if (Parent)
		{
			C->SetupAttachment(Parent);
		}
		else
		{
			C->SetUsingAbsoluteLocation(true);
			C->SetUsingAbsoluteRotation(true);
			C->SetUsingAbsoluteScale(true);
			C->SetupAttachment(GetRootComponent());
		}
		C->SetVisibility(false);
		C->RegisterComponent();
		return C;
	};

	// ---- Phone: origin at its centre, screen on +X, top towards +Z ----
	UStaticMesh* Phone = Build([&](FKit& K, B& M)
	{
		K.Box(M, FVector(-0.42f, -3.55f, -7.3f), FVector(0.42f, 3.55f, 7.3f), B::VC(28, 30, 34));
		K.Box(M, FVector(-0.36f, -3.65f, -7.2f), FVector(0.36f, 3.65f, 7.2f), B::VC(160, 166, 176));   // metal band
		K.Box(M, FVector(-0.36f, -3.45f, -7.4f), FVector(0.36f, 3.45f, 7.4f), B::VC(160, 166, 176));
		K.Box(M, FVector(-0.72f, 0.6f, 3.8f), FVector(-0.42f, 3.0f, 6.7f), B::VC(44, 46, 52));         // camera bump
		K.Box(M, FVector(-0.82f, 1.0f, 5.5f), FVector(-0.72f, 1.9f, 6.4f), B::VC(12, 12, 16));
		K.Box(M, FVector(-0.82f, 1.0f, 4.2f), FVector(-0.72f, 1.9f, 5.1f), B::VC(12, 12, 16));
		K.Box(M, FVector(-0.82f, 2.2f, 5.9f), FVector(-0.72f, 2.6f, 6.3f), B::VC(240, 230, 200));      // flash
		K.Box(M, FVector(-0.1f, 3.6f, 2.f), FVector(0.1f, 3.75f, 4.4f), B::VC(120, 124, 132));          // buttons
		K.Box(M, FVector(-0.1f, -3.75f, 1.5f), FVector(0.1f, -3.6f, 3.0f), B::VC(120, 124, 132));
	});
	UStaticMesh* PhoneGlass = Build([&](FKit& K, B& M)
	{
		K.Box(M, FVector(0.42f, -3.3f, -6.9f), FVector(0.47f, 3.3f, 6.9f), FLinearColor::White);
	});
	PhoneComp = Comp(Phone, PropMID, nullptr);
	PhoneScreenMID = UMaterialInstanceDynamic::Create(Glow, this);
	PhoneScreenMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.35f, 0.65f, 1.f));
	PhoneScreenMID->SetScalarParameterValue(TEXT("Intensity"), 1.5f);
	PhoneScreen = Comp(PhoneGlass, PhoneScreenMID, PhoneComp);

	// ---- Takeaway coffee cup: origin at the bottom, axis +Z ----
	UStaticMesh* Cup = Build([&](FKit& K, B& M)
	{
		M.AddFrustum(FVector::ZeroVector, 3.0f, 4.1f, 11.f, 18, B::VC(246, 243, 236), K.Rng, 0.f, true);
		M.AddFrustum(FVector(0.f, 0.f, 3.4f), 3.45f, 3.92f, 4.6f, 18, B::VC(176, 128, 82), K.Rng);
		M.AddFrustum(FVector(0.f, 0.f, 10.7f), 4.35f, 4.35f, 0.9f, 18, B::VC(58, 44, 38), K.Rng, 0.f, true);
		M.AddFrustum(FVector(0.f, 0.f, 11.6f), 3.95f, 3.45f, 1.0f, 18, B::VC(58, 44, 38), K.Rng);
		K.Box(M, FVector(2.2f, -0.55f, 12.55f), FVector(3.1f, 0.55f, 12.68f), B::VC(16, 12, 10));      // sip hole
		K.Box(M, FVector(3.5f, -1.2f, 4.6f), FVector(3.95f, 1.2f, 6.4f), B::VC(240, 236, 226));        // label on the sleeve
	});
	CupComp = Comp(Cup, PropMID, nullptr);

	// ---- Laptop: base origin at the bottom centre (-X towards the user), lid hinged at the back edge ----
	UStaticMesh* LaptopB = Build([&](FKit& K, B& M)
	{
		const FLinearColor Alu = B::VC(190, 194, 200), Well = B::VC(42, 44, 48), Key = B::VC(26, 27, 30);
		K.Box(M, FVector(-10.5f, -15.f, 0.f), FVector(10.5f, 15.f, 1.5f), Alu);
		K.Box(M, FVector(-2.8f, -12.6f, 1.45f), FVector(8.6f, 12.6f, 1.53f), Well);
		for (int32 r = 0; r < 5; ++r)
		{
			for (int32 c = 0; c < 13; ++c)
			{
				const float x = 7.f - r * 1.95f, y = -11.9f + c * 1.95f;
				K.Box(M, FVector(x - 0.78f, y - 0.78f, 1.53f), FVector(x + 0.78f, y + 0.78f, 1.7f), Key);
			}
		}
		K.Box(M, FVector(-2.5f, -5.5f, 1.53f), FVector(-1.f, 5.5f, 1.7f), Key);                          // space bar
		K.Box(M, FVector(-9.3f, -4.6f, 1.5f), FVector(-4.f, 4.6f, 1.53f), B::VC(172, 176, 182));         // touchpad
		K.Box(M, FVector(9.6f, -13.f, 1.5f), FVector(10.2f, 13.f, 1.56f), B::VC(150, 154, 160));         // hinge
	});
	UStaticMesh* LaptopL = Build([&](FKit& K, B& M)
	{
		K.Box(M, FVector(0.f, -15.f, 0.f), FVector(0.55f, 15.f, 21.f), B::VC(190, 194, 200));
		K.Box(M, FVector(-0.06f, -15.f, 0.f), FVector(0.f, 15.f, 21.f), B::VC(18, 18, 20));
		K.Box(M, FVector(0.55f, -2.f, 9.5f), FVector(0.6f, 2.f, 12.5f), B::VC(235, 235, 240));          // logo
	});
	LaptopBase = Comp(LaptopB, PropMID, nullptr);
	LaptopLid = Comp(LaptopL, PropMID, LaptopBase);
	LaptopLid->SetRelativeLocation(FVector(10.2f, 0.f, 1.5f));
	{
		FLowPolyMeshBuilder Q;
		Q.AddQuadUV(FVector(-0.1f, -13.8f, 19.8f), FVector(-0.1f, 13.8f, 19.8f), FVector(-0.1f, 13.8f, 1.6f), FVector(-0.1f, -13.8f, 1.6f),
			FVector2f(0.f, 0.f), FVector2f(1.f, 0.f), FVector2f(1.f, 1.f), FVector2f(0.f, 1.f), -FVector::ForwardVector, FLinearColor::White);
		LaptopRT = UKismetRenderingLibrary::CreateRenderTarget2D(this, 640, 420, RTF_RGBA8_SRGB, FLinearColor::White, false);
		UMaterialInstanceDynamic* ScreenMID = UMaterialInstanceDynamic::Create(BoardMat, this);
		ScreenMID->SetTextureParameterValue(TEXT("Tex"), LaptopRT);
		ScreenMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
		ScreenMID->SetScalarParameterValue(TEXT("EmissiveStrength"), 0.9f);
		ScreenMID->SetScalarParameterValue(TEXT("Roughness"), 0.25f);
		ScreenMID->SetScalarParameterValue(TEXT("Specular"), 0.4f);
		ScreenMID->SetScalarParameterValue(TEXT("SkyOcclusion"), 0.3f);
		LaptopScreen = Comp(Q.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("SM_LaptopScreen")), BoardMat, false), ScreenMID, LaptopLid);
		LaptopScreen->SetCastShadow(false);
	}

	// ---- Broom: origin at the bottom of the bristles, handle along +Z, head across Y ----
	UStaticMesh* Broom = Build([&](FKit& K, B& M)
	{
		for (int32 i = 0; i < 9; ++i)
		{
			const float y0 = -15.f + i * (30.f / 9.f);
			K.Box(M, FVector(-2.4f, y0, K.Rng.FRandRange(-0.4f, 0.f)), FVector(2.4f, y0 + 30.f / 9.f - 0.25f, 5.6f), B::VC(212, 178, 100) * K.Rng.FRandRange(0.88f, 1.05f));
		}
		K.Box(M, FVector(-3.f, -16.f, 5.4f), FVector(3.f, 16.f, 9.6f), B::VC(196, 58, 48));
		K.Box(M, FVector(-3.1f, -14.f, 6.8f), FVector(3.1f, 14.f, 7.4f), B::VC(240, 236, 226));
		M.AddFrustum(FVector(0.f, 0.f, 9.5f), 1.3f, 1.15f, 128.f, 10, B::VC(70, 112, 168), K.Rng);
		M.AddFrustum(FVector(0.f, 0.f, 137.f), 1.45f, 1.2f, 4.f, 10, B::VC(38, 38, 42), K.Rng, 0.f, true);
	});
	BroomComp = Comp(Broom, PropMID, nullptr);

	// ---- Steam and dust puffs ----
	Puffs.SetNum(NumPuffs);
	for (int32 i = 0; i < NumPuffs; ++i)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Glass, this);
		MID->SetScalarParameterValue(TEXT("Roughness"), 1.f);
		MID->SetScalarParameterValue(TEXT("Specular"), 0.f);
		MID->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		UStaticMeshComponent* C = Comp(Sphere, MID, nullptr);
		C->SetCastShadow(false);
		PuffComps.Add(C);
		PuffMIDs.Add(MID);
	}
}

// ==========================================================================================
// Per frame
// ==========================================================================================

bool APlanetCharacter::ActivityUsesHands() const
{
	return Activity == EPlanetActivity::Phone || Activity == EPlanetActivity::Coffee || Activity == EPlanetActivity::Laptop
		|| Activity == EPlanetActivity::Sweep || Activity == EPlanetActivity::Stretch || Activity == EPlanetActivity::Watch;
}

void APlanetCharacter::DailyMessage(const FString& Msg, const FLinearColor& Color)
{
	DailyMsg = Msg;
	DailyMsgColor = Color;
	DailyMsgTime = 3.f;
}

void APlanetCharacter::TickDaily(float DeltaSeconds)
{
	using namespace PlanetDaily;
	using PlanetDaily::Num; using PlanetDaily::Get;   // PlanetActions has these too (unity builds)
	for (int32 i = 0; i < Num; ++i)
	{
		DailyCD[i] = FMath::Max(0.f, DailyCD[i] - DeltaSeconds);
		DailyFlash[i] = FMath::Max(0.f, DailyFlash[i] - DeltaSeconds);
		DailyDenied[i] = FMath::Max(0.f, DailyDenied[i] - DeltaSeconds);
	}
	DailyMsgTime = FMath::Max(0.f, DailyMsgTime - DeltaSeconds);
	ShutterFlash = FMath::Max(0.f, ShutterFlash - DeltaSeconds * 3.5f);
	PhotoThumbTime = FMath::Max(0.f, PhotoThumbTime - DeltaSeconds);

	UCharacterMovementComponent* M = GetCharacterMovement();
	APlanetWorld* Planet = GetPlanetMovement() ? GetPlanetMovement()->GetHomePlanet() : nullptr;
	if (!bNotesLoaded && Planet) LoadStickyNotes();
	const float Speed = FVector::VectorPlaneProject(M->Velocity, -M->GetGravityDirection()).Size();
	if (M->IsMovingOnGround() && !Seat.IsValid()) WalkedCm += Speed * DeltaSeconds;

	APlayerController* PC = Cast<APlayerController>(Controller);
	if (PC && !Board.IsValid() && !IsPanelOpen())
	{
		// G flips the skill bar between the action page and the everyday-life page
		if (PC->WasInputKeyJustPressed(EKeys::G))
		{
			BarPage = 1 - BarPage;
			DailyMessage(BarPage == 0 ? TEXT("技能栏：动作（冲刺、拾取、背包、丢掉……）") : TEXT("技能栏：生活（打电话、拍照、喝咖啡……）"));
		}
		static const FKey Keys[Num] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight };
		static const FKey Pad[Num] = { EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight };
		for (int32 i = 0; i < Num; ++i)
		{
			if (PC->WasInputKeyJustPressed(Keys[i]) || PC->WasInputKeyJustPressed(Pad[i]))
			{
				// In the camera, 2 / the photo key still closes it whatever page is showing
				if (BarPage == 0 && !(IsPhotoMode() && i == 1)) UseAction(i);
				else UseDaily(i);
			}
		}
	}
	TickActions(DeltaSeconds);

	if (Activity != EPlanetActivity::None) ActivityTime += DeltaSeconds;
	ActivityBlend = FMath::FInterpConstantTo(ActivityBlend, Activity != EPlanetActivity::None ? 1.f : 0.f, DeltaSeconds, 3.5f);
	if (Activity == EPlanetActivity::None && ActivityBlend <= 0.f) PosedActivity = EPlanetActivity::None;

	switch (Activity)
	{
	case EPlanetActivity::Phone:
	{
		if (bCallConnected && !bCallEnded) CallSeconds += DeltaSeconds;
		CallLineTime += DeltaSeconds;
		if (!bCallConnected)
		{
			if (ActivityTime > 2.6f)
			{
				PlanetAudio::Play2D(this, TEXT("Click"), 0.4f, 0.9f);
				bCallConnected = true;
				CallLine = 0;
				CallLineTime = 0.f;
			}
		}
		else if (!bCallEnded)
		{
			const float Dur = 1.3f + 0.13f * FCString::Strlen(Line(CallContact, CallLine));
			if (CallLineTime > Dur)
			{
				++CallLine;
				CallLineTime = 0.f;
				if (CallLine >= NumLines(CallContact))
				{
					bCallEnded = true;
					PlanetAudio::Play2D(this, TEXT("UIClose"), 0.4f, 0.8f);
					const int32 Sec = FMath::RoundToInt(CallSeconds);
					DailyMessage(FString::Printf(TEXT("对方挂断了 · 通话 %02d:%02d"), Sec / 60, Sec % 60), Get(0).Color);
				}
			}
		}
		else if (CallLineTime > 1.2f)
		{
			StopActivity();
		}
		break;
	}
	case EPlanetActivity::Photo:
		if (PC && (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton) || PC->WasInputKeyJustPressed(EKeys::Enter))) TakePhoto();
		else if (PC && PC->WasInputKeyJustPressed(EKeys::RightMouseButton)) StopActivity();
		break;
	case EPlanetActivity::Coffee:
		if (ActivityTime > 9.4f)
		{
			++CoffeesToday;
			DailyMessage(FString::Printf(TEXT("咖啡喝完了，精神多了（今天第 %d 杯）"), CoffeesToday), Get(2).Color);
			StopActivity();
		}
		break;
	case EPlanetActivity::Laptop:
	{
		M->MaxWalkSpeed = FMath::Min(M->MaxWalkSpeed, 280.f);
		LidOpen = FMath::FInterpConstantTo(LidOpen, 1.f, DeltaSeconds, 2.2f);
		const int32 Len = FCString::Strlen(DocText(LaptopDoc));
		if (Speed < 40.f && LidOpen > 0.95f && ActivityBlend > 0.95f)
		{
			TypeTimer += DeltaSeconds;
			while (TypeTimer > 0.14f)
			{
				TypeTimer -= 0.14f;
				if (LaptopChars < Len)
				{
					PlanetAudio::PlayVariant(this, TEXT("Key"), 3, GetActorLocation(), 0.25f, 0.1f, 1000.f);
					// Line breaks come with the next character
					if (DocText(LaptopDoc)[LaptopChars] == TEXT('\n')) ++LaptopChars;
					++LaptopChars;
					++TypedToday;
				}
				else if (++LaptopChars > Len + 20)
				{
					DailyMessage(FString::Printf(TEXT("《%s》写完了，开始下一份"), DocTitle(LaptopDoc)), Get(3).Color);
					LaptopDoc = (LaptopDoc + 1) % NumDocs();
					LaptopChars = 0;
				}
			}
		}
		LaptopRedraw -= DeltaSeconds;
		if (LaptopRedraw <= 0.f)
		{
			LaptopRedraw = 0.12f;
			DrawLaptopScreen();
		}
		break;
	}
	case EPlanetActivity::Sweep:
		M->MaxWalkSpeed = FMath::Min(M->MaxWalkSpeed, 230.f);
		{
			// a swish of the broom each way
			const int32 Before = FMath::FloorToInt(SweepPhase / PI);
			SweepPhase += DeltaSeconds * 2.f * PI * 0.85f;
			if (FMath::FloorToInt(SweepPhase / PI) != Before && ActivityBlend > 0.5f)
			{
				PlanetAudio::Play(this, TEXT("Sweep"), GetActorLocation() + GetCharacterMovement()->GetGravityDirection() * 80.f, 0.35f, FMath::FRandRange(0.9f, 1.1f), 1200.f);
			}
		}
		break;
	case EPlanetActivity::Watch:
		if (ActivityTime > 9.f) StopActivity();
		break;
	case EPlanetActivity::Stretch:
		if (ActivityTime > 4.3f)
		{
			DailyMessage(TEXT("呼——舒服多了"), Get(7).Color);
			StopActivity();
		}
		break;
	default: break;
	}
	if (Activity != EPlanetActivity::Laptop) LidOpen = FMath::FInterpConstantTo(LidOpen, 0.f, DeltaSeconds, 3.f);

	// The saved photo appears as a thumbnail once it is on disk
	if (!PendingPhoto.IsEmpty())
	{
		PendingPhotoTime += DeltaSeconds;
		if (FPaths::FileExists(PendingPhoto) && IFileManager::Get().FileSize(*PendingPhoto) > 0 && PendingPhotoTime > 0.2f)
		{
			PhotoThumb = FImageUtils::ImportFileAsTexture2D(PendingPhoto);
			PhotoThumbTime = 4.f;
			PendingPhoto.Empty();
		}
		else if (PendingPhotoTime > 4.f)
		{
			PendingPhoto.Empty();
		}
	}

	if (Planet && PropMID)
	{
		const float Occ = Planet->GetIndoorSkyOcclusion(GetActorLocation());
		if (!FMath::IsNearlyEqual(Occ, PropOcclusion))
		{
			PropOcclusion = Occ;
			PropMID->SetScalarParameterValue(TEXT("SkyOcclusion"), Occ);
		}
	}
	TickPuffs(DeltaSeconds);
}

// ==========================================================================================
// Starting and stopping
// ==========================================================================================

bool APlanetCharacter::CanStartDaily(int32 Index, FString* OutWhy) const
{
	using namespace PlanetDaily;
	using PlanetDaily::Num; using PlanetDaily::Get;   // PlanetActions has these too (unity builds)
	auto No = [&](const TCHAR* Why) { if (OutWhy) *OutWhy = Why; return false; };
	if (Index < 0 || Index >= Num) return false;
	const EPlanetActivity A = Get(Index).Activity;
	if (Activity == A && A != EPlanetActivity::Note) return true;   // pressing again stops it
	if (DrivenCar) return No(TEXT("开车的时候专心开车"));
	if (Board.IsValid() || IsPanelOpen()) return No(TEXT(""));
	if (DailyCD[Index] > 0.f) return No(TEXT(""));
	if (bSwimming && A != EPlanetActivity::Watch) return No(TEXT("在水里做不了这个"));
	if (IsFlyingMode() && A != EPlanetActivity::Phone && A != EPlanetActivity::Photo && A != EPlanetActivity::Watch) return No(TEXT("先落地再说（按 F 落下）"));
	if (Seat.IsValid())
	{
		const bool bLying = SeatPose != uint8(EPlanetSeatPose::Sit);
		if (bLying && A != EPlanetActivity::Phone && A != EPlanetActivity::Photo && A != EPlanetActivity::Watch) return No(TEXT("躺着做不了这个，先起来（空格）"));
		if (A == EPlanetActivity::Sweep) return No(TEXT("坐着没法扫地，先站起来（空格）"));
	}
	return true;
}

void APlanetCharacter::UseDaily(int32 Index)
{
	using namespace PlanetDaily;
	using PlanetDaily::Num; using PlanetDaily::Get;   // PlanetActions has these too (unity builds)
	FString Why;
	if (!CanStartDaily(Index, &Why))
	{
		if (!Why.IsEmpty())
		{
			DailyDenied[Index] = 0.45f;
			DailyMessage(Why, FLinearColor(1.f, 0.5f, 0.45f));
		}
		return;
	}
	const EPlanetActivity A = Get(Index).Activity;
	DailyCD[Index] = 0.3f;
	DailyFlash[Index] = 0.35f;
	if (A == EPlanetActivity::Note)
	{
		ToggleStickyNote();
		return;
	}
	if (Activity == A)
	{
		StopActivity();
		return;
	}
	StartActivity(A);
}

void APlanetCharacter::StartActivity(EPlanetActivity A)
{
	using namespace PlanetDaily;
	using PlanetDaily::Num; using PlanetDaily::Get;   // PlanetActions has these too (unity builds)
	if (Activity != EPlanetActivity::None) StopActivity();
	const bool bHands = A != EPlanetActivity::Photo;
	if (bHands && Held.IsValid()) Release(false);
	Activity = A;
	PosedActivity = A;
	ActivityTime = 0.f;
	ActivityBlend = 0.f;
	const FDailyInfo& F = Get(IndexOf(A));
	switch (A)
	{
	case EPlanetActivity::Phone:
		CallContact = NextContact;
		NextContact = (NextContact + 1) % NumContacts();
		CallLine = -1;
		CallLineTime = 0.f;
		CallSeconds = 0.f;
		bCallConnected = false;
		bCallEnded = false;
		++CallsToday;
		DailyMessage(FString::Printf(TEXT("正在呼叫 %s……"), ContactName(CallContact)), F.Color);
		PlanetAudio::Play2D(this, TEXT("Ring"), 0.3f);
		break;
	case EPlanetActivity::Photo:
		bFirstPersonBeforePhoto = bFirstPerson;
		SetFirstPerson(true);
		PhotoFOV = 70.f;
		DailyMessage(TEXT("相机已打开"), F.Color);
		break;
	case EPlanetActivity::Coffee:
		SteamTimer = 0.f;
		DailyMessage(TEXT("来杯热咖啡"), F.Color);
		PlanetAudio::Play(this, TEXT("Pour"), GetActorLocation(), 0.4f, 1.f, 1000.f);
		break;
	case EPlanetActivity::Laptop:
		TypeTimer = 0.f;
		LaptopRedraw = 0.f;
		DailyMessage(Seat.IsValid() ? TEXT("把电脑放在腿上，开始办公") : TEXT("打开电脑，开始办公（停下脚步才能打字）"), F.Color);
		break;
	case EPlanetActivity::Sweep:
		SweepPhase = 0.f;
		LastBroomHead = FVector::ZeroVector;
		DailyMessage(TEXT("拿起扫帚，打扫一下"), F.Color);
		break;
	case EPlanetActivity::Watch:
		break;
	case EPlanetActivity::Stretch:
		DailyMessage(TEXT("伸个懒腰……"), F.Color);
		break;
	default: break;
	}
}

void APlanetCharacter::StopActivity()
{
	using namespace PlanetDaily;
	using PlanetDaily::Num; using PlanetDaily::Get;   // PlanetActions has these too (unity builds)
	if (Activity == EPlanetActivity::None) return;
	const EPlanetActivity A = Activity;
	Activity = EPlanetActivity::None;
	ActivityTime = 0.f;
	switch (A)
	{
	case EPlanetActivity::Phone:
		if (!bCallEnded)
		{
			const int32 Sec = FMath::RoundToInt(CallSeconds);
			DailyMessage(bCallConnected ? FString::Printf(TEXT("已挂断 · 通话 %02d:%02d"), Sec / 60, Sec % 60) : FString(TEXT("已取消呼叫")), Get(0).Color);
		}
		CallLine = -1;
		break;
	case EPlanetActivity::Photo:
		SetFirstPerson(bFirstPersonBeforePhoto);
		break;
	case EPlanetActivity::Laptop:
		ApplySpeeds();
		DailyMessage(FString::Printf(TEXT("合上电脑 · 今天写了 %d 字"), TypedToday), Get(3).Color);
		break;
	case EPlanetActivity::Sweep:
		ApplySpeeds();
		DailyMessage(FString::Printf(TEXT("打扫完了 · 今天扫了 %.1f 平方米"), SweptM2), Get(4).Color);
		break;
	default: break;
	}
}

// ==========================================================================================
// Poses and props
// ==========================================================================================

void APlanetCharacter::PoseArm(int32 Side, const FVector& WorldTarget, const FVector& Pole, float Twist, float Alpha)
{
	if (Alpha <= 0.f) return;
	const float s = Side == 0 ? 1.f : -1.f;
	const FVector Local = BodyPivot->GetComponentTransform().InverseTransformPosition(WorldTarget) - FVector(0.f, s * HumanBody::ShoulderY, HumanBody::ShoulderZ);
	FQuat Arm, Elbow;
	ArmIK(Side, Local, Pole, Arm, Elbow);
	if (Twist != 0.f) Elbow = Elbow * FRotator(0.f, Twist, 0.f).Quaternion();
	USceneComponent* A = Side == 0 ? ArmL : ArmR;
	USceneComponent* E = Side == 0 ? ElbowL : ElbowR;
	A->SetRelativeRotation(FQuat::Slerp(A->GetRelativeRotation().Quaternion(), Arm, Alpha));
	E->SetRelativeRotation(FQuat::Slerp(E->GetRelativeRotation().Quaternion(), Elbow, Alpha));
}

void APlanetCharacter::ShowProp(UStaticMeshComponent* C, bool bShow, const FTransform& Xf)
{
	if (!C) return;
	if (bShow) C->SetWorldTransform(Xf);
	if (C->IsVisible() != bShow) C->SetVisibility(bShow, true);
}

void APlanetCharacter::PoseDaily(float DeltaSeconds)
{
	const EPlanetActivity A = PosedActivity;
	const float Al = FMath::SmoothStep(0.f, 1.f, ActivityBlend);
	const bool bOn = A != EPlanetActivity::None && Al > 0.f;
	auto Hide = [&](UStaticMeshComponent* C) { if (C && C->IsVisible()) C->SetVisibility(false, true); };
	if (A != EPlanetActivity::Phone) Hide(PhoneComp);
	if (A != EPlanetActivity::Coffee) Hide(CupComp);
	if (A != EPlanetActivity::Laptop) Hide(LaptopBase);
	if (A != EPlanetActivity::Sweep) Hide(BroomComp);
	if (DashTime > 0.f && BodyPivot)
	{
		FRotator BR = BodyPivot->GetRelativeRotation();
		BR.Pitch = -16.f;
		BodyPivot->SetRelativeRotation(BR);
	}
	if (!bOn || !BodyPivot || !HeadPivot || !PhoneComp)
	{
		Hide(PhoneComp); Hide(CupComp); Hide(LaptopBase); Hide(BroomComp);
		return;
	}

	const FTransform BT = BodyPivot->GetComponentTransform();
	const FTransform HT = HeadPivot->GetComponentTransform();
	const FQuat BQ = BT.GetRotation(), HQ = HT.GetRotation();
	auto BW = [&](const FVector& L) { return BT.TransformPosition(L); };
	auto HW = [&](const FVector& L) { return HT.TransformPosition(L); };
	auto HeadPitch = [&](float P)
	{
		FRotator R = HeadPivot->GetRelativeRotation();
		R.Pitch = FMath::Lerp(R.Pitch, P, Al);
		HeadPivot->SetRelativeRotation(R);
	};
	const bool bPropShown = Al > 0.45f;
	const float T = ActivityTime;

	switch (A)
	{
	case EPlanetActivity::Phone:
	{
		// Right hand holds the phone against the right ear, screen to the cheek, bottom towards the mouth
		const FVector Center = HW(FVector(2.2f, -11.6f, 9.5f));
		const FQuat Q = HQ * FRotationMatrix::MakeFromXZ(FVector(0.f, 1.f, 0.f), FVector(-0.5f, 0.f, 0.87f)).ToQuat();
		PoseArm(1, HW(FVector(1.8f, -14.2f, 8.2f)), FVector(0.5f, -0.6f, -1.f), 0.f, Al);
		ShowProp(PhoneComp, bPropShown, FTransform(Q, Center));
		// Left hand gestures now and then while the explorer talks
		const bool bMyLine = bCallConnected && !bCallEnded && PlanetDaily::Line(CallContact, CallLine)[0] == TEXT('>');
		if (bMyLine)
		{
			const float G = FMath::Sin(CallLineTime * 2.2f) * 0.5f + 0.5f;
			PoseArm(0, BW(FVector(26.f, 16.f + 4.f * G, 18.f + 6.f * G)), FVector(-0.4f, 1.f, -0.7f), 0.f, Al * FMath::Min(1.f, CallLineTime * 2.f));
		}
		HeadPitch(-4.f);
		break;
	}
	case EPlanetActivity::Coffee:
	{
		// Three sips; between them the cup rests in front of the chest and steams
		float Sip = 0.f;
		for (const float K : { 1.0f, 3.8f, 6.6f })
		{
			const float t = T - K;
			if (t > 0.f && t < 2.2f) Sip = t < 0.6f ? FMath::SmoothStep(0.f, 0.6f, t) : (t < 1.6f ? 1.f : 1.f - FMath::SmoothStep(1.6f, 2.2f, t));
		}
		const FVector RightW = -BQ.GetAxisY();
		const FVector RestOrigin = BW(FVector(27.f, -12.f, 22.f));
		const FVector RestAxis = BQ.GetAxisZ();
		const FVector SipAxis = HQ.RotateVector(FVector(-0.62f, 0.f, 0.78f).GetSafeNormal());
		const FVector SipOrigin = HW(FVector(8.8f, 0.f, 4.5f)) - SipAxis * 12.6f;
		const FVector Origin = FMath::Lerp(RestOrigin, SipOrigin, Sip);
		const FVector Axis = FMath::Lerp(RestAxis, SipAxis, Sip).GetSafeNormal();
		const FQuat Q = FRotationMatrix::MakeFromZX(Axis, BQ.GetAxisX()).ToQuat();
		PoseArm(1, Origin + Axis * 5.5f + RightW * 4.8f, FVector(0.2f, -0.9f, -1.f), 0.f, Al);
		ShowProp(CupComp, bPropShown, FTransform(Q, Origin));
		HeadPitch(-6.f + 14.f * Sip);
		SteamTimer -= DeltaSeconds;
		if (Sip < 0.05f && bPropShown && SteamTimer <= 0.f)
		{
			SteamTimer = 0.2f;
			const FVector Top = Origin + Axis * 13.f + FMath::VRand() * 0.8f;
			SpawnPuff(Top, Axis * FMath::FRandRange(10.f, 16.f) + FMath::VRand() * 2.5f, 1.2f, 5.f, 1.4f, 0.14f, FLinearColor(0.95f, 0.95f, 0.95f), 0.25f);
		}
		break;
	}
	case EPlanetActivity::Laptop:
	{
		const bool bLap = Seat.IsValid() && SeatPose == uint8(EPlanetSeatPose::Sit);
		const FTransform BaseXf = bLap ? FTransform(BQ * FRotator(6.f, 0.f, 0.f).Quaternion(), BW(FVector(31.f, 0.f, 8.f)))
		                               : FTransform(BQ * FRotator(10.f, 0.f, 0.f).Quaternion(), BW(FVector(29.f, 3.f, 24.f)));
		const float Open = FMath::DegreesToRadians(108.f * FMath::SmoothStep(0.f, 1.f, LidOpen));
		LaptopLid->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector(FMath::Sin(Open), 0.f, FMath::Cos(Open)), FVector(-FMath::Cos(Open), 0.f, FMath::Sin(Open))).Rotator());
		ShowProp(LaptopBase, bPropShown, BaseXf);
		const bool bTyping = Activity == EPlanetActivity::Laptop && LidOpen > 0.95f && GetVelocity().Size() < 40.f;
		const float Tap = bTyping ? T * 11.f : 0.f;
		const float TapL = bTyping ? 0.8f * FMath::Max(0.f, FMath::Sin(Tap)) : 0.f;
		const float TapR = bTyping ? 0.8f * FMath::Max(0.f, FMath::Sin(Tap * 1.3f + 2.f)) : 0.f;
		const float SlideR = bTyping ? 2.5f * FMath::Sin(T * 1.7f) : 0.f;
		PoseArm(1, BaseXf.TransformPosition(FVector(1.5f, -6.f + SlideR, 3.6f + TapR)), FVector(-0.2f, -1.f, -0.8f), 85.f, Al);
		if (bLap) PoseArm(0, BaseXf.TransformPosition(FVector(1.5f, 6.f, 3.6f + TapL)), FVector(-0.2f, 1.f, -0.8f), -85.f, Al);
		else PoseArm(0, BaseXf.TransformPosition(FVector(-3.f, 11.f, -2.8f)), FVector(-0.2f, 1.f, -1.f), 0.f, Al);   // forearm under the laptop
		HeadPitch(bLap ? -24.f : -18.f);
		break;
	}
	case EPlanetActivity::Sweep:
	{
		const FVector Up = -GetCharacterMovement()->GetGravityDirection();
		const FVector Fwd = GetActorForwardVector(), Right = GetActorRightVector();
		const float S = FMath::Sin(SweepPhase);
		const FVector Head = (GetActorLocation() - Up * GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) + Fwd * (84.f + 5.f * FMath::Cos(2.f * SweepPhase)) + Right * (24.f * S) + Up * 0.5f;
		const FVector Top = BW(FVector(6.f, 3.f * S, 58.f));
		const FVector Dir = (Top - Head).GetSafeNormal();
		PoseArm(0, Head + Dir * 132.f, FVector(-0.3f, 1.f, -0.5f), 0.f, Al);
		PoseArm(1, Head + Dir * 110.f, FVector(0.2f, -1.f, -0.6f), 0.f, Al);
		ShowProp(BroomComp, bPropShown, FTransform(FRotationMatrix::MakeFromZX(Dir, Fwd).ToQuat(), Head));
		// Lean into it a little
		FRotator BR = BodyPivot->GetRelativeRotation();
		BR.Pitch = FMath::Lerp(BR.Pitch, -9.f, Al);
		BodyPivot->SetRelativeRotation(BR);
		HeadPitch(-14.f);

		// Dust, area swept, and small things pushed along the floor
		if (Activity == EPlanetActivity::Sweep && Al > 0.9f)
		{
			const FVector Move = LastBroomHead.IsZero() ? FVector::ZeroVector : Head - LastBroomHead;
			LastBroomHead = Head;
			const float V = Move.Size() / FMath::Max(DeltaSeconds, 1e-3f);
			SweptM2 += Move.Size() * 32.f / 10000.f;
			DustTimer -= DeltaSeconds;
			if (V > 40.f && DustTimer <= 0.f)
			{
				DustTimer = 0.07f;
				SpawnPuff(Head + Right * FMath::FRandRange(-12.f, 12.f) + Up * 3.f, Up * FMath::FRandRange(10.f, 25.f) + Move.GetSafeNormal() * 25.f,
					2.5f, 11.f, 0.9f, 0.16f, FLinearColor(0.72f, 0.66f, 0.55f), 0.f);
			}
			NudgeTimer -= DeltaSeconds;
			if (NudgeTimer <= 0.f && V > 30.f)
			{
				NudgeTimer = 0.1f;
				for (TActorIterator<APlanetProp> It(GetWorld()); It; ++It)
				{
					UPrimitiveComponent* Body = It->GetBody();
					if (!Body || It->IsHeld() || It->GetMass() > 3.f || !Body->IsSimulatingPhysics()) continue;
					if (FVector::Dist(Body->GetComponentLocation(), Head) < 32.f)
					{
						Body->AddImpulse(FVector::VectorPlaneProject(Move, Up).GetSafeNormal() * 90.f + Up * 20.f, NAME_None, true);
					}
				}
			}
		}
		break;
	}
	case EPlanetActivity::Watch:
		// Left forearm across the chest, wrist up; look down at it
		PoseArm(0, BW(FVector(30.f, -2.f, 34.f)), FVector(0.2f, 1.f, -0.6f), -60.f, Al);
		HeadPitch(-26.f);
		break;
	case EPlanetActivity::Stretch:
	{
		const float Raise = FMath::SmoothStep(0.f, 0.8f, T) * (1.f - FMath::SmoothStep(3.1f, 3.9f, T));
		const float Back = Bump(T, 0.8f, 1.7f);
		const float SideBend = Bump(T, 1.6f, 2.4f) - Bump(T, 2.3f, 3.1f);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float s = Side == 0 ? 1.f : -1.f;
			PoseArm(Side, BW(FVector(2.f, s * 3.5f, 113.f)), FVector(0.f, s * 1.f, 0.2f), 0.f, Al * Raise);
		}
		FRotator BR = BodyPivot->GetRelativeRotation();
		BR.Pitch = FMath::Lerp(BR.Pitch, 8.f * Back, Al);
		BR.Roll = FMath::Lerp(BR.Roll, 15.f * SideBend, Al);
		BodyPivot->SetRelativeRotation(BR);
		HeadPitch(14.f * Raise);
		break;
	}
	default: break;
	}
}

// ==========================================================================================
// Puffs (steam, dust)
// ==========================================================================================

void APlanetCharacter::SpawnPuff(const FVector& Pos, const FVector& Vel, float Size0, float Size1, float Life, float Opacity, const FLinearColor& Color, float Glow)
{
	if (Puffs.Num() == 0) return;
	int32 Slot = 0;
	float Oldest = -1.f;
	for (int32 i = 0; i < Puffs.Num(); ++i)
	{
		if (!Puffs[i].bActive) { Slot = i; break; }
		const float A = Puffs[i].Age / Puffs[i].Life;
		if (A > Oldest) { Oldest = A; Slot = i; }
	}
	FPuff& P = Puffs[Slot];
	P.bActive = true;
	P.Pos = Pos;
	P.Vel = Vel;
	P.Age = 0.f;
	P.Life = Life;
	P.S0 = Size0;
	P.S1 = Size1;
	P.Opacity = Opacity;
	PuffMIDs[Slot]->SetVectorParameterValue(TEXT("Color"), Color);
	PuffMIDs[Slot]->SetVectorParameterValue(TEXT("Emissive"), Color * Glow);
	PuffMIDs[Slot]->SetScalarParameterValue(TEXT("Opacity"), 0.f);
	PuffComps[Slot]->SetWorldLocation(Pos);
	PuffComps[Slot]->SetWorldScale3D(FVector(Size0 / 50.f));
	PuffComps[Slot]->SetVisibility(true);
}

void APlanetCharacter::TickPuffs(float DeltaSeconds)
{
	for (int32 i = 0; i < Puffs.Num(); ++i)
	{
		FPuff& P = Puffs[i];
		if (!P.bActive) continue;
		P.Age += DeltaSeconds;
		const float T = P.Age / P.Life;
		if (T >= 1.f)
		{
			P.bActive = false;
			PuffComps[i]->SetVisibility(false);
			continue;
		}
		P.Pos += P.Vel * DeltaSeconds;
		P.Vel *= FMath::Pow(0.4f, DeltaSeconds);
		PuffComps[i]->SetWorldLocation(P.Pos);
		PuffComps[i]->SetWorldScale3D(FVector(FMath::Lerp(P.S0, P.S1, FMath::Sqrt(T)) / 50.f));
		PuffMIDs[i]->SetScalarParameterValue(TEXT("Opacity"), P.Opacity * FMath::Pow(1.f - T, 1.5f) * FMath::Min(1.f, T * 8.f));
	}
}

// ==========================================================================================
// Camera
// ==========================================================================================

void APlanetCharacter::TakePhoto()
{
	PlanetAudio::Play2D(this, TEXT("Camera"), 0.6f);
	const FString Dir = PlanetUser::Dir() / TEXT("Photos");
	IFileManager::Get().MakeDirectory(*Dir, true);
	FDateTime Now = FDateTime::Now();
	if (APlanetWorld* P = GetPlanetMovement() ? GetPlanetMovement()->GetHomePlanet() : nullptr) Now = P->GetClockLocalTime();
	FString Name = FString::Printf(TEXT("IMG_%s.png"), *Now.ToString(TEXT("%Y%m%d_%H%M%S")));
	for (int32 k = 2; FPaths::FileExists(Dir / Name); ++k) Name = FString::Printf(TEXT("IMG_%s_%d.png"), *Now.ToString(TEXT("%Y%m%d_%H%M%S")), k);
	// Without the HUD: the viewfinder is not part of the picture
	FScreenshotRequest::RequestScreenshot(Dir / Name, false, false);
	PendingPhoto = Dir / Name;
	PendingPhotoTime = 0.f;
	LastPhotoName = Name;
	ShutterFlash = 1.f;
	++PhotosToday;
	DailyMessage(FString::Printf(TEXT("咔嚓！已保存到 Saved/Photos/%s"), *Name), PlanetDaily::Get(1).Color);
}

// ==========================================================================================
// Laptop screen
// ==========================================================================================

void APlanetCharacter::DrawLaptopScreen()
{
	using namespace PlanetDaily;
	using PlanetDaily::Num; using PlanetDaily::Get;   // PlanetActions has these too (unity builds)
	if (!LaptopRT) return;
	UKismetRenderingLibrary::ClearRenderTarget2D(this, LaptopRT, FLinearColor(0.82f, 0.85f, 0.9f));
	UCanvas* C = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, LaptopRT, C, Size, Ctx);
	if (C)
	{
		auto Fill = [&](float X, float Y, float W, float H, const FLinearColor& Col)
		{
			FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Col);
			C->DrawItem(Tile);
		};
		auto Text = [&](const FString& S, float X, float Y, float Pt, const FLinearColor& Col, bool bBold = false)
		{
			FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(S), PlanetFont::Get(Pt, bBold), Col);
			C->DrawItem(Item);
		};
		const FString Doc = DocText(LaptopDoc);
		const FString Typed = Doc.Left(FMath::Clamp(LaptopChars, 0, Doc.Len()));

		// Window: title bar, toolbar, page, status bar
		Fill(0.f, 0.f, Size.X, 34.f, FLinearColor(0.1f, 0.25f, 0.55f));
		Text(FString::Printf(TEXT("%s — 文档"), DocTitle(LaptopDoc)), 14.f, 7.f, 13.f, FLinearColor::White);
		for (int32 k = 0; k < 3; ++k) Fill(Size.X - 26.f - k * 22.f, 12.f, 12.f, 12.f, k == 0 ? FLinearColor(0.85f, 0.3f, 0.3f) : FLinearColor(0.6f, 0.68f, 0.82f));
		Fill(0.f, 34.f, Size.X, 26.f, FLinearColor(0.93f, 0.94f, 0.96f));
		for (int32 k = 0; k < 9; ++k) Fill(12.f + k * 26.f, 40.f, 16.f, 14.f, FLinearColor(0.55f, 0.58f, 0.64f));
		Fill(40.f, 68.f, Size.X - 80.f, Size.Y - 98.f, FLinearColor::White);
		Fill(0.f, Size.Y - 24.f, Size.X, 24.f, FLinearColor(0.88f, 0.9f, 0.93f));
		Text(FString::Printf(TEXT("字数 %d    中文（中国）    100%%"), Typed.Len()), 14.f, Size.Y - 21.f, 10.f, FLinearColor(0.25f, 0.27f, 0.3f));

		// Text, wrapped by character count; the first line is the heading
		TArray<FString> Paras;
		Typed.ParseIntoArray(Paras, TEXT("\n"), false);
		const int32 PerLine = 26;
		const float LineH = 21.f;
		float Y = 80.f;
		const float MaxY = Size.Y - 50.f;
		TArray<TPair<FString, bool>> Lines;
		for (int32 p = 0; p < Paras.Num(); ++p)
		{
			const FString& Para = Paras[p];
			if (Para.IsEmpty()) { Lines.Add({ FString(), p == 0 }); continue; }
			for (int32 i = 0; i < Para.Len(); i += PerLine) Lines.Add({ Para.Mid(i, PerLine), p == 0 });
		}
		const int32 Fit = FMath::FloorToInt((MaxY - Y) / LineH);
		const int32 First = FMath::Max(0, Lines.Num() - Fit);   // scroll as the page fills
		for (int32 i = First; i < Lines.Num(); ++i)
		{
			const bool bHead = Lines[i].Value;
			Text(Lines[i].Key, bHead ? 0.f + 60.f : 60.f, Y, bHead ? 15.f : 12.5f, bHead ? FLinearColor(0.05f, 0.1f, 0.25f) : FLinearColor(0.08f, 0.08f, 0.1f), bHead);
			Y += LineH;
		}
		// Blinking caret after the last character
		if (FMath::Frac(GetWorld()->GetTimeSeconds() * 1.6f) < 0.6f)
		{
			const FString Last = Lines.Num() > 0 ? Lines.Last().Key : FString();
			int32 W = 0;
			for (const TCHAR Ch : Last) W += Ch < 128 ? 8 : 16;
			Fill(60.f + W + 1.f, FMath::Max(80.f, Y - LineH) + 2.f, 2.f, 17.f, FLinearColor(0.1f, 0.1f, 0.12f));
		}
	}
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Ctx);
}

// ==========================================================================================
// Sticky notes
// ==========================================================================================

APlanetBoard* APlanetCharacter::SpawnStickyNote(const FString& Key, const FTransform& Surface, int32 Color)
{
	UWorld* W = GetWorld();
	APlanetWorld* P = GetPlanetMovement() ? GetPlanetMovement()->GetHomePlanet() : nullptr;
	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!W || !P || !VertexMat) return nullptr;
	Color = ((Color % 4) + 4) % 4;

	APlanetBoard::FSpec S;
	S.Name = TEXT("便签");
	S.SaveKey = Key;
	S.Size = FVector2D(15.f, 15.f);
	S.PixelsPerCm = 24;
	S.Paper = NotePaper[Color];
	S.Inks = { FLinearColor(0.01f, 0.01f, 0.012f), FLinearColor(0.02f, 0.05f, 0.42f), FLinearColor(0.55f, 0.02f, 0.02f) };
	S.InkNames = { TEXT("黑色马克笔"), TEXT("蓝色马克笔"), TEXT("红色马克笔") };
	S.PenWidth = 4.f;

	// Paper edge and a slightly darker glue strip along the top (surface frame: X out of the note, Z up)
	FKit K;
	const FColor E = NoteEdge[Color];
	K.Box(K.Body, FVector(-0.12f, -7.6f, -7.6f), FVector(0.f, 7.6f, 7.6f), B::VC(E.R, E.G, E.B));
	K.Box(K.Body, FVector(0.f, -7.5f, 5.6f), FVector(0.03f, 7.5f, 7.5f), B::VC(uint8(E.R * 0.93f), uint8(E.G * 0.93f), uint8(E.B * 0.93f)));
	UStaticMesh* Frame = K.Body.Build(this, MakeUniqueObjectName(this, UStaticMesh::StaticClass(), TEXT("SM_Note")), VertexMat, false);

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APlanetBoard* Note = W->SpawnActor<APlanetBoard>(APlanetBoard::StaticClass(), FTransform::Identity, SP);
	if (!Note) return nullptr;
	const FVector N = Surface.GetUnitAxis(EAxis::X), Zs = Surface.GetUnitAxis(EAxis::Z);
	const FVector Eye = Surface.GetLocation() + N * 34.f - Zs * 3.f;
	const FTransform Cam(FRotationMatrix::MakeFromXZ(Surface.GetLocation() - Eye, Zs).ToQuat(), Eye);
	Note->Init(P, S, Surface, Cam, Frame, VertexMat, FVector::ZeroVector, FVector::ZeroVector);
	return Note;
}

void APlanetCharacter::ToggleStickyNote()
{
	const FLinearColor Col = PlanetDaily::Get(5).Color;

	// Aiming at one of our notes: peel it off
	if (APlanetBoard* B = Cast<APlanetBoard>(Focus.Get()))
	{
		const int32 Idx = Notes.IndexOfByPredicate([B](const FNoteRec& R) { return R.Board.Get() == B; });
		if (Idx != INDEX_NONE)
		{
			const FString File = BoardsDir() / (Notes[Idx].Key + TEXT(".png"));
			B->Destroy();
			IFileManager::Get().Delete(*File, false, true, true);
			Notes.RemoveAt(Idx);
			SaveStickyNotes();
			Focus = nullptr;
			DailyMessage(TEXT("撕下了一张便签"), Col);
			return;
		}
	}

	FVector O, D;
	GetAim(O, D);
	const FVector Up = -GetCharacterMovement()->GetGravityDirection();
	const FVector Chest = GetActorLocation() + Up * 40.f;
	const float T0 = FMath::Max(0.f, FVector::DotProduct(Chest - O, D) - 50.f);
	const FVector Start = O + D * T0;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetNote), false, this);
	if (Held.IsValid()) Q.AddIgnoredActor(Held.Get());
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, Start, Start + D * 330.f, FCollisionObjectQueryParams(ECC_WorldStatic), Q)
		|| FVector::Dist(Hit.ImpactPoint, Chest) > 250.f)
	{
		DailyMessage(TEXT("对准身边的墙、桌面、窗户或冰箱再按 6"), FLinearColor(1.f, 0.5f, 0.45f));
		return;
	}
	const FVector N = Hit.ImpactNormal;
	FVector Zs = FMath::Abs(FVector::DotProduct(N, Up)) < 0.7f ? FVector::VectorPlaneProject(Up, N) : FVector::VectorPlaneProject(D, N);
	if (!Zs.Normalize()) Zs = FVector::VectorPlaneProject(GetActorForwardVector(), N).GetSafeNormal();
	// Stuck on by hand: never perfectly straight
	const FQuat Q0 = FRotationMatrix::MakeFromXZ(N, Zs).ToQuat() * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(FMath::FRandRange(-5.f, 5.f)));
	const FTransform Surface(Q0, Hit.ImpactPoint + N * 0.25f);

	static int32 Serial = 0;
	FNoteRec R;
	R.Key = FString::Printf(TEXT("Note_%s_%d"), *FDateTime::Now().ToString(TEXT("%Y%m%d%H%M%S")), ++Serial);
	R.Xf = Surface;
	R.Color = Notes.Num() % 4;
	R.Board = SpawnStickyNote(R.Key, Surface, R.Color);
	if (!R.Board.IsValid()) return;
	Notes.Add(R);
	if (Notes.Num() > 40)
	{
		if (APlanetBoard* Old = Notes[0].Board.Get()) Old->Destroy();
		IFileManager::Get().Delete(*(BoardsDir() / (Notes[0].Key + TEXT(".png"))), false, true, true);
		Notes.RemoveAt(0);
	}
	SaveStickyNotes();
	if (Activity != EPlanetActivity::None) StopActivity();
	StartWriting(R.Board.Get());
	DailyMessage(TEXT("贴了一张便签，写点什么吧（E / Esc 写完）"), Col);
}

void APlanetCharacter::SaveStickyNotes()
{
	TArray<FString> Lines;
	for (const FNoteRec& R : Notes)
	{
		const FVector L = R.Xf.GetLocation();
		const FQuat Q = R.Xf.GetRotation();
		Lines.Add(FString::Printf(TEXT("%s|%.3f %.3f %.3f|%.6f %.6f %.6f %.6f|%d"), *R.Key, L.X, L.Y, L.Z, Q.X, Q.Y, Q.Z, Q.W, R.Color));
	}
	FFileHelper::SaveStringArrayToFile(Lines, *NotesFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void APlanetCharacter::LoadStickyNotes()
{
	bNotesLoaded = true;
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *NotesFile())) return;
	for (const FString& Line : Lines)
	{
		TArray<FString> F;
		Line.ParseIntoArray(F, TEXT("|"), false);
		if (F.Num() < 4) continue;
		TArray<FString> P, Q;
		F[1].ParseIntoArrayWS(P);
		F[2].ParseIntoArrayWS(Q);
		if (P.Num() < 3 || Q.Num() < 4) continue;
		FNoteRec R;
		R.Key = F[0];
		R.Xf = FTransform(FQuat(FCString::Atof(*Q[0]), FCString::Atof(*Q[1]), FCString::Atof(*Q[2]), FCString::Atof(*Q[3])).GetNormalized(),
			FVector(FCString::Atof(*P[0]), FCString::Atof(*P[1]), FCString::Atof(*P[2])));
		R.Color = FCString::Atoi(*F[3]);
		R.Board = SpawnStickyNote(R.Key, R.Xf, R.Color);
		if (R.Board.IsValid()) Notes.Add(R);
	}
}
