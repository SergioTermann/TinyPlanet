// The holographic screen by the front door: Beijing time and live Beijing weather.

#include "PlanetInfoScreen.h"
#include "PlanetWorld.h"
#include "PlanetCharacter.h"
#include "LowPolyMeshBuilder.h"
#include "PlanetMeshShapes.h"
#include "PlanetFont.h"

#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "CanvasItem.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace PlanetInfoScreenDetail
{
	using B = FLowPolyMeshBuilder;
	constexpr float RefreshSeconds = 600.f, RetrySeconds = 60.f;
	const TCHAR* WeatherUrl = TEXT("https://api.open-meteo.com/v1/forecast?latitude=39.90&longitude=116.40")
		TEXT("&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m,wind_direction_10m,is_day")
		TEXT("&daily=weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset&forecast_days=3&timezone=Asia%2FShanghai");
	const TCHAR* AirUrl = TEXT("https://air-quality-api.open-meteo.com/v1/air-quality?latitude=39.90&longitude=116.40&current=pm2_5&timezone=Asia%2FShanghai");

	FSlateFontInfo ScrFont(float Size, bool bBold = false) { return PlanetFont::Get(Size, bBold); }

	FVector2D ScrMeasure(const FString& S, const FSlateFontInfo& F)
	{
		if (!FSlateApplication::IsInitialized()) return FVector2D(S.Len() * F.Size * 0.6f, F.Size);
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, F);
	}

	void ScrFill(UCanvas* C, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Col)
	{
		FCanvasTileItem Tile(Pos, Size, Col);
		Tile.BlendMode = SE_BLEND_Translucent;
		C->DrawItem(Tile);
	}

	/** Align: 0 = left, 0.5 = centre, 1 = right. */
	void ScrText(UCanvas* C, const FVector2D& Pos, const FString& S, const FSlateFontInfo& F, const FLinearColor& Col, float Align = 0.f)
	{
		FVector2D P = Pos;
		if (Align > 0.f) P.X -= ScrMeasure(S, F).X * Align;
		FCanvasTextItem Item(P, FText::FromString(S), F, Col);
		Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.45f));
		C->DrawItem(Item);
	}

	void ScrDisc(UCanvas* C, const FVector2D& At, float R, const FLinearColor& Col)
	{
		C->K2_DrawPolygon(nullptr, At, FVector2D(R, R), 32, Col);
	}

	void ScrBox(B& M, const FVector& Lo, const FVector& Hi, const FLinearColor& Col)
	{
		const FVector C = (Lo + Hi) * 0.5f;
		const FVector P[8] = { FVector(Lo.X, Lo.Y, Lo.Z), FVector(Hi.X, Lo.Y, Lo.Z), FVector(Hi.X, Hi.Y, Lo.Z), FVector(Lo.X, Hi.Y, Lo.Z),
			FVector(Lo.X, Lo.Y, Hi.Z), FVector(Hi.X, Lo.Y, Hi.Z), FVector(Hi.X, Hi.Y, Hi.Z), FVector(Lo.X, Hi.Y, Hi.Z) };
		static const int32 F[6][4] = { {0,1,2,3}, {4,5,6,7}, {0,1,5,4}, {1,2,6,5}, {2,3,7,6}, {3,0,4,7} };
		for (const auto& Fc : F)
		{
			M.AddTri(P[Fc[0]], P[Fc[1]], P[Fc[2]], Col, C);
			M.AddTri(P[Fc[0]], P[Fc[2]], P[Fc[3]], Col, C);
		}
	}

	/** WMO weather code -> Chinese name. */
	const TCHAR* CodeName(int32 Code)
	{
		switch (Code)
		{
		case 0: return TEXT("晴");
		case 1: return TEXT("晴间少云");
		case 2: return TEXT("多云");
		case 3: return TEXT("阴");
		case 45: case 48: return TEXT("雾");
		case 51: case 53: case 55: return TEXT("毛毛雨");
		case 56: case 57: return TEXT("冻毛毛雨");
		case 61: return TEXT("小雨");
		case 63: return TEXT("中雨");
		case 65: return TEXT("大雨");
		case 66: case 67: return TEXT("冻雨");
		case 71: return TEXT("小雪");
		case 73: return TEXT("中雪");
		case 75: return TEXT("大雪");
		case 77: return TEXT("雪粒");
		case 80: case 81: return TEXT("阵雨");
		case 82: return TEXT("强阵雨");
		case 85: case 86: return TEXT("阵雪");
		case 95: return TEXT("雷阵雨");
		case 96: case 99: return TEXT("雷阵雨伴冰雹");
		default: return TEXT("—");
		}
	}

	enum class EIcon { Clear, Part, Cloud, Fog, Rain, Snow, Thunder };
	EIcon IconOf(int32 Code)
	{
		if (Code <= 0) return EIcon::Clear;
		if (Code <= 2) return EIcon::Part;
		if (Code == 3) return EIcon::Cloud;
		if (Code == 45 || Code == 48) return EIcon::Fog;
		if ((Code >= 71 && Code <= 77) || Code == 85 || Code == 86) return EIcon::Snow;
		if (Code >= 95) return EIcon::Thunder;
		if (Code >= 51) return EIcon::Rain;
		return EIcon::Cloud;
	}

	FString WindText(float Kmh, float Dir)
	{
		static const TCHAR* Names[8] = { TEXT("北"), TEXT("东北"), TEXT("东"), TEXT("东南"), TEXT("南"), TEXT("西南"), TEXT("西"), TEXT("西北") };
		static const float Beaufort[] = { 1.f, 6.f, 12.f, 20.f, 29.f, 39.f, 50.f, 62.f, 75.f, 89.f, 103.f, 118.f };
		int32 Level = 0;
		while (Level < UE_ARRAY_COUNT(Beaufort) && Kmh >= Beaufort[Level]) ++Level;
		if (Level == 0) return TEXT("无风");
		const int32 Idx = FMath::RoundToInt(FMath::Fmod(Dir + 360.f, 360.f) / 45.f) % 8;
		return FString::Printf(TEXT("%s风 %d 级"), Names[Idx], Level);
	}

	/** China's PM2.5 bands (24 h IAQI breakpoints). */
	void AirLevel(float Pm, FString& OutName, FLinearColor& OutCol)
	{
		if (Pm <= 35.f)       { OutName = TEXT("优");       OutCol = FLinearColor(0.2f, 0.85f, 0.35f); }
		else if (Pm <= 75.f)  { OutName = TEXT("良");       OutCol = FLinearColor(0.95f, 0.85f, 0.15f); }
		else if (Pm <= 115.f) { OutName = TEXT("轻度污染"); OutCol = FLinearColor(1.f, 0.55f, 0.1f); }
		else if (Pm <= 150.f) { OutName = TEXT("中度污染"); OutCol = FLinearColor(0.95f, 0.2f, 0.15f); }
		else if (Pm <= 250.f) { OutName = TEXT("重度污染"); OutCol = FLinearColor(0.65f, 0.2f, 0.65f); }
		else                  { OutName = TEXT("严重污染"); OutCol = FLinearColor(0.55f, 0.1f, 0.2f); }
	}

	FString ScrTemp(float T) { return FString::Printf(TEXT("%d°"), FMath::RoundToInt(T)); }

	TSharedPtr<FJsonObject> ParseJson(FHttpResponsePtr Resp)
	{
		if (!Resp.IsValid() || Resp->GetResponseCode() != 200) return nullptr;
		TSharedPtr<FJsonObject> J;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp->GetContentAsString());
		return FJsonSerializer::Deserialize(Reader, J) ? J : nullptr;
	}
}

