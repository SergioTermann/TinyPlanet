// Accounts on this device (see PlanetUser.h).

#include "PlanetUser.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace PlanetUser
{
namespace
{
	struct FAccount
	{
		FString Name, Id, Salt, Hash, Created;
		int32 Seed = 0;
	};

	struct FState
	{
		bool bLoaded = false;
		bool bAutoTried = false;
		TArray<FAccount> Accounts;
		FString Last;     // the last one in (shown on the login screen)
		FString Legacy;   // id of the account that took over the saves from before there were accounts
		int32 Current = INDEX_NONE;
		int32 Fails = 0;
		double LockedUntil = 0.0;
		FString Note;
		bool bVisiting = false;
		FVisit Visit;
	};

	/** The logged-in player's planet list, read once per player. */
	struct FPlanets
	{
		FString ForId;
		FString Current = TEXT("home");
		TArray<FPlanet> List;
	};
	FPlanets& PlanetsState()
	{
		static FPlanets P;
		return P;
	}

	FState& St()
	{
		static FState S;
		return S;
	}

	constexpr int32 DefaultSeed = 1337;   // the planet before anyone has an account

	// Names map onto these planets: out of 1200 built and measured (API planet_survey), the ones with the villa
	// and a dock found up front, every bit of water joined to the sea (the boat gets everywhere), at least 75%
	// land and no more hills than the original planet has room for (steeper than 20° ≤ 13%, than 35° ≤ 2.2%).
	constexpr int32 GoodSeeds[] = {
		1007, 1018, 1022, 1042, 1047, 1057, 1065, 1068, 1070, 1074, 1091, 1097, 1103, 1111, 1114, 1115,
		1119, 1130, 1132, 1135, 1136, 1145, 1151, 1156, 1157, 1161, 1166, 1178, 1179, 1195, 1202, 1210,
		1212, 1217, 1222, 1238, 1243, 1245, 1247, 1250, 1251, 1253, 1254, 1257, 1261, 1265, 1266, 1269,
		1278, 1279, 1280, 1291, 1295, 1296, 1299, 1302, 1305, 1307, 1311, 1316, 1319, 1327, 1330, 1337,
		1342, 1344, 1345, 1346, 1347, 1350, 1352, 1360, 1366, 1367, 1368, 1376, 1384, 1388, 1389, 1391,
		1394, 1401, 1409, 1427, 1429, 1434, 1438, 1461, 1467, 1479, 1484, 1485, 1494, 1498, 1514, 1531,
		1533, 1541, 1543, 1545, 1550, 1564, 1577, 1585, 1589, 1597, 1604, 1605, 1616, 1638, 1651, 1653,
		1654, 1660, 1674, 1677, 1680, 1698, 1703, 1716, 1717, 1719, 1724, 1734, 1735, 1751, 1760, 1763,
		1774, 1787, 1791, 1793, 1801, 1805, 1810, 1811, 1816, 1824, 1825, 1842, 1863, 1864, 1867, 1875,
		1887, 1891, 1897, 1900, 1901, 1907, 1908, 1913, 1919, 1928, 1931, 1934, 1939, 1943, 1946, 1952,
		1961, 1969, 1970, 1972, 1973, 1977, 1981, 1984, 1993, 1994, 1995, 2006, 2008, 2009, 2010, 2012,
		2013, 2032, 2038, 2041, 2047, 2052, 2056, 2081, 2082, 2083, 2090, 2093, 2094, 2112, 2117, 2122,
		2124, 2127, 2128, 2135, 2137, 2140, 2147, 2155, 2176, 2189, 2190, 2191, 2194, 2199,
	};

	FString Root() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Users")); }
	FString AccountsFile() { return Root() / TEXT("Accounts.json"); }
	FString NameKey(const FString& Name) { return Name.TrimStartAndEnd().ToLower(); }

	FString Sha1Hex(const FString& Text)
	{
		const FTCHARToUTF8 U(*Text);
		uint8 H[20];
		FSHA1::HashBuffer(U.Get(), U.Length(), H);
		return BytesToHex(H, 20).ToLower();
	}

	// Salted and stretched, so a copied Accounts.json is slow to guess passwords from
	FString HashPassword(const FString& Salt, const FString& Password)
	{
		const FTCHARToUTF8 U(*(Salt + TEXT(":") + Password));
		uint8 H[20];
		FSHA1::HashBuffer(U.Get(), U.Length(), H);
		TArray<uint8> Buf;
		Buf.SetNumUninitialized(20 + U.Length());
		for (int32 i = 0; i < 20000; ++i)
		{
			FMemory::Memcpy(Buf.GetData(), H, 20);
			FMemory::Memcpy(Buf.GetData() + 20, U.Get(), U.Length());
			FSHA1::HashBuffer(Buf.GetData(), Buf.Num(), H);
		}
		return BytesToHex(H, 20).ToLower();
	}

	FString IdFor(const FString& Name) { return Sha1Hex(TEXT("tinyplanet-user:") + NameKey(Name)).Left(12); }

	int32 Find(const FString& Name)
	{
		const FString K = NameKey(Name);
		return St().Accounts.IndexOfByPredicate([&K](const FAccount& A) { return NameKey(A.Name) == K; });
	}

	void Save()
	{
		const FState& S = St();
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("last"), S.Last);
		Root->SetStringField(TEXT("legacy"), S.Legacy);
		TArray<TSharedPtr<FJsonValue>> List;
		for (const FAccount& A : S.Accounts)
		{
			TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetStringField(TEXT("name"), A.Name);
			J->SetStringField(TEXT("id"), A.Id);
			J->SetNumberField(TEXT("seed"), A.Seed);
			J->SetStringField(TEXT("salt"), A.Salt);
			J->SetStringField(TEXT("hash"), A.Hash);
			J->SetStringField(TEXT("created"), A.Created);
			List.Add(MakeShared<FJsonValueObject>(J));
		}
		Root->SetArrayField(TEXT("accounts"), List);
		FString Out;
		const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Root, W);
		IFileManager::Get().MakeDirectory(*PlanetUser::Root(), true);
		FFileHelper::SaveStringToFile(Out, *AccountsFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	void Load()
	{
		FState& S = St();
		if (S.bLoaded) return;
		S.bLoaded = true;
		// Whatever was written before anyone logged in goes
		IFileManager::Get().DeleteDirectory(*(Root() / TEXT("_guest")), false, true);
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *AccountsFile())) return;
		TSharedPtr<FJsonObject> J;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J.IsValid()) return;
		J->TryGetStringField(TEXT("last"), S.Last);
		J->TryGetStringField(TEXT("legacy"), S.Legacy);
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!J->TryGetArrayField(TEXT("accounts"), List)) return;
		for (const TSharedPtr<FJsonValue>& V : *List)
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (!V.IsValid() || !V->TryGetObject(O)) continue;
			FAccount A;
			(*O)->TryGetStringField(TEXT("name"), A.Name);
			(*O)->TryGetStringField(TEXT("id"), A.Id);
			(*O)->TryGetNumberField(TEXT("seed"), A.Seed);
			(*O)->TryGetStringField(TEXT("salt"), A.Salt);
			(*O)->TryGetStringField(TEXT("hash"), A.Hash);
			(*O)->TryGetStringField(TEXT("created"), A.Created);
			if (A.Name.IsEmpty() || A.Id.IsEmpty()) continue;
			if (A.Seed == 0) A.Seed = SeedFor(A.Name);
			S.Accounts.Add(A);
		}
	}

	FString SectionFor(const TCHAR* Base, const FString& Id) { return FString::Printf(TEXT("%s.u_%s"), Base, *Id); }

	// The first account on a device takes over what was saved before there were accounts. Copied, so the
	// old files stay where they were; the Claude key is moved (a secret should not be left lying around).
	void TakeOverOldSaves(const FAccount& A)
	{
		IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
		const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
		const FString To = Root() / A.Id;
		PF.CreateDirectoryTree(*To);
		int32 Dirs = 0;
		for (const TCHAR* D : { TEXT("Boards"), TEXT("Photos"), TEXT("ObjectMemory") })
		{
			if (PF.DirectoryExists(*(Saved / D)) && PF.CopyDirectoryTree(*(To / D), *(Saved / D), false)) ++Dirs;
		}
		const FString Edits = Saved / TEXT("World") / TEXT("GodEdits.json");
		if (PF.FileExists(*Edits)) PF.CopyFile(*(To / TEXT("GodEdits.json")), *Edits);
		if (GConfig)
		{
			struct FKey { const TCHAR* Section; const TCHAR* Key; bool bMove; };
			const FKey Keys[] = {
				{ TEXT("TinyPlanet.Look"), TEXT("Style"), false },
				{ TEXT("TinyPlanet.Clock"), TEXT("City"), false },
				{ TEXT("TinyPlanet.Waypoints"), TEXT("Unlocked"), false },
				{ TEXT("TinyPlanet.God"), TEXT("ApiKey"), true },
			};
			for (const FKey& K : Keys)
			{
				FString V;
				if (!GConfig->GetString(K.Section, K.Key, V, GGameUserSettingsIni) || V.IsEmpty()) continue;
				GConfig->SetString(*SectionFor(K.Section, A.Id), K.Key, *V, GGameUserSettingsIni);
				if (K.bMove) GConfig->RemoveKey(K.Section, K.Key, GGameUserSettingsIni);
			}
			GConfig->Flush(false, GGameUserSettingsIni);
		}
		UE_LOG(LogTemp, Log, TEXT("TinyPlanet: the first account took over the saves from before accounts (%d folders)"), Dirs);
	}
}

