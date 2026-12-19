// Who is playing on this device. The name picks the planet (the same name gives the same planet on every
// device), and everything personal — memo boards, sticky notes, photos, what objects remember, the world's
// edits, the Claude key, unlocked places, the look and the clock city — is kept apart per name, under
// Saved/Users/<id>/ (settings in Settings.json, see GetSetting). Accounts live on the device only
// (Saved/Users/Accounts.json); a password is optional and only its salted hash is kept.
#pragma once

#include "CoreMinimal.h"

namespace PlanetUser
{
	/** Someone has logged in this run (the login screen, or the last one in when they set no password). */
	bool IsLoggedIn();
	FString GetName();
	FString GetId();

	/** The planet to build: whoever is logged in; before that the last one in (or the default planet). */
	int32 GetSeed();
	int32 SeedFor(const FString& Name);

	/** This user's own folder (full path; a throw-away guest folder before anyone logs in). */
	FString Dir();
	/** This user's own settings section, e.g. "TinyPlanet.Look" -> "TinyPlanet.Look.u_<id>" (the old settings file;
	 *  only read now, to carry what was set there over into the settings below). */
	FString Section(const TCHAR* Base);

	/**
	 * A setting of this player's own, in Saved/Users/<id>/Settings.json — a file of the game's own, so it lasts on a
	 * phone too (the engine's settings file is never written there). The first time a key is missing it is taken
	 * from the old settings file (this user's section of Base) and kept. false = not set.
	 */
	bool GetSetting(const TCHAR* Base, const TCHAR* Key, FString& Out);
	void SetSetting(const TCHAR* Base, const TCHAR* Key, const FString& Value);
	/** The same for the whole device (Saved/Users/Device.json): the sound. */
	bool GetDeviceSetting(const TCHAR* Base, const TCHAR* Key, FString& Out);
	void SetDeviceSetting(const TCHAR* Base, const TCHAR* Key, const FString& Value);

	FString LastName();
	bool Exists(const FString& Name);
	bool HasPassword(const FString& Name);
	int32 NumAccounts();

	/**
	 * Logs in. A new name makes a new account (and planet); with a password typed, an account that had none
	 * gets it. false + why when the name is unusable or the password wrong. OutMessage says what happened.
	 */
	bool Login(const FString& Name, const FString& Password, FString& OutMessage, bool* bOutCreated = nullptr);
	void Logout();
	/** Once per run: logs the last one in again when they set no password. */
	bool TryAutoLogin();

	// ---------- This player's planets (Planets.json in their folder) ----------
	// The first is the planet their name grows ("home", whose files stay where they always were); more can be
	// added, each from a seed of its own. What changes a planet (wish edits, named places, what objects remember)
	// is kept per planet; memo boards, notes, photos and settings belong to the person and go everywhere with them.
	struct FPlanet
	{
		FString Id;        // "home", or "p" + a few hex digits
		FString Name;
		int32 Seed = 0;
		FString Created;
	};
	TArray<FPlanet> GetPlanets();
	/** The planet being played: theirs, or while visiting the one visited (Id = its owner's id for it). */
	FPlanet CurrentPlanet();
	bool AddPlanet(const FString& Name, FPlanet& Out, FString& OutWhy);
	bool RenamePlanet(const FString& Id, const FString& Name, FString& OutWhy);
	/** Which of their planets to play; takes effect when the level is built again. */
	bool SetCurrentPlanet(const FString& Id);
	/** One of their own planets' folder for world files (home: their own folder). */
	FString PlanetDir(const FString& Id);
	/** The folder of the planet being played: wish edits, named places, what objects remember. */
	FString WorldDir();

	// ---------- Visiting someone else's planet (downloaded from the game server; see PlanetOnline) ----------
	struct FVisit
	{
		FString Owner;     // their name
		FString Pid;       // their id for the planet
		FString Name;      // the planet's name
		int32 Seed = 0;
	};
	/** Plays this planet from the next level load on, from the files in VisitDir (read-only). */
	void BeginVisit(const FVisit& Visit);
	void EndVisit();
	bool IsVisiting();
	FVisit GetVisit();
	/** Where a visited planet's files are put (inside the visitor's own folder). */
	FString VisitDir(const FString& Owner, const FString& Pid);

	/** A line for whoever arrives on the planet after the login screen reloads it (shown once). */
	void SetNote(const FString& Note);
	FString TakeNote();
}