APlanetInfoScreen::APlanetInfoScreen()
{
	PrimaryActorTick.bCanEverTick = true;
}

FDateTime APlanetInfoScreen::BeijingNow()
{
	return FDateTime::UtcNow() + FTimespan::FromHours(8);   // China keeps UTC+8 all year
}

void APlanetInfoScreen::Init(APlanetWorld* InPlanet, const FTransform& Xf)
{
	using namespace PlanetInfoScreenDetail;
	Planet = InPlanet;
	InitIdentity(TEXT("北京天气屏"), Xf);

	USceneComponent* R = NewObject<USceneComponent>(this, TEXT("Root"));
	R->SetMobility(EComponentMobility::Movable);
	SetRootComponent(R);
	R->RegisterComponent();
	SetActorTransform(Xf);

	UMaterialInterface* VertexMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Terrain.M_Terrain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* GlowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Glow.M_Glow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* BoardMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Board.M_Board"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	GlowMID = UMaterialInstanceDynamic::Create(GlowMat, this);
	GlowMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.35f, 0.85f, 1.f));

	auto AddComp = [&](USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Mat, const TCHAR* Name)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this, Name);
		M->SetupAttachment(Parent);
		M->SetStaticMesh(Mesh);
		M->SetMaterial(0, Mat);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCanEverAffectNavigation(false);
		M->RegisterComponent();
		return M;
	};
	const float HW = PanelW * 0.5f, HH = PanelH * 0.5f;
	const FLinearColor Metal = B::VC(46, 52, 62), MetalDk = B::VC(28, 32, 40), White = FLinearColor::White;

	// ---- The projector on the ground: a low round base with a glowing ring ----
	{
		B M;
		PlanetShapes::Lathe(M, FVector::ZeroVector, { FVector2D(30.f, 0.f), FVector2D(30.f, 5.f), FVector2D(26.f, 9.f), FVector2D(14.f, 10.f), FVector2D(0.f, 10.f) }, 32, Metal);
		Base = AddComp(R, M.Build(this, TEXT("InfoScreen_Base"), VertexMat, false), VertexMat, TEXT("InfoBase"));
		Base->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Base->SetCollisionProfileName(TEXT("BlockAll"));

		B G;
		PlanetShapes::Tube(G, PlanetShapes::Arc(FVector(0.f, 0.f, 9.6f), 20.f, FVector::ForwardVector, FVector::RightVector, 0.f, 356.f, 40), 1.4f, 6, White, true);
		// Faint light lines from the base up to the panel's lower corners: it is projected
		for (const float s : { -1.f, 1.f })
		{
			PlanetShapes::Tube(G, { FVector(0.f, s * 14.f, 10.f), FVector(-1.f, s * (HW - 6.f), PanelZ - HH - 2.f) }, 0.35f, 4, White);
		}
		GlowParts = AddComp(R, G.Build(this, TEXT("InfoScreen_Glow"), GlowMat, false), GlowMID, TEXT("InfoGlow"));
		GlowParts->SetCastShadow(false);
	}

	// ---- The floating panel: a thin dark slab, glowing edges, and the picture in front ----
	Float = NewObject<USceneComponent>(this, TEXT("Float"));
	Float->SetupAttachment(R);
	Float->SetRelativeLocation(FVector(0.f, 0.f, PanelZ));
	Float->RegisterComponent();
	{
		B M;
		ScrBox(M, FVector(-3.f, -HW - 2.5f, -HH - 2.5f), FVector(-0.3f, HW + 2.5f, HH + 2.5f), MetalDk);
		Frame = AddComp(Float, M.Build(this, TEXT("InfoScreen_Frame"), VertexMat, false), VertexMat, TEXT("InfoFrame"));

		B G;
		const float E = 1.1f;
		ScrBox(G, FVector(-0.2f, -HW - 2.5f, HH), FVector(0.3f, HW + 2.5f, HH + E * 2.f), White);
		ScrBox(G, FVector(-0.2f, -HW - 2.5f, -HH - E * 2.f), FVector(0.3f, HW + 2.5f, -HH), White);
		ScrBox(G, FVector(-0.2f, -HW - 2.5f, -HH), FVector(0.3f, -HW, HH), White);
		ScrBox(G, FVector(-0.2f, HW, -HH), FVector(0.3f, HW + 2.5f, HH), White);
		UStaticMeshComponent* Edges = AddComp(Float, G.Build(this, TEXT("InfoScreen_Edges"), GlowMat, false), GlowMID, TEXT("InfoEdges"));
		Edges->SetCastShadow(false);

		ScreenRT = UKismetRenderingLibrary::CreateRenderTarget2D(this, 1024, 576, RTF_RGBA8_SRGB, FLinearColor::Black, false);
		ScreenMID = UMaterialInstanceDynamic::Create(BoardMat, this);
		ScreenMID->SetTextureParameterValue(TEXT("Tex"), ScreenRT);
		ScreenMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.03f, 0.03f, 0.03f));
		ScreenMID->SetScalarParameterValue(TEXT("Roughness"), 0.85f);   // a matte light-emitting surface: no lamp glare on it
		ScreenMID->SetScalarParameterValue(TEXT("Specular"), 0.02f);
		ScreenMID->SetScalarParameterValue(TEXT("SkyOcclusion"), 1.f);
		B Q;
		Q.AddQuadUV(FVector(0.f, HW, HH), FVector(0.f, -HW, HH), FVector(0.f, -HW, -HH), FVector(0.f, HW, -HH),
			FVector2f(0.f, 0.f), FVector2f(1.f, 0.f), FVector2f(1.f, 1.f), FVector2f(0.f, 1.f), FVector::ForwardVector, White);
		Screen = AddComp(Float, Q.Build(this, TEXT("InfoScreen_Quad"), BoardMat, false), ScreenMID, TEXT("InfoQuad"));
		Screen->SetCastShadow(false);
	}
	AddFocusBox(Float, FVector(1.f, 0.f, 0.f), FVector(3.f, HW, HH));

	Light = NewObject<UPointLightComponent>(this, TEXT("InfoLight"));
	Light->SetupAttachment(Float);
	Light->SetRelativeLocation(FVector(130.f, 0.f, -40.f));
	Light->SetIntensityUnits(ELightUnits::Lumens);
	Light->SetLightColor(FLinearColor(0.55f, 0.8f, 1.f));
	Light->SetAttenuationRadius(450.f);
	Light->SetCastShadows(false);
	Light->SetIntensity(0.f);
	Light->RegisterComponent();

	Draw();
	Fetch();
}