namespace
{
	/** One settings file: { "<section>": { "<key>": "<value>" } }, read once and written on every change. */
	struct FSettingsFile
	{
		FString Path;
		TSharedPtr<FJsonObject> Root;
	};

	FSettingsFile& Cached(TMap<FString, FSettingsFile>& Files, const FString& Path)
	{
		FSettingsFile& F = Files.FindOrAdd(Path);
		if (!F.Root.IsValid())
		{
			F.Path = Path;
			FString Text;
			if (FFileHelper::LoadFileToString(Text, *Path))
			{
				TSharedRef<TJsonReader<TCHAR>> R = TJsonReaderFactory<TCHAR>::Create(Text);
				FJsonSerializer::Deserialize(R, F.Root);
			}
			if (!F.Root.IsValid()) F.Root = MakeShared<FJsonObject>();
		}
		return F;
	}

	TMap<FString, FSettingsFile>& SettingsFiles()
	{
		static TMap<FString, FSettingsFile> Files;
		return Files;
	}

	bool ReadFrom(FSettingsFile& F, const TCHAR* Base, const TCHAR* Key, FString& Out)
	{
		const TSharedPtr<FJsonObject>* Sec = nullptr;
		return F.Root->TryGetObjectField(Base, Sec) && (*Sec)->TryGetStringField(Key, Out);
	}

