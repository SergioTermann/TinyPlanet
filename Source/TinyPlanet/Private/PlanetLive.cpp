// The live room: everyone on the same planet at the same time (its owner and the visitors they approved).
//
// Each player sends where they are and how they stand eight times a second (PlanetOnline::LiveUpdate) and gets the
// others back. The others show up as the same body as the player's own, driven from the network instead of the
// keyboard: the same joints are posed (so walking, swimming, sitting, riding and gliding all look right), and a
// driver gets a stand-in of their vehicle. Snapshots are played 0.2 s behind the sender's clock, between the two
// that bracket that moment, so uneven arrival never shows as stutter. Chat lines come back with the same answers.
#include "PlanetCharacter.h"
#include "EngineUtils.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "PlanetAudio.h"
#include "PlanetBalloon.h"
#include "PlanetBike.h"
#include "PlanetBoat.h"
#include "PlanetCar.h"
#include "PlanetMovementComponent.h"
#include "PlanetOnline.h"
#include "PlanetPlane.h"
#include "PlanetPlayerController.h"
#include "PlanetSub.h"
#include "PlanetUser.h"
#include "PlanetWorld.h"
#include "PlanetVehicle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace PlanetLiveDetail
{
	constexpr double LiveInterval = 0.125;   // eight updates a second
	constexpr double LiveDelay = 0.2;        // others are shown this far behind their own clock
	constexpr int32 LiveMaxOthers = 8;
	constexpr double LiveBubbleSeconds = 6.0;

	/** Comma-separated numbers: positions to 0.1 cm (bFine = false), rotations to 4 places. */
	FString LiveNums(std::initializer_list<double> V, bool bFine)
	{
		FString Out;
		for (double D : V)
		{
			if (!Out.IsEmpty()) Out += TEXT(",");
			Out += bFine ? FString::Printf(TEXT("%.4f"), D) : FString::Printf(TEXT("%.1f"), D);
		}
		return Out;
	}

	/** "x,y,z,qx,qy,qz,qw" for a transform (cm to 0.1, rotation to 4 places). */
	FString LiveXfStr(const FTransform& T)
	{
		const FVector L = T.GetLocation();
		const FQuat Q = T.GetRotation();
		return LiveNums({ L.X, L.Y, L.Z }, false) + TEXT(",") + LiveNums({ Q.X, Q.Y, Q.Z, Q.W }, true);
	}

	FString LiveQuatStr(const FQuat& Q) { return LiveNums({ Q.X, Q.Y, Q.Z, Q.W }, true); }

	bool LiveParseNums(const FString& S, TArray<double>& Out, int32 Want)
	{
		TArray<FString> Parts;
		S.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() < Want) return false;
		Out.Reset(Parts.Num());
		for (const FString& P : Parts) Out.Add(FCString::Atod(*P));
		return true;
	}

	FTransform LiveXfFrom(const TArray<double>& N, int32 At)
	{
		FQuat Q(N[At + 3], N[At + 4], N[At + 5], N[At + 6]);
		Q.Normalize();
		return FTransform(Q, FVector(N[At], N[At + 1], N[At + 2]));
	}

	FQuat LiveQuatFrom(const TArray<double>& N, int32 At)
	{
		FQuat Q(N[At], N[At + 1], N[At + 2], N[At + 3]);
		Q.Normalize();
		return Q;
	}

	FTransform LiveBlend(const FTransform& A, const FTransform& B, float T)
	{
		return FTransform(FQuat::Slerp(A.GetRotation(), B.GetRotation(), T), FMath::Lerp(A.GetLocation(), B.GetLocation(), T));
	}

	UClass* LiveVehicleClass(const FString& Noun)
	{
		if (Noun == TEXT("car")) return APlanetCar::StaticClass();
		if (Noun == TEXT("boat")) return APlanetBoat::StaticClass();
		if (Noun == TEXT("bike")) return APlanetBike::StaticClass();
		if (Noun == TEXT("balloon")) return APlanetBalloon::StaticClass();
		if (Noun == TEXT("plane")) return APlanetPlane::StaticClass();
		if (Noun == TEXT("sub")) return APlanetSub::StaticClass();
		return nullptr;
	}

	const TCHAR* LiveQuickLines[] = { TEXT("你好呀"), TEXT("跟我来"), TEXT("看这里"), TEXT("等等我"), TEXT("哈哈哈"), TEXT("再见") };

	struct FLiveEmote { const TCHAR* Word; const TCHAR* En; const TCHAR* Did; float Seconds; };
	const FLiveEmote LiveEmotes[] =
	{
		{ TEXT("挥手"), TEXT("wave"),  TEXT("挥了挥手"), 2.6f },
		{ TEXT("鼓掌"), TEXT("clap"),  TEXT("鼓起了掌"), 2.4f },
		{ TEXT("比心"), TEXT("heart"), TEXT("比了个心"), 2.8f },
		{ TEXT("鞠躬"), TEXT("bow"),   TEXT("鞠了个躬"), 2.4f },
		{ TEXT("跳舞"), TEXT("dance"), TEXT("跳起了舞"), 6.0f },
	};
	constexpr float LiveGreetDistance = 600.f;   // this close, the other one gets pointed out (once in a while)

	// What the others cost the game thread (their posing and skinning), averaged each second
	double LiveCostAcc = 0.0, LiveCostMs = 0.0, LiveCostSince = 0.0;
	int32 LiveCostFrames = 0;
	struct FLiveCostScope
	{
		double T0 = FPlatformTime::Seconds();
		~FLiveCostScope() { LiveCostAcc += FPlatformTime::Seconds() - T0; }
	};
}

using namespace PlanetLiveDetail;

// ------------------------------------------------------------------------------------------
// This player's side: the room, the updates, the others
// ------------------------------------------------------------------------------------------

TArray<USceneComponent*> APlanetCharacter::LiveJoints() const
{
	return { LegL, LegR, KneeL, KneeR, AnkleL, AnkleR, ArmL, ArmR, ElbowL, ElbowR };
}

FString APlanetCharacter::LiveDoingNow() const
{
	if (IsOnRocket()) return TEXT("坐火箭");
	if (DrivenCar) return FString::Printf(TEXT("%s中"), DrivenCar->GetEnterVerb());
	if (bSwimming) return TEXT("游泳");
	if (IsFlyingMode()) return TEXT("飞行");
	if (GlideBlend > 0.5f) return TEXT("滑翔");
	if (Seat.IsValid()) return TEXT("坐着");
	const UCharacterMovementComponent* M = GetCharacterMovement();
	if (M && M->IsFalling()) return TEXT("在空中");
	const float V = M ? FVector::VectorPlaneProject(M->Velocity, -M->GetGravityDirection()).Size() : 0.f;
	return V > WalkSpeed * 1.1f ? TEXT("跑步") : V > 30.f ? TEXT("走路") : TEXT("站着");
}