void APlanetInfoScreen::EndPlay(const EEndPlayReason::Type Reason)
{
	for (FHttpRequestPtr& Req : Requests)
	{
		if (Req.IsValid())
		{
			Req->OnProcessRequestComplete().Unbind();
			Req->CancelRequest();
		}
	}
	Requests.Reset();
	Super::EndPlay(Reason);
}

FString APlanetInfoScreen::GetUsePrompt(const APlanetCharacter* By) const
{
	return Pending > 0 ? FString() : FString(TEXT("刷新天气"));
}

void APlanetInfoScreen::Use(APlanetCharacter* By)
{
	if (Pending > 0) return;
	Status = TEXT("正在刷新…");
	Fetch();
	LastDrawnSecond = -1;
}

void APlanetInfoScreen::Fetch()
{
	using namespace PlanetInfoScreenDetail;
	if (Pending > 0) return;
	FetchTimer = RefreshSeconds;
	Requests.Reset();
	auto Send = [&](const TCHAR* Url, void (APlanetInfoScreen::*Handler)(FHttpRequestPtr, FHttpResponsePtr, bool))
	{
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
		Req->SetURL(Url);
		Req->SetVerb(TEXT("GET"));
		Req->SetHeader(TEXT("Accept"), TEXT("application/json"));
		Req->SetTimeout(20.f);
		Req->OnProcessRequestComplete().BindUObject(this, Handler);
		if (Req->ProcessRequest())
		{
			++Pending;
			Requests.Add(Req);
		}
	};
	Send(WeatherUrl, &APlanetInfoScreen::OnWeather);
	Send(AirUrl, &APlanetInfoScreen::OnAir);
	if (Pending == 0)
	{
		bFailed = true;
		Status = TEXT("连不上网络，稍后再试");
		FetchTimer = RetrySeconds;
	}
}