	void WriteTo(FSettingsFile& F, const TCHAR* Base, const TCHAR* Key, const FString& Value)
	{
		const TSharedPtr<FJsonObject>* Sec = nullptr;
		TSharedPtr<FJsonObject> S = F.Root->TryGetObjectField(Base, Sec) ? *Sec : MakeShared<FJsonObject>();
		S->SetStringField(Key, Value);
		F.Root->SetObjectField(Base, S);
		FString Text;
		TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(F.Root.ToSharedRef(), W);
		if (!FFileHelper::SaveStringToFile(Text, *F.Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogTemp, Warning, TEXT("TinyPlanet: could not save the settings to %s"), *F.Path);
		}
	}
}

bool GetSetting(const TCHAR* Base, const TCHAR* Key, FString& Out)
{
	FSettingsFile& F = Cached(SettingsFiles(), Dir() / TEXT("Settings.json"));
	if (ReadFrom(F, Base, Key, Out)) return true;
	// Not here yet: what was set in the old settings file comes along once
	FString Old;
	if (GConfig && GConfig->GetString(*Section(Base), Key, Old, GGameUserSettingsIni) && !Old.IsEmpty())
	{
		WriteTo(F, Base, Key, Old);
		Out = Old;
		return true;
	}
	return false;
}

void SetSetting(const TCHAR* Base, const TCHAR* Key, const FString& Value)
{
	WriteTo(Cached(SettingsFiles(), Dir() / TEXT("Settings.json")), Base, Key, Value);
}

bool GetDeviceSetting(const TCHAR* Base, const TCHAR* Key, FString& Out)
{
	FSettingsFile& F = Cached(SettingsFiles(), Root() / TEXT("Device.json"));
	if (ReadFrom(F, Base, Key, Out)) return true;
	FString Old;
	if (GConfig && GConfig->GetString(Base, Key, Old, GGameUserSettingsIni) && !Old.IsEmpty())
	{
		WriteTo(F, Base, Key, Old);
		Out = Old;
		return true;
	}
	return false;
}

void SetDeviceSetting(const TCHAR* Base, const TCHAR* Key, const FString& Value)
{
	WriteTo(Cached(SettingsFiles(), Root() / TEXT("Device.json")), Base, Key, Value);
}

