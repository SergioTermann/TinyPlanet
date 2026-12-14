#include "PlanetClock.h"

namespace
{
	int32 Dow(const FDateTime& D) { return int32(D.GetDayOfWeek()); }   // Monday = 0 ... Sunday = 6
	constexpr int32 Sun = 6, Thu = 3, Fri = 4;

	/** N-th given weekday of a month (N = 1..4), at 00:00. */
	FDateTime NthWeekday(int32 Y, int32 M, int32 W, int32 N)
	{
		const FDateTime First(Y, M, 1);
		const int32 Off = (W - Dow(First) + 7) % 7;
		return FDateTime(Y, M, 1 + Off + 7 * (N - 1));
	}

	FDateTime LastWeekday(int32 Y, int32 M, int32 W)
	{
		const int32 Days = FDateTime::DaysInMonth(Y, M);
		const FDateTime Last(Y, M, Days);
		return FDateTime(Y, M, Days - (Dow(Last) - W + 7) % 7);
	}

	FDateTime At(const FDateTime& Day, double Hours) { return Day + FTimespan::FromHours(Hours); }
}

const TArray<FPlanetCity>& PlanetClock::Cities()
{
	using E = EPlanetDst;
	static const TArray<FPlanetCity> List = {
		// key                name                region       lat       lon     offset  dst
		{ TEXT("Beijing"),    TEXT("北京"),       TEXT("亚洲"),  39.90f,  116.40f,  8.f,   E::None },
		{ TEXT("Shanghai"),   TEXT("上海"),       TEXT("亚洲"),  31.23f,  121.47f,  8.f,   E::None },
		{ TEXT("HongKong"),   TEXT("香港"),       TEXT("亚洲"),  22.32f,  114.17f,  8.f,   E::None },
		{ TEXT("Taipei"),     TEXT("台北"),       TEXT("亚洲"),  25.03f,  121.56f,  8.f,   E::None },
		{ TEXT("Lhasa"),      TEXT("拉萨"),       TEXT("亚洲"),  29.65f,   91.12f,  8.f,   E::None },
		{ TEXT("Urumqi"),     TEXT("乌鲁木齐"),   TEXT("亚洲"),  43.83f,   87.62f,  8.f,   E::None },
		{ TEXT("Tokyo"),      TEXT("东京"),       TEXT("亚洲"),  35.68f,  139.69f,  9.f,   E::None },
		{ TEXT("Seoul"),      TEXT("首尔"),       TEXT("亚洲"),  37.57f,  126.98f,  9.f,   E::None },
		{ TEXT("Singapore"),  TEXT("新加坡"),     TEXT("亚洲"),   1.35f,  103.82f,  8.f,   E::None },
		{ TEXT("Bangkok"),    TEXT("曼谷"),       TEXT("亚洲"),  13.76f,  100.50f,  7.f,   E::None },
		{ TEXT("NewDelhi"),   TEXT("新德里"),     TEXT("亚洲"),  28.61f,   77.21f,  5.5f,  E::None },
		{ TEXT("Kathmandu"),  TEXT("加德满都"),   TEXT("亚洲"),  27.72f,   85.32f,  5.75f, E::None },
		{ TEXT("Dubai"),      TEXT("迪拜"),       TEXT("亚洲"),  25.20f,   55.27f,  4.f,   E::None },
		{ TEXT("Moscow"),     TEXT("莫斯科"),     TEXT("欧洲"),  55.76f,   37.62f,  3.f,   E::None },
		{ TEXT("Istanbul"),   TEXT("伊斯坦布尔"), TEXT("欧洲"),  41.01f,   28.98f,  3.f,   E::None },
		{ TEXT("Athens"),     TEXT("雅典"),       TEXT("欧洲"),  37.98f,   23.73f,  2.f,   E::EU },
		{ TEXT("Berlin"),     TEXT("柏林"),       TEXT("欧洲"),  52.52f,   13.40f,  1.f,   E::EU },
		{ TEXT("Paris"),      TEXT("巴黎"),       TEXT("欧洲"),  48.86f,    2.35f,  1.f,   E::EU },
		{ TEXT("London"),     TEXT("伦敦"),       TEXT("欧洲"),  51.51f,   -0.13f,  0.f,   E::EU },
		{ TEXT("Reykjavik"),  TEXT("雷克雅未克"), TEXT("欧洲"),  64.15f,  -21.94f,  0.f,   E::None },
		{ TEXT("Longyearbyen"), TEXT("朗伊尔城(北极)"), TEXT("极地"), 78.22f, 15.65f, 1.f, E::EU },
		{ TEXT("Cairo"),      TEXT("开罗"),       TEXT("非洲"),  30.04f,   31.24f,  2.f,   E::Egypt },
		{ TEXT("Nairobi"),    TEXT("内罗毕"),     TEXT("非洲"),  -1.29f,   36.82f,  3.f,   E::None },
		{ TEXT("Lagos"),      TEXT("拉各斯"),     TEXT("非洲"),   6.52f,    3.38f,  1.f,   E::None },
		{ TEXT("Johannesburg"), TEXT("约翰内斯堡"), TEXT("非洲"), -26.20f, 28.05f,  2.f,   E::None },
		{ TEXT("NewYork"),    TEXT("纽约"),       TEXT("美洲"),  40.71f,  -74.01f, -5.f,   E::US },
		{ TEXT("Toronto"),    TEXT("多伦多"),     TEXT("美洲"),  43.65f,  -79.38f, -5.f,   E::US },
		{ TEXT("Chicago"),    TEXT("芝加哥"),     TEXT("美洲"),  41.88f,  -87.63f, -6.f,   E::US },
		{ TEXT("MexicoCity"), TEXT("墨西哥城"),   TEXT("美洲"),  19.43f,  -99.13f, -6.f,   E::None },
		{ TEXT("LosAngeles"), TEXT("洛杉矶"),     TEXT("美洲"),  34.05f, -118.24f, -8.f,   E::US },
		{ TEXT("Vancouver"),  TEXT("温哥华"),     TEXT("美洲"),  49.28f, -123.12f, -8.f,   E::US },
		{ TEXT("Anchorage"),  TEXT("安克雷奇"),   TEXT("美洲"),  61.22f, -149.90f, -9.f,   E::US },
		{ TEXT("Honolulu"),   TEXT("檀香山"),     TEXT("美洲"),  21.31f, -157.86f, -10.f,  E::None },
		{ TEXT("SaoPaulo"),   TEXT("圣保罗"),     TEXT("美洲"), -23.55f,  -46.63f, -3.f,   E::None },
		{ TEXT("BuenosAires"), TEXT("布宜诺斯艾利斯"), TEXT("美洲"), -34.60f, -58.38f, -3.f, E::None },
		{ TEXT("Santiago"),   TEXT("圣地亚哥"),   TEXT("美洲"), -33.45f,  -70.67f, -4.f,   E::Chile },
		{ TEXT("Sydney"),     TEXT("悉尼"),       TEXT("大洋洲"), -33.87f, 151.21f, 10.f,  E::AU },
		{ TEXT("Melbourne"),  TEXT("墨尔本"),     TEXT("大洋洲"), -37.81f, 144.96f, 10.f,  E::AU },
		{ TEXT("Perth"),      TEXT("珀斯"),       TEXT("大洋洲"), -31.95f, 115.86f,  8.f,  E::None },
		{ TEXT("Auckland"),   TEXT("奥克兰"),     TEXT("大洋洲"), -36.85f, 174.76f, 12.f,  E::NZ },
		{ TEXT("McMurdo"),    TEXT("麦克默多站(南极)"), TEXT("极地"), -77.85f, 166.67f, 12.f, E::NZ },
	};
	return List;
}