void APlanetInfoScreen::OnWeather(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk)
{
	using namespace PlanetInfoScreenDetail;
	Pending = FMath::Max(0, Pending - 1);
	const TSharedPtr<FJsonObject> J = bOk ? ParseJson(Resp) : nullptr;
	const TSharedPtr<FJsonObject>* Cur = nullptr;
	const TSharedPtr<FJsonObject>* Daily = nullptr;
	if (!J.IsValid() || !J->TryGetObjectField(TEXT("current"), Cur) || !Cur)
	{
		bFailed = true;
		Status = W.bHave ? TEXT("天气暂时没更新上，稍后再试") : TEXT("获取天气失败，一分钟后重试");
		FetchTimer = RetrySeconds;
		LastDrawnSecond = -1;
		UE_LOG(LogTemp, Warning, TEXT("Info screen: weather request failed (%d)"), Resp.IsValid() ? Resp->GetResponseCode() : 0);
		return;
	}
	const FJsonObject& C = *Cur->Get();
	double V = 0.0;
	if (C.TryGetNumberField(TEXT("temperature_2m"), V)) W.Temp = V;
	if (C.TryGetNumberField(TEXT("apparent_temperature"), V)) W.Feels = V;
	if (C.TryGetNumberField(TEXT("relative_humidity_2m"), V)) W.Humidity = FMath::RoundToInt(V);
	if (C.TryGetNumberField(TEXT("weather_code"), V)) W.Code = int32(V);
	if (C.TryGetNumberField(TEXT("wind_speed_10m"), V)) W.Wind = V;
	if (C.TryGetNumberField(TEXT("wind_direction_10m"), V)) W.WindDir = V;
	if (C.TryGetNumberField(TEXT("is_day"), V)) W.bDay = V > 0.5;
	if (J->TryGetObjectField(TEXT("daily"), Daily) && Daily)
	{
		const TArray<TSharedPtr<FJsonValue>>* Codes = nullptr, * Mx = nullptr, * Mn = nullptr, * Rise = nullptr, * Set = nullptr;
		(*Daily)->TryGetArrayField(TEXT("weather_code"), Codes);
		(*Daily)->TryGetArrayField(TEXT("temperature_2m_max"), Mx);
		(*Daily)->TryGetArrayField(TEXT("temperature_2m_min"), Mn);
		for (int32 d = 0; d < 3; ++d)
		{
			if (Codes && Codes->IsValidIndex(d)) W.Days[d].Code = int32((*Codes)[d]->AsNumber());
			if (Mx && Mx->IsValidIndex(d)) W.Days[d].Max = (*Mx)[d]->AsNumber();
			if (Mn && Mn->IsValidIndex(d)) W.Days[d].Min = (*Mn)[d]->AsNumber();
		}
		if ((*Daily)->TryGetArrayField(TEXT("sunrise"), Rise) && Rise->Num() > 0) W.Sunrise = (*Rise)[0]->AsString().Right(5);
		if ((*Daily)->TryGetArrayField(TEXT("sunset"), Set) && Set->Num() > 0) W.Sunset = (*Set)[0]->AsString().Right(5);
	}
	W.bHave = true;
	W.FetchedBeijing = BeijingNow();
	bFailed = false;
	Status.Reset();
	LastDrawnSecond = -1;
	UE_LOG(LogTemp, Log, TEXT("Info screen: Beijing %.1f C, code %d"), W.Temp, W.Code);
}