bool IsLoggedIn()
{
	TryAutoLogin();
	return St().Current != INDEX_NONE;
}

FString GetName() { return IsLoggedIn() ? St().Accounts[St().Current].Name : FString(); }
FString GetId() { return IsLoggedIn() ? St().Accounts[St().Current].Id : FString(); }

int32 SeedFor(const FString& Name)
{
	const FString H = Sha1Hex(TEXT("tinyplanet-planet:") + NameKey(Name));
	const uint32 V = FParse::HexNumber(*H.Left(8));
	return GoodSeeds[V % UE_ARRAY_COUNT(GoodSeeds)];
}

int32 GetSeed()
{
	if (IsLoggedIn()) return CurrentPlanet().Seed;
	const int32 L = Find(St().Last);
	return L != INDEX_NONE ? St().Accounts[L].Seed : DefaultSeed;
}

FString Dir()
{
	return Root() / (IsLoggedIn() ? St().Accounts[St().Current].Id : FString(TEXT("_guest")));
}

FString Section(const TCHAR* Base)
{
	return SectionFor(Base, IsLoggedIn() ? St().Accounts[St().Current].Id : FString(TEXT("guest")));
}

FString LastName()
{
	Load();
	return St().Last;
}

bool Exists(const FString& Name)
{
	Load();
	return Find(Name) != INDEX_NONE;
}

bool HasPassword(const FString& Name)
{
	Load();
	const int32 I = Find(Name);
	return I != INDEX_NONE && !St().Accounts[I].Hash.IsEmpty();
}

int32 NumAccounts()
{
	Load();
	return St().Accounts.Num();
}

bool Login(const FString& InName, const FString& Password, FString& OutMessage, bool* bOutCreated)
{
	Load();
	FState& S = St();
	S.bAutoTried = true;
	if (bOutCreated) *bOutCreated = false;
	const FString Name = InName.TrimStartAndEnd();
	if (Name.IsEmpty()) { OutMessage = TEXT("先写一个名字。"); return false; }
	if (Name.Len() > 16) { OutMessage = TEXT("名字最多 16 个字。"); return false; }
	for (const TCHAR C : Name)
	{
		if (C < 32 || C == 127) { OutMessage = TEXT("名字里有看不见的字符。"); return false; }
	}
	const double Now = FPlatformTime::Seconds();
	if (Now < S.LockedUntil)
	{
		OutMessage = FString::Printf(TEXT("错太多次了，%d 秒后再试。"), FMath::CeilToInt(S.LockedUntil - Now));
		return false;
	}

	int32 Idx = Find(Name);
	if (Idx == INDEX_NONE)
	{
		FAccount A;
		A.Name = Name;
		A.Id = IdFor(Name);
		A.Seed = SeedFor(Name);
		A.Created = FDateTime::UtcNow().ToIso8601();
		if (!Password.IsEmpty())
		{
			A.Salt = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
			A.Hash = HashPassword(A.Salt, Password);
		}
		const bool bFirst = S.Accounts.Num() == 0 && S.Legacy.IsEmpty();
		IFileManager::Get().MakeDirectory(*(Root() / A.Id), true);
		if (bFirst)
		{
			TakeOverOldSaves(A);
			S.Legacy = A.Id;
		}
		Idx = S.Accounts.Add(A);
		if (bOutCreated) *bOutCreated = true;
		OutMessage = FString::Printf(TEXT("%s 的星球长出来了%s。"), *Name, Password.IsEmpty() ? TEXT("（没设密码，下次直接进）") : TEXT("，密码记住了"));
		if (bFirst) OutMessage += TEXT("这台设备上原来的备忘录、便签、照片和设置都归你了。");
	}
	else
	{
		FAccount& A = S.Accounts[Idx];
		if (!A.Hash.IsEmpty())
		{
			if (HashPassword(A.Salt, Password) != A.Hash)
			{
				++S.Fails;
				if (S.Fails >= 3) S.LockedUntil = Now + 5.0 * (S.Fails - 2);
				OutMessage = Password.IsEmpty() ? TEXT("这个名字设了密码。") : TEXT("密码不对。");
				return false;
			}
			OutMessage = FString::Printf(TEXT("欢迎回来，%s。"), *A.Name);
		}
		else if (!Password.IsEmpty())
		{
			A.Salt = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
			A.Hash = HashPassword(A.Salt, Password);
			OutMessage = FString::Printf(TEXT("欢迎回来，%s。从现在起要密码才能进。"), *A.Name);
		}
		else
		{
			OutMessage = FString::Printf(TEXT("欢迎回来，%s。"), *A.Name);
		}
	}
	S.Fails = 0;
	S.bVisiting = false;
	S.Current = Idx;
	S.Last = S.Accounts[Idx].Name;
	Save();
	IFileManager::Get().MakeDirectory(*(Root() / S.Accounts[Idx].Id), true);
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: logged in (account %s, planet %d)"), *S.Accounts[Idx].Id, S.Accounts[Idx].Seed);
	return true;
}