TSharedPtr<FJsonObject> APlanetCharacter::CaptureLiveState() const
{
	TSharedPtr<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetNumberField(TEXT("t"), FPlatformTime::Seconds());
	J->SetStringField(TEXT("a"), LiveXfStr(GetActorTransform()));
	if (VisualRoot) J->SetStringField(TEXT("v"), LiveXfStr(VisualRoot->GetRelativeTransform()));
	if (BodyPivot) J->SetStringField(TEXT("b"), LiveXfStr(BodyPivot->GetRelativeTransform()));
	if (HeadPivot) J->SetStringField(TEXT("h"), LiveXfStr(HeadPivot->GetRelativeTransform()));
	FString Js;
	for (const USceneComponent* Jt : LiveJoints())
	{
		if (!Js.IsEmpty()) Js += TEXT(",");
		Js += LiveQuatStr(Jt ? Jt->GetRelativeRotation().Quaternion() : FQuat::Identity);
	}
	J->SetStringField(TEXT("j"), Js);
	J->SetNumberField(TEXT("g"), FMath::RoundToFloat(GlideBlend * 100.f) / 100.f);
	bool bFlame = false;
	for (const UStaticMeshComponent* F : Flames) bFlame |= F && F->IsVisible();
	J->SetNumberField(TEXT("f"), bFlame ? 1 : 0);
	J->SetNumberField(TEXT("x"), VisualRoot && !VisualRoot->IsVisible() ? 1 : 0);
	J->SetStringField(TEXT("d"), LiveDoingNow());
	if (DrivenCar)
	{
		J->SetStringField(TEXT("vn"), DrivenCar->GetNoun());
		J->SetStringField(TEXT("vx"), LiveXfStr(DrivenCar->GetActorTransform()));
	}
	return J;
}

void APlanetCharacter::TickLive(float DeltaSeconds)
{
	const double Now = FPlatformTime::Seconds();
	++LiveCostFrames;
	if (Now - LiveCostSince >= 1.0)
	{
		LiveCostMs = LiveCostFrames > 0 ? LiveCostAcc * 1000.0 / LiveCostFrames : 0.0;
		LiveCostAcc = 0.0;
		LiveCostFrames = 0;
		LiveCostSince = Now;
	}
	LiveChatCooldown = FMath::Max(0.f, LiveChatCooldown - DeltaSeconds);
	TickLiveChat();

	// Which room: the planet I am visiting, or my own current planet
	FString Owner, Pid;
	if (PlanetOnline::IsSignedIn() && !IsLoginOpen())
	{
		if (PlanetUser::IsVisiting())
		{
			const PlanetUser::FVisit V = PlanetUser::GetVisit();
			Owner = V.Owner;
			Pid = V.Pid;
		}
		else
		{
			Owner = PlanetOnline::GetName();
			Pid = PlanetUser::CurrentPlanet().Id;
		}
	}
	if (Owner != LiveOwner || Pid != LivePid)
	{
		const bool bWasIn = !LiveOwner.IsEmpty();
		ClearLive(bWasIn && Owner.IsEmpty());
		LiveOwner = Owner;
		LivePid = Pid;
		LiveChatAfter = -1;
		LiveChat.Reset();
		LiveNext = 0.0;
		LiveFails = 0;
		bLiveIn = false;
		LiveEditsAt = -1.0;
		LiveGreeted.Reset();
		if (!LiveFollow.IsEmpty()) FollowLive(FString());
	}
	if (LiveOwner.IsEmpty() || LivePid.IsEmpty()) return;
	TickLiveFollow(DeltaSeconds);

	// Someone just came close: point them out (and how to say hello), once in a while per person
	for (const auto& KV : LiveAvatars)
	{
		const APlanetCharacter* A = KV.Value.Get();
		if (!IsValid(A) || A->LiveHidden || FVector::DistSquared(A->GetActorLocation(), GetActorLocation()) > FMath::Square(LiveGreetDistance)) continue;
		double& When = LiveGreeted.FindOrAdd(KV.Key, -1000.0);
		if (Now - When > 180.0)
		{
			AddLiveLine(FString(), APlanetPlayerController::IsTouchUI()
				? FString::Printf(TEXT("%s 在你旁边 · 菜单 → 聊天 →「挥手」"), *KV.Key)
				: FString::Printf(TEXT("%s 在你旁边 · 回车 →「挥手」打招呼"), *KV.Key));
		}
		When = Now;
	}

	// The others froze (no answer for a while): take them away rather than leave statues
	if (bLiveIn && Now - LiveLastOk > 8.0)
	{
		ClearLive(false);
		bLiveIn = false;
		AddLiveLine(FString(), TEXT("和服务器断开了，正在重连…"));
	}

	if (bLiveBusy || Now < LiveNext) return;
	bLiveBusy = true;
	LiveNext = Now + LiveInterval;
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	const FString ForOwner = LiveOwner, ForPid = LivePid;
	PlanetOnline::LiveUpdate(LiveOwner, LivePid, CaptureLiveState(), LiveChatAfter, [WeakMe, ForOwner, ForPid](const PlanetOnline::FResult& R)
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me) return;
		Me->bLiveBusy = false;
		if (Me->LiveOwner != ForOwner || Me->LivePid != ForPid) return;   // moved on meanwhile
		const double T = FPlatformTime::Seconds();
		if (!R.bOk)
		{
			++Me->LiveFails;
			if (R.Code == 403)
			{
				// No longer allowed here (the owner took the yes back): say so once, try again much later
				if (Me->bLiveIn || Me->LiveFails == 1) Me->Toast(TEXT("主人没让你进TA的联机房间（或者把同意收回了），别人看不到你了"));
				Me->ClearLive(false);
				Me->bLiveIn = false;
				Me->LiveNext = T + 20.0;
			}
			else
			{
				// Server gone or network trouble: back off a little, quietly
				Me->LiveNext = T + FMath::Min(1.0 * Me->LiveFails, 5.0);
			}
			return;
		}
		const bool bJoined = !Me->bLiveIn;
		Me->LiveFails = 0;
		Me->LiveLastOk = T;
		Me->bLiveIn = true;
		if (bJoined && Me->LiveChatAfter >= 0) Me->AddLiveLine(FString(), TEXT("重新连上了"));
		Me->ApplyLiveAnswer(R.Json);
	});
}