void APlanetInfoScreen::OnAir(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk)
{
	using namespace PlanetInfoScreenDetail;
	Pending = FMath::Max(0, Pending - 1);
	const TSharedPtr<FJsonObject> J = bOk ? ParseJson(Resp) : nullptr;
	const TSharedPtr<FJsonObject>* Cur = nullptr;
	double V = 0.0;
	if (J.IsValid() && J->TryGetObjectField(TEXT("current"), Cur) && Cur && (*Cur)->TryGetNumberField(TEXT("pm2_5"), V))
	{
		W.Pm25 = V;
		LastDrawnSecond = -1;
	}
}

void APlanetInfoScreen::Tick(float DeltaSeconds)
{
	using namespace PlanetInfoScreenDetail;
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	const float Night = Planet ? Planet->GetNightAmount() : 0.f;

	if (Float) Float->SetRelativeLocation(FVector(0.f, 0.f, PanelZ + 0.8f * FMath::Sin(Time * 1.3f)));
	if (ScreenMID) ScreenMID->SetScalarParameterValue(TEXT("EmissiveStrength"), FMath::Lerp(4.5f, 1.5f, Night));
	if (GlowMID) GlowMID->SetScalarParameterValue(TEXT("Intensity"), 1.f);
	if (GlowMID) GlowMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.35f, 0.85f, 1.f) * FMath::Lerp(2.5f, 1.6f, Night) * (0.85f + 0.15f * FMath::Sin(Time * 2.f)));
	if (Light) Light->SetIntensity(Night * 260.f);

	FetchTimer -= DeltaSeconds;
	if (FetchTimer <= 0.f && Pending == 0) Fetch();

	const int64 Sec = FDateTime::UtcNow().ToUnixTimestamp();
	if (Sec != LastDrawnSecond)
	{
		LastDrawnSecond = Sec;
		Draw();
	}
}