int32 PlanetClock::FindCity(const FString& Key)
{
	const TArray<FPlanetCity>& L = Cities();
	for (int32 i = 0; i < L.Num(); ++i)
	{
		if (Key.Equals(L[i].Key, ESearchCase::IgnoreCase)) return i;
	}
	return INDEX_NONE;
}

bool PlanetClock::IsDst(const FPlanetCity& C, const FDateTime& Utc)
{
	const int32 Y = Utc.GetYear();
	const double S = C.StdOffset;
	switch (C.Dst)
	{
	case EPlanetDst::US:    // 2nd Sunday of March 02:00 -> 1st Sunday of November 02:00 (local)
		return Utc >= At(NthWeekday(Y, 3, Sun, 2), 2.0 - S) && Utc < At(NthWeekday(Y, 11, Sun, 1), 1.0 - S);
	case EPlanetDst::EU:    // last Sunday of March -> last Sunday of October, 01:00 UTC
		return Utc >= At(LastWeekday(Y, 3, Sun), 1.0) && Utc < At(LastWeekday(Y, 10, Sun), 1.0);
	case EPlanetDst::AU:    // southern summer: 1st Sunday of October -> 1st Sunday of April, 02:00 standard time
		return Utc >= At(NthWeekday(Y, 10, Sun, 1), 2.0 - S) || Utc < At(NthWeekday(Y, 4, Sun, 1), 2.0 - S);
	case EPlanetDst::NZ:    // last Sunday of September -> 1st Sunday of April
		return Utc >= At(LastWeekday(Y, 9, Sun), 2.0 - S) || Utc < At(NthWeekday(Y, 4, Sun, 1), 2.0 - S);
	case EPlanetDst::Chile: // 1st Sunday of September 04:00 UTC -> 1st Sunday of April 03:00 UTC
		return Utc >= At(NthWeekday(Y, 9, Sun, 1), 4.0) || Utc < At(NthWeekday(Y, 4, Sun, 1), 3.0);
	case EPlanetDst::Egypt: // last Friday of April 00:00 -> last Thursday of October 24:00 (local)
		return Utc >= At(LastWeekday(Y, 4, Fri), -S) && Utc < At(LastWeekday(Y, 10, Thu), 24.0 - (S + 1.0));
	default:
		return false;
	}
}