void Logout()
{
	Load();
	St().bVisiting = false;
	St().Current = INDEX_NONE;
	St().bAutoTried = true;   // the next one in types their name
}

bool TryAutoLogin()
{
	FState& S = St();
	if (S.bAutoTried) return S.Current != INDEX_NONE;
	S.bAutoTried = true;
	Load();
	if (FParse::Param(FCommandLine::Get(), TEXT("TPLoggedOut"))) return false;   // tests: start at the login screen
	const int32 I = Find(S.Last);
	if (I == INDEX_NONE || !S.Accounts[I].Hash.IsEmpty()) return false;
	S.Current = I;
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: logged straight back in (account %s, no password)"), *S.Accounts[I].Id);
	return true;
}

// ---------------------------------------------------------------- planets

namespace
{
	constexpr int32 MaxPlanets = 30;

	FString PlanetsFile() { return Dir() / TEXT("Planets.json"); }

	void SavePlanets()
	{
		const FPlanets& P = PlanetsState();
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("current"), P.Current);
		TArray<TSharedPtr<FJsonValue>> List;
		for (const FPlanet& Pl : P.List)
		{
			TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetStringField(TEXT("id"), Pl.Id);
			J->SetStringField(TEXT("name"), Pl.Name);
			J->SetNumberField(TEXT("seed"), Pl.Seed);
			J->SetStringField(TEXT("created"), Pl.Created);
			List.Add(MakeShared<FJsonValueObject>(J));
		}
		Root->SetArrayField(TEXT("planets"), List);
		FString Out;
		const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Root, W);
		FFileHelper::SaveStringToFile(Out, *PlanetsFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	/** The list of whoever is logged in (their name's planet first, made the first time it's asked for). */
	FPlanets& Planets()
	{
		FPlanets& P = PlanetsState();
		const FString Id = GetId();
		if (P.ForId == Id) return P;
		P = FPlanets();
		P.ForId = Id;
		if (Id.IsEmpty()) return P;
		FString Text;
		TSharedPtr<FJsonObject> J;
		if (FFileHelper::LoadFileToString(Text, *PlanetsFile()) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) && J.IsValid())
		{
			J->TryGetStringField(TEXT("current"), P.Current);
			const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
			if (J->TryGetArrayField(TEXT("planets"), List))
			{
				for (const TSharedPtr<FJsonValue>& V : *List)
				{
					const TSharedPtr<FJsonObject>* O = nullptr;
					if (!V.IsValid() || !V->TryGetObject(O)) continue;
					FPlanet Pl;
					(*O)->TryGetStringField(TEXT("id"), Pl.Id);
					(*O)->TryGetStringField(TEXT("name"), Pl.Name);
					(*O)->TryGetNumberField(TEXT("seed"), Pl.Seed);
					(*O)->TryGetStringField(TEXT("created"), Pl.Created);
					if (!Pl.Id.IsEmpty() && Pl.Seed != 0 && !P.List.ContainsByPredicate([&Pl](const FPlanet& X) { return X.Id == Pl.Id; })) P.List.Add(Pl);
				}
			}
		}
		if (!P.List.ContainsByPredicate([](const FPlanet& X) { return X.Id == TEXT("home"); }))
		{
			const FAccount& A = St().Accounts[St().Current];
			FPlanet Home;
			Home.Id = TEXT("home");
			Home.Name = FString::Printf(TEXT("%s的星球"), *A.Name);
			Home.Seed = A.Seed;
			Home.Created = A.Created;
			P.List.Insert(Home, 0);
			SavePlanets();
		}
		if (!P.List.ContainsByPredicate([&P](const FPlanet& X) { return X.Id == P.Current; })) P.Current = TEXT("home");
		return P;
	}

	bool CleanName(const FString& In, FString& Out, FString& Why)
	{
		Out = In.TrimStartAndEnd();
		if (Out.IsEmpty()) { Why = TEXT("先起个名字。"); return false; }
		if (Out.Len() > 24) { Why = TEXT("星球的名字最多 24 个字。"); return false; }
		for (const TCHAR C : Out) if (C < 32 || C == 127) { Why = TEXT("名字里有看不见的字符。"); return false; }
		return true;
	}
}