void APlanetInfoScreen::DrawIcon(UCanvas* C, const FVector2D& At, float R, int32 Code, bool bDay) const
{
	using namespace PlanetInfoScreenDetail;
	const EIcon K = IconOf(Code);
	const FLinearColor Sun(1.f, 0.78f, 0.2f), Moon(0.85f, 0.88f, 1.f), CloudCol(0.86f, 0.9f, 0.96f), CloudDk(0.55f, 0.6f, 0.7f);
	const FLinearColor Bg(0.03f, 0.08f, 0.16f);
	auto DrawSun = [&](const FVector2D& P, float Rs)
	{
		if (bDay)
		{
			for (int32 i = 0; i < 8; ++i)
			{
				const float A = i * PI / 4.f + Time * 0.2f;
				const FVector2D D(FMath::Cos(A), FMath::Sin(A));
				C->K2_DrawLine(P + D * Rs * 1.25f, P + D * Rs * 1.6f, FMath::Max(2.f, Rs * 0.12f), Sun);
			}
			ScrDisc(C, P, Rs, Sun);
		}
		else
		{
			ScrDisc(C, P, Rs, Moon);
			ScrDisc(C, P + FVector2D(Rs * 0.45f, -Rs * 0.3f), Rs * 0.85f, Bg);
		}
	};
	auto DrawCloud = [&](const FVector2D& P, float Rc, const FLinearColor& Col)
	{
		ScrDisc(C, P + FVector2D(-Rc * 0.55f, Rc * 0.15f), Rc * 0.5f, Col);
		ScrDisc(C, P + FVector2D(Rc * 0.05f, -Rc * 0.15f), Rc * 0.65f, Col);
		ScrDisc(C, P + FVector2D(Rc * 0.6f, Rc * 0.18f), Rc * 0.45f, Col);
		ScrFill(C, P + FVector2D(-Rc * 0.55f, Rc * 0.15f), FVector2D(Rc * 1.15f, Rc * 0.48f), Col);
	};
	switch (K)
	{
	case EIcon::Clear:
		DrawSun(At, R * 0.62f);
		break;
	case EIcon::Part:
		DrawSun(At + FVector2D(-R * 0.25f, -R * 0.25f), R * 0.45f);
		DrawCloud(At + FVector2D(R * 0.15f, R * 0.2f), R * 0.75f, CloudCol);
		break;
	case EIcon::Cloud:
		DrawCloud(At + FVector2D(R * 0.2f, -R * 0.2f), R * 0.6f, CloudDk);
		DrawCloud(At + FVector2D(-R * 0.05f, R * 0.12f), R * 0.85f, CloudCol);
		break;
	case EIcon::Fog:
		for (int32 i = 0; i < 4; ++i)
		{
			const float Y = At.Y - R * 0.45f + i * R * 0.3f;
			C->K2_DrawLine(FVector2D(At.X - R * 0.75f + (i % 2) * R * 0.15f, Y), FVector2D(At.X + R * 0.7f - (i % 2) * R * 0.2f, Y), R * 0.11f, CloudCol);
		}
		break;
	case EIcon::Rain:
	case EIcon::Snow:
	case EIcon::Thunder:
		DrawCloud(At + FVector2D(0.f, -R * 0.2f), R * 0.85f, K == EIcon::Thunder ? CloudDk : CloudCol);
		for (int32 i = 0; i < 3; ++i)
		{
			const FVector2D P(At.X - R * 0.45f + i * R * 0.45f, At.Y + R * 0.5f);
			if (K == EIcon::Snow) ScrDisc(C, P + FVector2D(0.f, R * 0.12f), R * 0.09f, FLinearColor::White);
			else if (K == EIcon::Rain) C->K2_DrawLine(P, P + FVector2D(-R * 0.1f, R * 0.3f), R * 0.07f, FLinearColor(0.45f, 0.75f, 1.f));
		}
		if (K == EIcon::Thunder)
		{
			const FVector2D T(At.X, At.Y + R * 0.3f);
			C->K2_DrawLine(T, T + FVector2D(-R * 0.18f, R * 0.32f), R * 0.1f, Sun);
			C->K2_DrawLine(T + FVector2D(-R * 0.18f, R * 0.32f), T + FVector2D(R * 0.05f, R * 0.32f), R * 0.1f, Sun);
			C->K2_DrawLine(T + FVector2D(R * 0.05f, R * 0.32f), T + FVector2D(-R * 0.12f, R * 0.62f), R * 0.1f, Sun);
		}
		break;
	}
}