void APlanetCharacter::ApplyLiveAnswer(const TSharedPtr<FJsonObject>& J)
{
	if (!J.IsValid()) return;
	J->TryGetStringField(TEXT("room"), LiveRoomName);
	UWorld* World = GetWorld();
	if (!World) return;
	const FString MyName = PlanetOnline::GetName();

	// ---- The others ----
	TSet<FString> Here;
	const TArray<TSharedPtr<FJsonValue>>* Players = nullptr;
	if (J->TryGetArrayField(TEXT("players"), Players))
	{
		for (const TSharedPtr<FJsonValue>& V : *Players)
		{
			const TSharedPtr<FJsonObject>* P = nullptr;
			if (!V.IsValid() || !V->TryGetObject(P)) continue;
			FString Name;
			(*P)->TryGetStringField(TEXT("name"), Name);
			const TSharedPtr<FJsonObject>* State = nullptr;
			if (Name.IsEmpty() || Name == MyName || !(*P)->TryGetObjectField(TEXT("state"), State)) continue;
			Here.Add(Name);
			TObjectPtr<APlanetCharacter>* Found = LiveAvatars.Find(Name);
			APlanetCharacter* A = Found ? Found->Get() : nullptr;
			if (!IsValid(A))
			{
				if (LiveAvatars.Num() >= LiveMaxOthers) continue;
				TArray<double> N;
				FString Xs;
				if (!(*State)->TryGetStringField(TEXT("a"), Xs) || !LiveParseNums(Xs, N, 7)) continue;
				const FTransform At = LiveXfFrom(N, 0);
				FActorSpawnParameters SP;
				SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				SP.bDeferConstruction = true;
				A = World->SpawnActor<APlanetCharacter>(GetClass(), At, SP);
				if (!A) continue;
				A->bLiveRemote = true;
				A->LiveName = Name;
				A->FinishSpawning(At);
				LiveAvatars.Add(Name, A);
				LivePuff(At.GetLocation());
				if (bLiveIn) AddLiveLine(FString(), FString::Printf(TEXT("%s 来了"), *Name));
				Toast(FString::Printf(TEXT("%s 来到了这颗星球"), *Name));
				PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.35f);
			}
			A->PushLiveSnap(*State);
		}
	}
	for (auto It = LiveAvatars.CreateIterator(); It; ++It)
	{
		if (Here.Contains(It.Key()) && IsValid(It.Value().Get())) continue;
		if (APlanetCharacter* Gone = It.Value().Get(); IsValid(Gone))
		{
			LivePuff(Gone->GetActorLocation());
			Gone->Destroy();
		}
		AddLiveLine(FString(), FString::Printf(TEXT("%s 走了"), *It.Key()));
		It.RemoveCurrent();
	}

	// ---- Chat ----
	const TArray<TSharedPtr<FJsonValue>>* Lines = nullptr;
	if (J->TryGetArrayField(TEXT("chat"), Lines))
	{
		for (const TSharedPtr<FJsonValue>& V : *Lines)
		{
			const TSharedPtr<FJsonObject>* L = nullptr;
			if (!V.IsValid() || !V->TryGetObject(L)) continue;
			int64 Id = 0;
			FString Who, Said;
			(*L)->TryGetNumberField(TEXT("id"), Id);
			(*L)->TryGetStringField(TEXT("name"), Who);
			(*L)->TryGetStringField(TEXT("text"), Said);
			if (Id <= LiveChatAfter && LiveChatAfter >= 0) continue;
			const bool bOld = LiveChatAfter < 0;   // what was said before I came: no bubbles, no sound
			bool bAtMe = false;
			const FString Emote = LiveEmoteLine(Who, Said, &bAtMe);
			if (!Emote.IsEmpty())
			{
				// "/挥手 名字": a gesture, not words (the body shows it; here just a line, and a word if it was for me)
				AddLiveLine(FString(), Emote);
				if (!bOld && bAtMe)
				{
					Toast(Emote);
					PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.4f);
				}
				LiveChatAfter = FMath::Max(LiveChatAfter, Id);
				continue;
			}
			if (Said.StartsWith(TEXT("/"))) { LiveChatAfter = FMath::Max(LiveChatAfter, Id); continue; }
			AddLiveLine(Who, Said, Who == MyName);
			if (!bOld)
			{
				if (Who == MyName) { LiveBubble = Said; LiveBubbleTime = FPlatformTime::Seconds(); }
				else if (TObjectPtr<APlanetCharacter>* F = LiveAvatars.Find(Who); F && IsValid(F->Get()))
				{
					(*F)->LiveBubble = Said;
					(*F)->LiveBubbleTime = FPlatformTime::Seconds();
					PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.25f);
				}
			}
			LiveChatAfter = FMath::Max(LiveChatAfter, Id);
		}
	}
	int64 Last = 0;
	if (J->TryGetNumberField(TEXT("chat_last"), Last)) LiveChatAfter = FMath::Max(LiveChatAfter, Last);

	// ---- The owner changed the planet (a wish came true): a visitor fetches it again and sees it happen ----
	double EditsAt = 0.0;
	if (J->TryGetNumberField(TEXT("edits_at"), EditsAt))
	{
		const bool bChanged = LiveEditsAt >= 0.0 && EditsAt > LiveEditsAt + 1e-3;
		if (!bLiveFetching) LiveEditsAt = EditsAt;
		if (bChanged && !bLiveFetching && PlanetUser::IsVisiting())
		{
			bLiveFetching = true;
			TWeakObjectPtr<APlanetCharacter> WeakMe = this;
			const FString ForOwner = LiveOwner, ForPid = LivePid;
			PlanetOnline::Download(ForOwner, ForPid, [WeakMe, ForOwner, ForPid](bool bOk, const FString& Why, const PlanetUser::FVisit& V)
			{
				APlanetCharacter* Me = WeakMe.Get();
				if (!Me) return;
				Me->bLiveFetching = false;
				const PlanetUser::FVisit Now = PlanetUser::GetVisit();
				if (!bOk || !PlanetUser::IsVisiting() || Now.Owner != ForOwner || Now.Pid != ForPid) return;
				APlanetWorld* P = Me->GetPlanetMovement() ? Me->GetPlanetMovement()->GetHomePlanet() : nullptr;
				if (!P) return;
				P->GodReloadLive();
				const FString Said = P->GodLastSaid();
				const FString Line = Said.IsEmpty() ? FString::Printf(TEXT("%s 刚改了这颗星球"), *ForOwner)
					: FString::Printf(TEXT("%s 许了个愿：「%s」"), *ForOwner, *Said.Left(40));
				Me->AddLiveLine(FString(), Line);
				Me->Toast(Line);
			});
		}
	}
}

FString APlanetCharacter::LiveEmoteLine(const FString& Who, const FString& Said, bool* bAtMe) const
{
	if (bAtMe) *bAtMe = false;
	if (!Said.StartsWith(TEXT("/"))) return FString();
	FString Word = Said.Mid(1), Target;
	Word.Split(TEXT(" "), &Word, &Target);
	const int32 Idx = FindLiveEmote(Word.TrimStartAndEnd());
	if (Idx == INDEX_NONE) return FString();
	Target.TrimStartAndEndInline();
	const FString MyName = PlanetOnline::GetName();
	const TCHAR* Did = LiveEmotes[Idx].Did;
	if (Target.IsEmpty()) return FString::Printf(TEXT("%s %s"), *Who, Did);
	if (Target == MyName && Who != MyName)
	{
		if (bAtMe) *bAtMe = true;
		return FString::Printf(TEXT("%s 对你%s"), *Who, Did);
	}
	return FString::Printf(TEXT("%s 对 %s %s"), *Who, *Target, Did);
}

void APlanetCharacter::AddLiveLine(const FString& Who, const FString& Said, bool bMine)
{
	FLiveChatLine L;
	L.Name = Who;
	L.Text = Said;
	L.bMine = bMine;
	L.bSystem = Who.IsEmpty();
	L.Time = FPlatformTime::Seconds();
	LiveChat.Add(L);
	if (LiveChat.Num() > 40) LiveChat.RemoveAt(0, LiveChat.Num() - 40);
}