TArray<FPlanet> GetPlanets()
{
	if (!IsLoggedIn()) return {};
	return Planets().List;
}

FPlanet CurrentPlanet()
{
	if (St().bVisiting)
	{
		FPlanet V;
		V.Id = St().Visit.Pid;
		V.Name = St().Visit.Name;
		V.Seed = St().Visit.Seed;
		return V;
	}
	if (!IsLoggedIn()) return FPlanet();
	FPlanets& P = Planets();
	for (const FPlanet& Pl : P.List) if (Pl.Id == P.Current) return Pl;
	return P.List.Num() ? P.List[0] : FPlanet();
}

bool AddPlanet(const FString& InName, FPlanet& Out, FString& OutWhy)
{
	if (!IsLoggedIn()) { OutWhy = TEXT("先登录。"); return false; }
	FPlanets& P = Planets();
	FString Name;
	if (!CleanName(InName, Name, OutWhy)) return false;
	if (P.List.Num() >= MaxPlanets) { OutWhy = FString::Printf(TEXT("最多 %d 颗星球。"), MaxPlanets); return false; }
	// A good seed (see GoodSeeds) none of their planets grows from yet
	TArray<int32> Free;
	for (const int32 Seed : GoodSeeds) if (!P.List.ContainsByPredicate([Seed](const FPlanet& X) { return X.Seed == Seed; })) Free.Add(Seed);
	if (Free.Num() == 0) { OutWhy = TEXT("没有新的星球可以长了。"); return false; }
	FPlanet Pl;
	do { Pl.Id = TEXT("p") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8).ToLower(); }
	while (P.List.ContainsByPredicate([&Pl](const FPlanet& X) { return X.Id == Pl.Id; }));
	Pl.Name = Name;
	Pl.Seed = Free[FMath::RandRange(0, Free.Num() - 1)];
	Pl.Created = FDateTime::UtcNow().ToIso8601();
	P.List.Add(Pl);
	SavePlanets();
	IFileManager::Get().MakeDirectory(*PlanetDir(Pl.Id), true);
	Out = Pl;
	return true;
}

bool RenamePlanet(const FString& Id, const FString& InName, FString& OutWhy)
{
	if (!IsLoggedIn()) { OutWhy = TEXT("先登录。"); return false; }
	FString Name;
	if (!CleanName(InName, Name, OutWhy)) return false;
	for (FPlanet& Pl : Planets().List)
	{
		if (Pl.Id != Id) continue;
		Pl.Name = Name;
		SavePlanets();
		return true;
	}
	OutWhy = TEXT("没有这颗星球。");
	return false;
}

bool SetCurrentPlanet(const FString& Id)
{
	if (!IsLoggedIn()) return false;
	FPlanets& P = Planets();
	if (!P.List.ContainsByPredicate([&Id](const FPlanet& X) { return X.Id == Id; })) return false;
	P.Current = Id;
	St().bVisiting = false;
	SavePlanets();
	return true;
}

FString PlanetDir(const FString& Id)
{
	return Id.IsEmpty() || Id == TEXT("home") ? Dir() : Dir() / TEXT("Planets") / Id;
}

FString WorldDir()
{
	if (St().bVisiting) return VisitDir(St().Visit.Owner, St().Visit.Pid);
	if (!IsLoggedIn()) return Dir();
	return PlanetDir(Planets().Current);
}

FString VisitDir(const FString& Owner, const FString& Pid)
{
	return Dir() / TEXT("Visits") / (Sha1Hex(TEXT("tinyplanet-visit:") + NameKey(Owner) + TEXT("/") + Pid).Left(12));
}

void BeginVisit(const FVisit& Visit)
{
	if (!IsLoggedIn() || Visit.Seed == 0) return;
	St().Visit = Visit;
	St().bVisiting = true;
}

void EndVisit() { St().bVisiting = false; }
bool IsVisiting() { return St().bVisiting && IsLoggedIn(); }
FVisit GetVisit() { return St().bVisiting ? St().Visit : FVisit(); }

void SetNote(const FString& Note) { St().Note = Note; }

FString TakeNote()
{
	FString N = MoveTemp(St().Note);
	St().Note.Reset();
	return N;
}
}