void APlanetInfoScreen::Draw()
{
	using namespace PlanetInfoScreenDetail;
	if (!ScreenRT) return;
	UCanvas* C = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Ctx;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, ScreenRT, C, Size, Ctx);
	if (!C) return;
	const float Wd = Size.X, Ht = Size.Y;
	const FLinearColor Ink(0.92f, 0.97f, 1.f), SoftInk(0.62f, 0.78f, 0.9f), AccentInk(0.4f, 0.88f, 1.f), Dim(0.42f, 0.55f, 0.66f);

	// Background: deep blue, a little lighter at the top, faint scan lines
	for (int32 i = 0; i < 24; ++i)
	{
		const float t = i / 23.f;
		ScrFill(C, FVector2D(0.f, Ht * i / 24.f), FVector2D(Wd, Ht / 24.f + 1.f), FMath::Lerp(FLinearColor(0.04f, 0.12f, 0.22f), FLinearColor(0.015f, 0.04f, 0.09f), t));
	}
	for (float Y = 0.f; Y < Ht; Y += 4.f) ScrFill(C, FVector2D(0.f, Y), FVector2D(Wd, 1.f), FLinearColor(0.5f, 0.8f, 1.f, 0.025f));

	// ---- Top bar ----
	const FDateTime Now = BeijingNow();
	static const TCHAR* WeekDays[7] = { TEXT("星期一"), TEXT("星期二"), TEXT("星期三"), TEXT("星期四"), TEXT("星期五"), TEXT("星期六"), TEXT("星期日") };
	ScrText(C, FVector2D(44.f, 26.f), TEXT("北京"), ScrFont(30.f, true), Ink);
	ScrText(C, FVector2D(44.f + ScrMeasure(TEXT("北京"), ScrFont(30.f, true)).X + 12.f, 36.f), TEXT("实时时间与天气"), ScrFont(18.f), SoftInk);
	ScrText(C, FVector2D(Wd - 44.f, 32.f), FString::Printf(TEXT("%d年%d月%d日  %s"), Now.GetYear(), Now.GetMonth(), Now.GetDay(), WeekDays[int32(Now.GetDayOfWeek())]), ScrFont(22.f), Ink, 1.f);
	ScrFill(C, FVector2D(44.f, 82.f), FVector2D(Wd - 88.f, 2.f), FLinearColor(0.4f, 0.85f, 1.f, 0.35f));

	// ---- Left: the clock ----
	const FString HM = Now.ToString(TEXT("%H:%M"));
	const FSlateFontInfo Big = ScrFont(118.f, true);
	ScrText(C, FVector2D(40.f, 96.f), HM, Big, Ink);
	const float HMW = ScrMeasure(HM, Big).X;
	ScrText(C, FVector2D(40.f + HMW + 8.f, 164.f), Now.ToString(TEXT(":%S")), ScrFont(46.f, true), AccentInk);
	ScrText(C, FVector2D(48.f, 262.f), TEXT("北京时间 UTC+8"), ScrFont(18.f), SoftInk);
	if (W.bHave && !W.Sunrise.IsEmpty())
	{
		ScrText(C, FVector2D(48.f, 296.f), FString::Printf(TEXT("日出 %s    日落 %s"), *W.Sunrise, *W.Sunset), ScrFont(20.f), Ink);
	}

	// ---- Right: the weather now ----
	const float RX = 560.f;
	if (W.bHave)
	{
		DrawIcon(C, FVector2D(RX + 70.f, 170.f), 68.f, W.Code, W.bDay);
		const FSlateFontInfo TempF = ScrFont(84.f, true);
		const FString TStr = FString::Printf(TEXT("%.0f"), W.Temp);
		ScrText(C, FVector2D(RX + 160.f, 104.f), TStr, TempF, Ink);
		ScrText(C, FVector2D(RX + 166.f + ScrMeasure(TStr, TempF).X, 118.f), TEXT("°C"), ScrFont(30.f, true), SoftInk);
		ScrText(C, FVector2D(RX + 164.f, 212.f), CodeName(W.Code), ScrFont(28.f, true), AccentInk);
		ScrText(C, FVector2D(RX + 8.f, 262.f), FString::Printf(TEXT("体感 %s   湿度 %d%%   %s"), *ScrTemp(W.Feels), W.Humidity, *WindText(W.Wind, W.WindDir)), ScrFont(20.f), Ink);
		if (W.Pm25 >= 0.f)
		{
			FString Lvl;
			FLinearColor LvlCol;
			AirLevel(W.Pm25, Lvl, LvlCol);
			const FString Pm = FString::Printf(TEXT("PM2.5  %.0f"), W.Pm25);
			ScrText(C, FVector2D(RX + 8.f, 298.f), Pm, ScrFont(20.f), Ink);
			const float PX = RX + 8.f + ScrMeasure(Pm, ScrFont(20.f)).X + 14.f;
			const FVector2D Chip = ScrMeasure(Lvl, ScrFont(18.f, true)) + FVector2D(20.f, 6.f);
			ScrFill(C, FVector2D(PX, 298.f), Chip, LvlCol);
			ScrText(C, FVector2D(PX + 10.f, 300.f), Lvl, ScrFont(18.f, true), FLinearColor::White);
		}
	}
	else
	{
		ScrText(C, FVector2D(RX + 200.f, 180.f), Status.IsEmpty() ? FString(TEXT("正在获取北京天气…")) : Status, ScrFont(24.f), SoftInk, 0.5f);
	}

	// ---- Bottom: three days ----
	const float CardY = 350.f, CardH = 168.f, Gap = 16.f;
	const float CardW = (Wd - 88.f - 2.f * Gap) / 3.f;
	static const TCHAR* DayNames[3] = { TEXT("今天"), TEXT("明天"), TEXT("后天") };
	for (int32 d = 0; d < 3; ++d)
	{
		const float X = 44.f + d * (CardW + Gap);
		ScrFill(C, FVector2D(X, CardY), FVector2D(CardW, CardH), FLinearColor(0.4f, 0.75f, 1.f, 0.08f));
		ScrFill(C, FVector2D(X, CardY), FVector2D(CardW, 2.f), FLinearColor(0.4f, 0.85f, 1.f, 0.4f));
		const FDateTime Day = Now + FTimespan::FromDays(d);
		ScrText(C, FVector2D(X + 20.f, CardY + 16.f), DayNames[d], ScrFont(22.f, true), Ink);
		ScrText(C, FVector2D(X + 20.f + ScrMeasure(DayNames[d], ScrFont(22.f, true)).X + 10.f, CardY + 22.f), FString::Printf(TEXT("%d/%d"), Day.GetMonth(), Day.GetDay()), ScrFont(16.f), Dim);
		if (W.bHave && W.Days[d].Code >= 0)
		{
			DrawIcon(C, FVector2D(X + 58.f, CardY + 108.f), 36.f, W.Days[d].Code, true);
			ScrText(C, FVector2D(X + 112.f, CardY + 70.f), CodeName(W.Days[d].Code), ScrFont(22.f), AccentInk);
			ScrText(C, FVector2D(X + 112.f, CardY + 106.f), FString::Printf(TEXT("%s / %s"), *ScrTemp(W.Days[d].Min), *ScrTemp(W.Days[d].Max)), ScrFont(26.f, true), Ink);
		}
		else
		{
			ScrText(C, FVector2D(X + CardW * 0.5f, CardY + 90.f), TEXT("—"), ScrFont(26.f), Dim, 0.5f);
		}
	}

	// ---- Footer ----
	FString Foot;
	if (W.bHave) Foot = FString::Printf(TEXT("天气更新于 %s · 数据来自 Open-Meteo"), *W.FetchedBeijing.ToString(TEXT("%H:%M")));
	if (!Status.IsEmpty() && W.bHave) Foot += TEXT(" · ") + Status;
	if (!Foot.IsEmpty()) ScrText(C, FVector2D(Wd - 44.f, Ht - 34.f), Foot, ScrFont(14.f), bFailed ? FLinearColor(1.f, 0.7f, 0.5f) : Dim, 1.f);

	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Ctx);
}

