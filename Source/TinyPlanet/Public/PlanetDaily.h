#pragma once

#include "CoreMinimal.h"

enum class EPlanetActivity : uint8;

/** Everyday things the explorer can do anywhere, on the number keys 1-8 (see PlanetDaily.cpp). */
namespace PlanetDaily
{
	constexpr int32 Num = 8;

	struct FDailyInfo
	{
		EPlanetActivity Activity;
		const TCHAR* Name;
		const TCHAR* Short;
		const TCHAR* Desc;
		FLinearColor Color;
	};
	const FDailyInfo& Get(int32 Index);
	int32 IndexOf(EPlanetActivity A);

	// Phone contacts and what they talk about (a line starting with '>' is the explorer)
	int32 NumContacts();
	const TCHAR* ContactName(int32 C);
	const TCHAR* ContactShort(int32 C);
	FLinearColor ContactColor(int32 C);
	int32 NumLines(int32 C);
	const TCHAR* Line(int32 C, int32 I);

	// The day's plan shown on the watch
	struct FScheduleItem { int32 Minute; const TCHAR* Text; };
	const TArray<FScheduleItem>& Schedule();

	// Documents typed on the laptop
	int32 NumDocs();
	const TCHAR* DocTitle(int32 D);
	const TCHAR* DocText(int32 D);
}

/** The action bar (page 1 of the skill bar): moving and handling things, on the number keys 1-8. */
namespace PlanetActions
{
	constexpr int32 Num = 8;
	enum : int32 { Dash, PickUp, Stash, TakeOut, PutDown, Throw, JumpUp, Use };
	struct FActionInfo
	{
		const TCHAR* Name;
		const TCHAR* Short;
		const TCHAR* Desc;
		FLinearColor Color;
	};
	const FActionInfo& Get(int32 Index);
	constexpr int32 BackpackSize = 8;
	constexpr float BackpackMaxMass = 15.f;    // kg in total
	constexpr float BackpackMaxVolume = 30.f;  // litres in total (a 30 L day pack)
	constexpr float MaxLiftMass = 18.f;        // kg: heavier than this can only be pushed
	constexpr float NoSprintMass = 8.f;        // kg in your arms: no sprinting or dashing
}