float PlanetClock::UtcOffset(const FPlanetCity& C, const FDateTime& Utc)
{
	return C.StdOffset + (IsDst(C, Utc) ? 1.f : 0.f);
}

FDateTime PlanetClock::LocalTime(const FPlanetCity& C, const FDateTime& Utc)
{
	return Utc + FTimespan::FromHours(UtcOffset(C, Utc));
}

void PlanetClock::SunPosition(const FDateTime& Utc, float LatDeg, float LonDeg, float& OutElevation, float& OutAzimuth)
{
	// Low-precision solar ephemeris (Astronomical Almanac), good to ~0.01 degrees for this century.
	const double N = Utc.GetJulianDay() - 2451545.0;
	const double L = FMath::Fmod(280.460 + 0.9856474 * N, 360.0);
	const double G = FMath::DegreesToRadians(FMath::Fmod(357.528 + 0.9856003 * N, 360.0));
	const double Lambda = FMath::DegreesToRadians(L + 1.915 * FMath::Sin(G) + 0.020 * FMath::Sin(2.0 * G));
	const double Eps = FMath::DegreesToRadians(23.439 - 0.0000004 * N);
	const double RA = FMath::Atan2(FMath::Cos(Eps) * FMath::Sin(Lambda), FMath::Cos(Lambda));
	const double Dec = FMath::Asin(FMath::Sin(Eps) * FMath::Sin(Lambda));
	double Gmst = FMath::Fmod(18.697374558 + 24.06570982441908 * N, 24.0);
	if (Gmst < 0.0) Gmst += 24.0;
	const double HA = FMath::DegreesToRadians(Gmst * 15.0 + LonDeg) - RA;
	const double Lat = FMath::DegreesToRadians(LatDeg);
	const double SinAlt = FMath::Sin(Lat) * FMath::Sin(Dec) + FMath::Cos(Lat) * FMath::Cos(Dec) * FMath::Cos(HA);
	OutElevation = float(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinAlt, -1.0, 1.0))));
	const double East = -FMath::Sin(HA) * FMath::Cos(Dec);
	const double North = FMath::Sin(Dec) * FMath::Cos(Lat) - FMath::Cos(Dec) * FMath::Sin(Lat) * FMath::Cos(HA);
	double Az = FMath::RadiansToDegrees(FMath::Atan2(East, North));
	if (Az < 0.0) Az += 360.0;
	OutAzimuth = float(Az);
}

float PlanetClock::ComputerUtcOffset()
{
	const FTimespan D = FDateTime::Now() - FDateTime::UtcNow();
	return FMath::RoundToFloat(float(D.GetTotalHours()) * 4.f) / 4.f;   // to the quarter hour
}

int32 PlanetClock::GuessComputerCity()
{
	const FDateTime Utc = FDateTime::UtcNow();
	const float Off = ComputerUtcOffset();
	const TArray<FPlanetCity>& L = Cities();
	for (int32 i = 0; i < L.Num(); ++i)
	{
		if (FMath::IsNearlyEqual(UtcOffset(L[i], Utc), Off, 0.01f)) return i;
	}
	return INDEX_NONE;
}