FString APlanetInfoScreen::Describe() const
{
	using namespace PlanetInfoScreenDetail;
	FString S = FString::Printf(TEXT("北京 %s"), *BeijingNow().ToString(TEXT("%Y-%m-%d %H:%M:%S")));
	if (W.bHave) S += FString::Printf(TEXT(" · %.1f°C %s · 体感 %.0f°C · 湿度 %d%% · %s"), W.Temp, CodeName(W.Code), W.Feels, W.Humidity, *WindText(W.Wind, W.WindDir));
	if (W.Pm25 >= 0.f)
	{
		FString Lvl;
		FLinearColor Col;
		AirLevel(W.Pm25, Lvl, Col);
		S += FString::Printf(TEXT(" · PM2.5 %.0f %s"), W.Pm25, *Lvl);
	}
	if (!Status.IsEmpty()) S += TEXT(" · ") + Status;
	return S;
}

// ------------------------------------------------------------------------------------------
// Beside the front door, a few steps to the left of the path, turned towards whoever walks up
// ------------------------------------------------------------------------------------------

void APlanetWorld::SpawnInfoScreen()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !bHasHome) return;
	const FTransform House = GetHouseXf();
	const FVector Local(700.f, -560.f, 0.f);
	const FVector Approx = House.TransformPosition(Local);
	const FVector Up = (Approx - GetActorLocation()).GetSafeNormal();
	FVector Ground = GetSurfacePoint(Up);
	// Stand on whatever is there (a paved path, a step)
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(PlanetInfoScreenSpot), false);
	if (World->LineTraceSingleByChannel(Hit, Ground + Up * 300.f, Ground - Up * 300.f, ECC_Visibility, Q)) Ground = Hit.ImpactPoint;
	const FVector Face = FVector::VectorPlaneProject(House.TransformVectorNoScale(FVector(1.f, 0.55f, 0.f)), Up).GetSafeNormal();
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	P.ObjectFlags |= RF_Transient;
	const FTransform Xf(FRotationMatrix::MakeFromXZ(Face, Up).Rotator(), Ground);
	if (APlanetInfoScreen* S = World->SpawnActor<APlanetInfoScreen>(APlanetInfoScreen::StaticClass(), Xf, P))
	{
		S->Init(this, Xf);
		HomeInteractables.Add(S);
	}
}