void APlanetCharacter::LivePuff(const FVector& Where)
{
	const FVector LUp = (Where - (GetPlanetMovement() && GetPlanetMovement()->GetPlanet() ? GetPlanetMovement()->GetPlanet()->GetPlanetCenter() : FVector::ZeroVector)).GetSafeNormal();
	for (int32 i = 0; i < 14; ++i)
	{
		SpawnPuff(Where + FMath::VRand() * 30.f, FMath::VRand() * FMath::FRandRange(40.f, 140.f) + LUp * 60.f,
			10.f, 34.f, 0.9f, 0.35f, FLinearColor(0.95f, 0.93f, 1.f), 0.f);
	}
}

void APlanetCharacter::ClearLive(bool bTellServer)
{
	for (auto& KV : LiveAvatars)
	{
		if (APlanetCharacter* A = KV.Value.Get(); IsValid(A)) A->Destroy();
	}
	LiveAvatars.Reset();
	if (bTellServer) PlanetOnline::LiveLeave();
}

void APlanetCharacter::GetLivePlayers(TArray<FLivePlayer>& Out) const
{
	Out.Reset();
	const double Now = FPlatformTime::Seconds();
	for (const auto& KV : LiveAvatars)
	{
		const APlanetCharacter* A = KV.Value.Get();
		if (!IsValid(A)) continue;
		FLivePlayer P;
		P.Name = KV.Key;
		P.Body = A;
		P.Feet = A->GetActorLocation() - A->GetActorUpVector() * 90.f;
		P.Head = A->LiveGhost && A->LiveHidden ? A->LiveGhost->GetActorLocation() + A->LiveGhost->GetActorUpVector() * 260.f
			: A->GetActorLocation() + A->GetActorUpVector() * 115.f;
		P.Distance = FVector::Dist(GetActorLocation(), A->GetActorLocation()) / 100.f;
		P.Doing = A->LiveDoing;
		P.Vehicle = A->LiveGhostNoun;
		P.Age = Now - A->LiveLastSnap;
		if (Now - A->LiveBubbleTime < LiveBubbleSeconds)
		{
			P.Bubble = A->LiveBubble;
			P.BubbleAlpha = FMath::Clamp(float(LiveBubbleSeconds - (Now - A->LiveBubbleTime)), 0.f, 1.f);
		}
		Out.Add(P);
	}
	// What I said shows over my own head too
	if (Now - LiveBubbleTime < LiveBubbleSeconds)
	{
		FLivePlayer P;
		P.bMe = true;
		P.Body = this;
		P.Head = GetActorLocation() + GetActorUpVector() * 115.f;
		P.Bubble = LiveBubble;
		P.BubbleAlpha = FMath::Clamp(float(LiveBubbleSeconds - (Now - LiveBubbleTime)), 0.f, 1.f);
		Out.Add(P);
	}
}

APlanetCharacter* APlanetCharacter::FindLivePlayer(const FString& Name) const
{
	const TObjectPtr<APlanetCharacter>* F = LiveAvatars.Find(Name);
	return F && IsValid(F->Get()) ? F->Get() : nullptr;
}

int32 APlanetCharacter::GetLiveState() const
{
	if (LiveOwner.IsEmpty()) return 0;
	return bLiveIn ? 2 : 1;
}

void APlanetCharacter::SayLive(const FString& Text)
{
	FString Said = Text.TrimStartAndEnd();
	if (Said.IsEmpty()) return;
	if (Said.StartsWith(TEXT("／"))) Said = TEXT("/") + Said.Mid(1);
	if (Said.StartsWith(TEXT("/")))
	{
		// Commands: /挥手 /鼓掌 /比心 /鞠躬 /跳舞, /跟着 名字, /去找 名字, /停
		FString Word = Said.Mid(1), Arg;
		Word.Split(TEXT(" "), &Word, &Arg);
		Word.TrimStartAndEndInline();
		Arg.TrimStartAndEndInline();
		const int32 E = FindLiveEmote(Word);
		if (E != INDEX_NONE) { StartEmote(E, true); return; }
		auto Nearest = [this]() -> FString
		{
			FString Best;
			float BestD = TNumericLimits<float>::Max();
			for (const auto& KV : LiveAvatars)
			{
				if (!IsValid(KV.Value.Get())) continue;
				const float D = FVector::DistSquared(KV.Value->GetActorLocation(), GetActorLocation());
				if (D < BestD) { BestD = D; Best = KV.Key; }
			}
			return Best;
		};
		if (Word == TEXT("跟着") || Word == TEXT("跟") || Word == TEXT("follow")) { FollowLive(Arg.IsEmpty() ? Nearest() : Arg); return; }
		if (Word == TEXT("去找") || Word == TEXT("找") || Word == TEXT("goto")) { GoToLivePlayer(Arg.IsEmpty() ? Nearest() : Arg); return; }
		if (Word == TEXT("停") || Word == TEXT("stop")) { FollowLive(FString()); EmoteIdx = -1; return; }
		Toast(TEXT("可以打：/挥手 /鼓掌 /比心 /鞠躬 /跳舞，/跟着 名字，/去找 名字，/停"));
		return;
	}
	SendLiveSay(Said);
}

void APlanetCharacter::SendLiveSay(const FString& Said)
{
	if (LiveOwner.IsEmpty())
	{
		Toast(TEXT("还没联机：在 星球（I）里联机后，同一颗星球上的人才看得到你说的话"));
		return;
	}
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	PlanetOnline::LiveSay(LiveOwner, LivePid, Said, [WeakMe](const PlanetOnline::FResult& R)
	{
		APlanetCharacter* Me = WeakMe.Get();
		if (!Me) return;
		if (!R.bOk) Me->Toast(R.Error.IsEmpty() ? FString(TEXT("没发出去，稍后再试")) : R.Error);
		else Me->LiveNext = 0.0;   // fetch it back right away (the line, and the bubble over my head)
	});
}

// ------------------------------------------------------------------------------------------
// Emotes, finding someone, following them
// ------------------------------------------------------------------------------------------

int32 APlanetCharacter::NumLiveEmotes() { return UE_ARRAY_COUNT(LiveEmotes); }

const TCHAR* APlanetCharacter::LiveEmoteWord(int32 Idx)
{
	return Idx >= 0 && Idx < NumLiveEmotes() ? LiveEmotes[Idx].Word : TEXT("");
}

int32 APlanetCharacter::FindLiveEmote(const FString& Word)
{
	for (int32 i = 0; i < NumLiveEmotes(); ++i)
	{
		if (Word == LiveEmotes[i].Word || Word.Equals(LiveEmotes[i].En, ESearchCase::IgnoreCase)) return i;
	}
	return INDEX_NONE;
}

