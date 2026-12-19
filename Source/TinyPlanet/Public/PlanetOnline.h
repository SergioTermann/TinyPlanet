// Playing online: talking to the TinyPlanet game server (Server/tinyplanet_server.py).
//
// A player who is logged in on this device can also sign in to a server under the same name (a password of
// its own, at least 4 characters). Then:
//   - their planet list goes up to the server (name, seed, and what changes each planet: wish edits and named
//     places), and is kept up to date while they play;
//   - they can look someone up by name, see that person's planets and ask to visit one; the owner says yes or no;
//   - a yes lets them download that planet and walk it (read-only), and write in its guestbook.
// Memo boards, notes, photos, the AI key and settings never leave the device. The server address, the name and
// the sign-in token are kept in Saved/Users/<id>/Online.json.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "PlanetUser.h"

namespace PlanetOnline
{
	struct FResult
	{
		bool bOk = false;
		int32 Code = 0;               // HTTP status (0 = no answer)
		FString Error;                // what went wrong, in words for the player
		TSharedPtr<FJsonObject> Json;
	};
	using FDone = TFunction<void(const FResult&)>;

	/** A visit request, from either side. */
	struct FRequest
	{
		int32 Id = 0;
		FString Pid, Planet;          // the planet (its owner's id for it, its name)
		FString Who;                  // incoming: the visitor; outgoing: the owner
		FString Status;               // pending / approved / denied
		FString Message;
	};

	/** Someone's planet as a visitor sees it in the list. */
	struct FTheirPlanet
	{
		FString Pid, Name;
		FString Status;               // none / pending / approved / denied / mine
		int32 VisitId = 0;
	};

	/** A guestbook line. */
	struct FNote
	{
		FString Author, Text;
		double Created = 0.0;
	};

	// ---- Signing in ----
	FString GetServer();
	/** http://host:port (http only for this computer and the local network; https anywhere). */
	bool SetServer(const FString& Url, FString& OutWhy);
	bool IsSignedIn();
	/** Signs in under the logged-in name; bCreate makes the account when the server has none by that name. */
	void SignIn(const FString& Password, bool bCreate, FDone Done);
	void SignOut();
	/** The last thing that happened, for the panel ("已联机：…", "连不上服务器"…). */
	FString GetStatus();
	bool IsBusy();

	// ---- What the panel shows (Refresh fills it) ----
	void Refresh(TFunction<void()> Done = nullptr);
	const TArray<FRequest>& Incoming();
	const TArray<FRequest>& Outgoing();
	int32 PendingCount();

	// ---- Requests ----
	void UploadPlanet(const PlanetUser::FPlanet& Planet, FDone Done = nullptr);
	void UploadAll();
	void FindPlayer(const FString& Name, TFunction<void(bool bOk, const FString& Why, const FString& Owner, const TArray<FTheirPlanet>& Planets)> Done);
	void RequestVisit(const FString& Owner, const FString& Pid, const FString& Message, FDone Done);
	/** approve / deny / revoke (the owner), cancel (the visitor). */
	void Decide(int32 VisitId, const FString& Action, FDone Done);
	/** Downloads the planet into PlanetUser::VisitDir; Out is ready for PlanetUser::BeginVisit. */
	void Download(const FString& Owner, const FString& Pid, TFunction<void(bool bOk, const FString& Why, const PlanetUser::FVisit& Out)> Done);
	void GetNotes(const FString& Owner, const FString& Pid, TFunction<void(bool bOk, const FString& Why, const TArray<FNote>& Notes)> Done);
	void AddNote(const FString& Owner, const FString& Pid, const FString& Text, FDone Done);

	/** The name this device is signed in under on the server. */
	FString GetName();

	// ---- Live room: everyone on the same planet right now (its owner and the visitors they approved) ----
	/** Sends where this player is and how they stand; the answer has the others ("players") and new chat lines. */
	void LiveUpdate(const FString& Owner, const FString& Pid, const TSharedPtr<FJsonObject>& State, int64 ChatAfter, FDone Done);
	void LiveSay(const FString& Owner, const FString& Pid, const FString& Text, FDone Done);
	void LiveLeave();
	/** Check the planets for changes now instead of at the next 15 s round (a wish just came true). */
	void UploadSoon();

	/** Every frame: now and then checks for new requests and answers (Notify says so), and uploads changed planets. */
	void Tick(float DeltaSeconds, TFunction<void(const FString&)> Notify);
}