bool APlanetCharacter::StartEmote(int32 Idx, bool bTell)
{
	if (Idx < 0 || Idx >= NumLiveEmotes() || bLiveRemote) return false;
	const UCharacterMovementComponent* M = GetCharacterMovement();
	if (DrivenCar || bSwimming || Seat.IsValid() || IsFlyingMode() || bClimbing || IsOnRocket() || Board.IsValid() || (M && M->IsFalling()))
	{
		Toast(TEXT("现在做不了这个动作：先站稳（下车、上岸、站起来）"));
		return false;
	}
	// Turn to whoever is closest (within a few steps): that is who it is for
	FString At;
	FVector Face = FVector::ZeroVector;
	float Best = FMath::Square(900.f);
	for (const auto& KV : LiveAvatars)
	{
		const APlanetCharacter* A = KV.Value.Get();
		if (!IsValid(A) || A->LiveHidden) continue;
		const float D = FVector::DistSquared(A->GetActorLocation(), GetActorLocation());
		if (D < Best) { Best = D; At = KV.Key; Face = A->GetActorLocation(); }
	}
	if (!At.IsEmpty())
	{
		const FVector Up = M ? -M->GetGravityDirection() : GetActorUpVector();
		const FVector F = FVector::VectorPlaneProject(Face - GetActorLocation(), Up).GetSafeNormal();
		if (!F.IsNearlyZero()) SetActorRotation(FRotationMatrix::MakeFromXZ(F, Up).Rotator());
	}
	EmoteIdx = Idx;
	EmoteTime = 0.f;
	if (bTell && !LiveOwner.IsEmpty()) SendLiveSay(FString::Printf(TEXT("/%s%s%s"), LiveEmotes[Idx].Word, At.IsEmpty() ? TEXT("") : TEXT(" "), *At));
	return true;
}

void APlanetCharacter::PoseEmote(float DeltaSeconds, float GroundSpeed, bool bAir)
{
	if (EmoteIdx < 0) return;
	const float Dur = LiveEmotes[EmoteIdx].Seconds;
	EmoteTime += DeltaSeconds;
	if (EmoteTime >= Dur || GroundSpeed > 80.f || bAir || DrivenCar || bSwimming || Seat.IsValid())
	{
		EmoteIdx = -1;
		return;
	}
	const float T = EmoteTime;
	const float W = FMath::SmoothStep(0.f, 0.25f, T) * (1.f - FMath::SmoothStep(Dur - 0.3f, Dur, T));
	auto Set = [W](USceneComponent* C, const FRotator& R)
	{
		if (C) C->SetRelativeRotation(FQuat::Slerp(C->GetRelativeRotation().Quaternion(), R.Quaternion(), W));
	};
	switch (EmoteIdx)
	{
	case 0:   // 挥手: the right hand up, waving
	{
		const float S = FMath::Sin(T * 9.f);
		Set(ArmR, FRotator(138.f, 0.f, 22.f + 18.f * S));
		Set(ElbowR, FRotator(28.f + 18.f * FMath::Sin(T * 9.f + 1.f), 0.f, 0.f));
		Set(HeadPivot, FRotator(4.f, 0.f, 6.f));
		break;
	}
	case 1:   // 鼓掌: both hands in front, meeting again and again
	{
		const float S = 0.5f + 0.5f * FMath::Sin(T * 15.f);
		Set(ArmL, FRotator(62.f, 0.f, 4.f + 18.f * S));
		Set(ArmR, FRotator(62.f, 0.f, -(4.f + 18.f * S)));
		Set(ElbowL, FRotator(45.f, 0.f, 0.f));
		Set(ElbowR, FRotator(45.f, 0.f, 0.f));
		break;
	}
	case 2:   // 比心: both hands meet in front of the chest, swaying a little
	{
		const float Sway = FMath::Sin(T * 3.f) * 6.f;
		Set(ArmL, FRotator(38.f, 0.f, 20.f));
		Set(ArmR, FRotator(38.f, 0.f, -20.f));
		Set(ElbowL, FRotator(100.f, 0.f, 0.f));
		Set(ElbowR, FRotator(100.f, 0.f, 0.f));
		Set(BodyPivot, FRotator(0.f, 0.f, Sway));
		Set(HeadPivot, FRotator(0.f, 0.f, -Sway * 1.5f));
		break;
	}
	case 3:   // 鞠躬: bend at the hips and come back up
	{
		const float Bend = 48.f * FMath::SmoothStep(0.15f, 0.7f, T) * (1.f - FMath::SmoothStep(1.5f, 2.1f, T));
		Set(BodyPivot, FRotator(-Bend, 0.f, 0.f));
		Set(LegL, FRotator(Bend, 0.f, 0.f));
		Set(LegR, FRotator(Bend, 0.f, 0.f));
		Set(ArmL, FRotator(Bend * 0.3f, 0.f, -4.f));
		Set(ArmR, FRotator(Bend * 0.3f, 0.f, 4.f));
		Set(HeadPivot, FRotator(-Bend * 0.25f, 0.f, 0.f));
		break;
	}
	default:  // 跳舞: arms pumping in turn, knees bouncing, hips swinging
	{
		const float Ph = T * 6.5f;
		const float S = FMath::Sin(Ph);
		Set(ArmL, FRotator(80.f + 45.f * S, 0.f, -35.f));
		Set(ArmR, FRotator(80.f - 45.f * S, 0.f, 35.f));
		Set(ElbowL, FRotator(55.f, 0.f, 0.f));
		Set(ElbowR, FRotator(55.f, 0.f, 0.f));
		Set(LegL, FRotator(14.f * FMath::Max(S, 0.f), 0.f, 0.f));
		Set(LegR, FRotator(14.f * FMath::Max(-S, 0.f), 0.f, 0.f));
		Set(KneeL, FRotator(-30.f * FMath::Max(S, 0.f), 0.f, 0.f));
		Set(KneeR, FRotator(-30.f * FMath::Max(-S, 0.f), 0.f, 0.f));
		Set(BodyPivot, FRotator(-4.f, 16.f * FMath::Sin(Ph * 0.5f), 7.f * S));
		Set(HeadPivot, FRotator(0.f, 0.f, -9.f * S));
		if (BodyPivot) BodyPivot->AddRelativeLocation(FVector(0.f, 0.f, -5.f * FMath::Abs(S) * W));
		break;
	}
	}
}

bool APlanetCharacter::GoToLivePlayer(const FString& Name)
{
	APlanetCharacter* A = Name.IsEmpty() ? nullptr : FindLivePlayer(Name);
	UPlanetMovementComponent* M = GetPlanetMovement();
	APlanetWorld* P = M ? M->GetPlanet() : nullptr;
	if (!A || !P) { Toast(Name.IsEmpty() ? FString(TEXT("这里现在只有你")) : FString::Printf(TEXT("%s 不在这颗星球上"), *Name)); return false; }
	if (IsOnRocket() || bMapOpen) return false;
	LeaveInteractions();
	if (DrivenCar) ExitCar();
	SetFlying(false);

	// A couple of steps in front of them (or of their car / boat), on whatever is underneath
	const FVector Center = P->GetPlanetCenter();
	const AActor* Them = A->LiveGhost && A->LiveHidden ? static_cast<const AActor*>(A->LiveGhost.Get()) : static_cast<const AActor*>(A);
	const FVector TheirUp = (Them->GetActorLocation() - Center).GetSafeNormal();
	FVector Fwd = FVector::VectorPlaneProject(Them->GetActorForwardVector(), TheirUp).GetSafeNormal();
	if (Fwd.IsNearlyZero()) Fwd = FVector::CrossProduct(TheirUp, FVector(0.3f, 0.5f, 0.8f)).GetSafeNormal();
	const float Off = Them == A ? 220.f : 450.f;
	const FVector Near = Them->GetActorLocation() + Fwd * Off;
	const FVector Up = (Near - Center).GetSafeNormal();
	const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FVector Spot = P->GetSurfacePoint(Up) + Up * (HalfH + 5.f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlanetGoToLive), false, this);
	Params.AddIgnoredActor(A);
	if (A->LiveGhost) Params.AddIgnoredActor(A->LiveGhost);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Near + Up * 600.f, Near - Up * 3000.f, ECC_Visibility, Params)) Spot = Hit.ImpactPoint + Up * (HalfH + 5.f);
	// in the sea: keep the head above water
	Spot = Center + Up * FMath::Max((Spot - Center).Size(), P->GetRadius() + HalfH * 0.5f);

	const FVector Look = FVector::VectorPlaneProject(Them->GetActorLocation() - Spot, Up);
	const FRotator Rot = FRotationMatrix::MakeFromXZ(Look.IsNearlyZero() ? -Fwd : Look, Up).Rotator();
	LivePuff(GetActorLocation());
	M->Velocity = FVector::ZeroVector;
	M->SetGravityDirection(-Up);
	SetActorLocationAndRotation(Spot, Rot, false, nullptr, ETeleportType::TeleportPhysics);
	if (APlanetPlayerController* PPC = Cast<APlanetPlayerController>(Controller)) PPC->SnapView(Rot, -Up);
	else if (Controller) Controller->SetControlRotation(Rot);
	if (CameraBoom) CameraBoom->bEnableCameraLag = false;
	bFPEyeValid = false;
	LivePuff(Spot);
	PlanetAudio::Play2D(this, TEXT("UIOpen"), 0.4f);
	return true;
}

void APlanetCharacter::FollowLive(const FString& Name)
{
	if (bLiveFollowSprint) SprintOff();
	bLiveFollowSprint = false;
	if (bLiveFollowJumped) StopJumping();
	bLiveFollowJumped = false;
	if (Name.IsEmpty() || Name == LiveFollow)
	{
		if (!LiveFollow.IsEmpty()) AddLiveLine(FString(), FString::Printf(TEXT("不跟着 %s 了"), *LiveFollow));
		LiveFollow.Reset();
		return;
	}
	if (!FindLivePlayer(Name)) { Toast(FString::Printf(TEXT("%s 不在这颗星球上"), *Name)); return; }
	LiveFollow = Name;
	LiveFollowStuck = 0.f;
	LiveFollowFrom = GetActorLocation();
	AddLiveLine(FString(), APlanetPlayerController::IsTouchUI() ? FString::Printf(TEXT("跟着 %s 走（推一下摇杆就停）"), *Name)
		: FString::Printf(TEXT("跟着 %s 走（按一下方向键就停）"), *Name));
}

void APlanetCharacter::TickLiveFollow(float DeltaSeconds)
{
	if (bLiveFollowJumped) { StopJumping(); bLiveFollowJumped = false; }
	if (LiveFollow.IsEmpty()) return;
	APlanetCharacter* A = FindLivePlayer(LiveFollow);
	if (!A)
	{
		AddLiveLine(FString(), FString::Printf(TEXT("%s 走了，不跟了"), *LiveFollow));
		FollowLive(FString());
		return;
	}
	if (!Controller || DrivenCar || Seat.IsValid() || Board.IsValid() || IsPanelOpen() || IsOnRocket() || bMapOpen) return;
	const UCharacterMovementComponent* M = GetCharacterMovement();
	const FVector Up = M ? -M->GetGravityDirection() : GetActorUpVector();
	const AActor* Them = A->LiveGhost && A->LiveHidden ? static_cast<const AActor*>(A->LiveGhost.Get()) : static_cast<const AActor*>(A);
	const FVector Loc = GetActorLocation();
	const FVector To = FVector::VectorPlaneProject(Them->GetActorLocation() - Loc, Up);
	const float Dist = To.Size();
	const double Now = FPlatformTime::Seconds();
	// Far behind (they drove off, flew, took the tower): hop over, at most every few seconds
	if (FVector::Dist(Them->GetActorLocation(), Loc) > 4000.f)
	{
		if (Now - LiveFollowHop > 4.0) { LiveFollowHop = Now; GoToLivePlayer(LiveFollow); }
		return;
	}
	if (Dist < 330.f)
	{
		if (bLiveFollowSprint) { SprintOff(); bLiveFollowSprint = false; }
		LiveFollowStuck = 0.f;
		LiveFollowFrom = Loc;
		return;
	}
	const bool bRun = Dist > 900.f;
	if (bRun != bLiveFollowSprint)
	{
		if (bRun) SprintOn(); else SprintOff();
		bLiveFollowSprint = bRun;
	}
	AddMovementInput(To / Dist, 1.f);
	LiveFollowStuck += DeltaSeconds;
	if (LiveFollowStuck > 0.7f)
	{
		// hardly moved: something in the way, hop over it
		if (FVector::Dist(Loc, LiveFollowFrom) < 50.f && !bSwimming && M && M->IsMovingOnGround()) { Jump(); bLiveFollowJumped = true; }
		LiveFollowFrom = Loc;
		LiveFollowStuck = 0.f;
	}
}

// ------------------------------------------------------------------------------------------
// The chat bar: Enter or / (菜单 → 聊天 on a phone); Enter sends, Esc closes
// ------------------------------------------------------------------------------------------

void APlanetCharacter::OpenLiveChat()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!PC || !VC || IsLiveChatOpen() || LiveChatCooldown > 0.f) return;
	if (LiveOwner.IsEmpty())
	{
		Toast(TEXT("还没联机：在 星球（I，手机上 菜单 → 星球）里联机后就能和同一颗星球上的人聊天"));
		return;
	}
	const bool bTouch = APlanetPlayerController::IsTouchUI();
	TWeakObjectPtr<APlanetCharacter> WeakMe = this;
	LiveChatText.Reset();

	auto Btn = [](const FString& Label, TFunction<void()> OnClick, bool bAccent)
	{
		return SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
			.ContentPadding(FMargin(0.f))
			.ClickMethod(EButtonClickMethod::MouseDown)
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
				.BorderBackgroundColor(bAccent ? FLinearColor(1.f, 0.64f, 0.15f, 1.f) : FLinearColor(1.f, 1.f, 1.f, 0.12f))
				.Padding(FMargin(12.f, 6.f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
					.ColorAndOpacity(bAccent ? FLinearColor(0.02f, 0.025f, 0.035f) : FLinearColor(0.95f, 0.96f, 0.98f))
				]
			];
	};

	TSharedRef<SHorizontalBox> Quick = SNew(SHorizontalBox);
	for (const TCHAR* Q : LiveQuickLines)
	{
		const FString Line = Q;
		Quick->AddSlot().AutoWidth().Padding(FMargin(0.f, 0.f, 6.f, 0.f))
		[
			Btn(Line, [WeakMe, Line]() { if (APlanetCharacter* M = WeakMe.Get()) { M->LiveChatText = Line; M->bLiveChatSend = true; } }, false)
		];
	}

	TSharedRef<SHorizontalBox> Moves = SNew(SHorizontalBox);
	for (int32 i = 0; i < NumLiveEmotes(); ++i)
	{
		const FString Cmd = FString(TEXT("/")) + LiveEmotes[i].Word;
		Moves->AddSlot().AutoWidth().Padding(FMargin(0.f, 0.f, 6.f, 0.f))
		[
			Btn(LiveEmotes[i].Word, [WeakMe, Cmd]() { if (APlanetCharacter* M = WeakMe.Get()) { M->LiveChatText = Cmd; M->bLiveChatSend = true; } }, false)
		];
	}
	Moves->AddSlot().AutoWidth().Padding(FMargin(10.f, 0.f, 0.f, 0.f)).VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("动作：大家都看得到")))
		.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11))
		.ColorAndOpacity(FLinearColor(0.72f, 0.77f, 0.86f))
	];

	SAssignNew(LiveChatRoot, SBox)
	.HAlign(HAlign_Center)
	.VAlign(bTouch ? VAlign_Top : VAlign_Bottom)
	.Padding(bTouch ? FMargin(0.f, 24.f, 0.f, 0.f) : FMargin(0.f, 0.f, 0.f, 150.f))   // above the hotbar, clear of the minimap
	[
		SNew(SBox)
		.WidthOverride(bTouch ? 760.f : 620.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.009f, 0.012f, 0.021f, 0.9f))
			.Padding(FMargin(12.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SAssignNew(LiveChatBox, SEditableTextBox)
						.HintText(FText::FromString(bTouch ? TEXT("说点什么…") : TEXT("说点什么…（回车发送，Esc 关闭）")))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15))
						.ClearKeyboardFocusOnCommit(false)
						.OnTextChanged_Lambda([WeakMe](const FText& T) { if (APlanetCharacter* M = WeakMe.Get()) M->LiveChatText = T.ToString(); })
						.OnTextCommitted_Lambda([WeakMe](const FText& T, ETextCommit::Type How)
						{
							APlanetCharacter* M = WeakMe.Get();
							if (!M) return;
							if (How == ETextCommit::OnEnter) { M->LiveChatText = T.ToString(); M->bLiveChatSend = true; }
							else if (How == ETextCommit::OnCleared) M->bLiveChatClose = true;
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(8.f, 0.f, 0.f, 0.f))
					[
						Btn(TEXT("发送"), [WeakMe]() { if (APlanetCharacter* M = WeakMe.Get()) M->bLiveChatSend = true; }, true)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(6.f, 0.f, 0.f, 0.f))
					[
						Btn(TEXT("关闭"), [WeakMe]() { if (APlanetCharacter* M = WeakMe.Get()) M->bLiveChatClose = true; }, false)
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f))
				[
					Quick
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Moves
				]
			]
		]
	];
	VC->AddViewportWidgetContent(LiveChatRoot.ToSharedRef(), 62);
	bLiveChatSend = bLiveChatClose = false;
	if (bTouch)
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetWidgetToFocus(LiveChatBox);
		PC->SetInputMode(Mode);
	}
	else
	{
		FInputModeUIOnly Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetWidgetToFocus(LiveChatBox);
		PC->SetInputMode(Mode);
	}
	PC->bShowMouseCursor = true;
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetKeyboardFocus(LiveChatBox, EFocusCause::SetDirectly);
}

void APlanetCharacter::CloseLiveChat()
{
	bLiveChatClose = bLiveChatSend = false;
	if (!LiveChatRoot.IsValid()) return;
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) VC->RemoveViewportWidgetContent(LiveChatRoot.ToSharedRef());
	LiveChatRoot.Reset();
	LiveChatBox.Reset();
	LiveChatCooldown = 0.3f;   // the Enter that sent it must not open it again
	SetCursorMode(IsPanelOpen());
}

void APlanetCharacter::TickLiveChat()
{
	if (!IsLiveChatOpen()) return;
	if (bLiveChatSend)
	{
		const FString Said = LiveChatText;
		CloseLiveChat();
		SayLive(Said);
		return;
	}
	if (bLiveChatClose) CloseLiveChat();
}

// ------------------------------------------------------------------------------------------
// Someone else's body: posed from what arrives
// ------------------------------------------------------------------------------------------

void APlanetCharacter::BeginLiveRemote()
{
	BuildBody();
	SetActorEnableCollision(false);
	if (UCharacterMovementComponent* M = GetCharacterMovement())
	{
		M->DisableMovement();
		M->SetComponentTickEnabled(false);
	}
	if (FollowCamera) FollowCamera->SetActive(false);
}

void APlanetCharacter::PushLiveSnap(const TSharedPtr<FJsonObject>& State)
{
	if (!State.IsValid()) return;
	double T = 0.0;
	if (!State->TryGetNumberField(TEXT("t"), T)) return;
	if (LiveSnaps.Num() > 0 && T <= LiveSnaps.Last().T + 1e-4) return;   // the same update again

	FLiveSnap S;
	S.T = T;
	TArray<double> N;
	FString Str;
	if (!State->TryGetStringField(TEXT("a"), Str) || !LiveParseNums(Str, N, 7)) return;
	S.Actor = LiveXfFrom(N, 0);
	if (State->TryGetStringField(TEXT("v"), Str) && LiveParseNums(Str, N, 7)) S.Visual = LiveXfFrom(N, 0);
	if (State->TryGetStringField(TEXT("b"), Str) && LiveParseNums(Str, N, 7)) S.Body = LiveXfFrom(N, 0);
	if (State->TryGetStringField(TEXT("h"), Str) && LiveParseNums(Str, N, 7)) S.Head = LiveXfFrom(N, 0);
	if (State->TryGetStringField(TEXT("j"), Str) && LiveParseNums(Str, N, 4 * UE_ARRAY_COUNT(S.Joints)))
	{
		for (int32 i = 0; i < UE_ARRAY_COUNT(S.Joints); ++i) S.Joints[i] = LiveQuatFrom(N, i * 4);
	}
	double G = 0.0, F = 0.0, X = 0.0;
	State->TryGetNumberField(TEXT("g"), G);
	State->TryGetNumberField(TEXT("f"), F);
	State->TryGetNumberField(TEXT("x"), X);
	S.Glide = float(G);
	S.bFlame = F > 0.5;
	S.bHidden = X > 0.5;
	State->TryGetStringField(TEXT("d"), LiveDoing);
	State->TryGetStringField(TEXT("vn"), S.Vehicle);
	if (!S.Vehicle.IsEmpty() && State->TryGetStringField(TEXT("vx"), Str) && LiveParseNums(Str, N, 7)) S.VehicleXf = LiveXfFrom(N, 0);

	// The sender's clock against mine: the least-delayed arrival sets it, slowly letting go so drift is followed
	const double Now = FPlatformTime::Seconds();
	const double D = T - Now;
	LiveClock = bLiveClockSet ? FMath::Max(D, LiveClock - 0.02 * (Now - LiveLastSnap)) : D;
	bLiveClockSet = true;
	LiveLastSnap = Now;

	LiveSnaps.Add(S);
	if (LiveSnaps.Num() > 40) LiveSnaps.RemoveAt(0, LiveSnaps.Num() - 40);
}

double APlanetCharacter::GetLiveCostMs() { return LiveCostMs; }

void APlanetCharacter::TickLiveRemote(float DeltaSeconds)
{
	FLiveCostScope Cost;
	if (LiveSnaps.Num() == 0) return;
	const double RT = FPlatformTime::Seconds() + LiveClock - LiveDelay;

	// The two snapshots around RT (or the last one, carried on a little by its speed when the next is late)
	FLiveSnap S;
	int32 B = 0;
	while (B < LiveSnaps.Num() && LiveSnaps[B].T < RT) ++B;
	if (B == 0)
	{
		S = LiveSnaps[0];
	}
	else if (B >= LiveSnaps.Num())
	{
		S = LiveSnaps.Last();
		if (LiveSnaps.Num() >= 2)
		{
			const FLiveSnap& P = LiveSnaps[LiveSnaps.Num() - 2];
			const double Span = S.T - P.T;
			const double Ahead = FMath::Min(RT - S.T, 0.25);
			if (Span > 1e-3 && Ahead > 0.0)
			{
				const FVector Vel = (S.Actor.GetLocation() - P.Actor.GetLocation()) / Span;
				if (Vel.Size() < 6000.f) S.Actor.AddToTranslation(Vel * Ahead);
				if (!S.Vehicle.IsEmpty() && S.Vehicle == P.Vehicle)
				{
					const FVector VVel = (S.VehicleXf.GetLocation() - P.VehicleXf.GetLocation()) / Span;
					if (VVel.Size() < 9000.f) S.VehicleXf.AddToTranslation(VVel * Ahead);
				}
			}
		}
	}
	else
	{
		const FLiveSnap& A = LiveSnaps[B - 1];
		const FLiveSnap& C = LiveSnaps[B];
		const float K = float(FMath::Clamp((RT - A.T) / FMath::Max(C.T - A.T, 1e-4), 0.0, 1.0));
		S = A;
		S.Actor = LiveBlend(A.Actor, C.Actor, K);
		S.Visual = LiveBlend(A.Visual, C.Visual, K);
		S.Body = LiveBlend(A.Body, C.Body, K);
		S.Head = LiveBlend(A.Head, C.Head, K);
		for (int32 i = 0; i < UE_ARRAY_COUNT(S.Joints); ++i) S.Joints[i] = FQuat::Slerp(A.Joints[i], C.Joints[i], K);
		S.Glide = FMath::Lerp(A.Glide, C.Glide, K);
		if (A.Vehicle == C.Vehicle && !A.Vehicle.IsEmpty()) S.VehicleXf = LiveBlend(A.VehicleXf, C.VehicleXf, K);
		// switches (getting in, the flames) flip at the halfway point
		if (K > 0.5f) { S.bFlame = C.bFlame; S.bHidden = C.bHidden; S.Vehicle = C.Vehicle; S.VehicleXf = C.Vehicle == A.Vehicle ? S.VehicleXf : C.VehicleXf; }
		// keep what is still needed: one snapshot before RT
		if (B >= 2) LiveSnaps.RemoveAt(0, B - 1);
	}

	// Their vehicle: they took this planet's own car / boat / plane..., so borrow my copy of it
	// (the nearest free one of that kind) and drive it where theirs is; it stays where they leave it.
	if (S.Vehicle != LiveGhostNoun)
	{
		DropLiveGhost();
		LiveGhostNoun = S.Vehicle;
		if (UClass* Cls = LiveVehicleClass(S.Vehicle); Cls && GetWorld())
		{
			APlanetVehicle* Best = nullptr;
			float BestD = TNumericLimits<float>::Max();
			for (TActorIterator<APlanetVehicle> It(GetWorld()); It; ++It)
			{
				APlanetVehicle* V = *It;
				if (!V || V->GetClass() != Cls || V->GetDriver() || V->ActorHasTag(TEXT("LiveTaken"))) continue;
				const float D = FVector::DistSquared(V->GetActorLocation(), S.VehicleXf.GetLocation());
				if (D < BestD) { BestD = D; Best = V; }
			}
			if (Best)
			{
				LiveGhost = Best;
				Best->Tags.Add(TEXT("LiveTaken"));
				Best->SetActorTickEnabled(false);
				Best->SetActorEnableCollision(false);
			}
		}
	}
	if (LiveGhost) LiveGhost->SetActorTransform(S.VehicleXf, false, nullptr, ETeleportType::TeleportPhysics);
	// Sitting inside something I could not borrow (I am driving it myself): show them anyway
	const bool bHideBody = S.bHidden && (S.Vehicle.IsEmpty() || LiveGhost);

	SetActorTransform(S.Actor, false, nullptr, ETeleportType::TeleportPhysics);
	if (VisualRoot)
	{
		VisualRoot->SetRelativeLocationAndRotation(S.Visual.GetLocation(), S.Visual.GetRotation());
		if (bHideBody != LiveHidden) VisualRoot->SetVisibility(!bHideBody, true);
	}
	LiveHidden = bHideBody;
	if (BodyPivot) BodyPivot->SetRelativeLocationAndRotation(S.Body.GetLocation(), S.Body.GetRotation());
	if (HeadPivot) HeadPivot->SetRelativeLocationAndRotation(S.Head.GetLocation(), S.Head.GetRotation());
	const TArray<USceneComponent*> Js = LiveJoints();
	for (int32 i = 0; i < Js.Num() && i < UE_ARRAY_COUNT(S.Joints); ++i)
	{
		if (Js[i]) Js[i]->SetRelativeRotation(S.Joints[i]);
	}
	GlideBlend = S.Glide;
	if (!S.bHidden) UpdateGlideWings(DeltaSeconds, S.Glide > 0.5f);
	for (UStaticMeshComponent* F : Flames)
	{
		if (!F) continue;
		F->SetVisibility(S.bFlame && !S.bHidden);
		if (S.bFlame)
		{
			const float Len = 0.4f * (0.85f + 0.3f * FMath::FRand());
			F->SetRelativeScale3D(FVector(0.08f, 0.08f, Len));
		}
	}

	UpdateSkinnedBody();
}

void APlanetCharacter::DropLiveGhost()
{
	if (APlanetVehicle* V = LiveGhost.Get())
	{
		// Hand it back, parked where they left it
		V->Tags.Remove(TEXT("LiveTaken"));
		V->SetActorTickEnabled(true);
		V->SetActorEnableCollision(true);
		V->PlaceAt(V->GetActorTransform());
	}
	LiveGhost = nullptr;
}

void APlanetCharacter::EndLive()
{
	if (bLiveRemote)
	{
		DropLiveGhost();
		return;
	}
	CloseLiveChat();
	ClearLive(!LiveOwner.IsEmpty() && bLiveIn);
}
