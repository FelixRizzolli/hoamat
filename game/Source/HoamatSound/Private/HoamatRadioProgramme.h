#pragma once

#include "CoreMinimal.h"
#include "HoamatRadioSubsystem.h"
#include "HoamatSoundData.h"
#include <memory>

struct FHoamatRadioWhen
{
	TArray<FIntPoint> Minutes; // of the day, from..to, may go past midnight
	TArray<FName> Seasons, Weekdays, Weathers;
	FVector2f Celsius = FVector2f(-100, 100), Reputation = FVector2f(-1000, 1000);
	TMap<FName, TArray<FName>> Hooks;
	FName Event;
	float EventDays = 0;

	bool IsAny() const { return Minutes.IsEmpty() && Seasons.IsEmpty() && Weekdays.IsEmpty() && Weathers.IsEmpty() && Hooks.IsEmpty() && Event.IsNone(); }
};

using FHoamatTexts = TMap<FName, FString>; // de, it, en, dialect

struct FHoamatRadioSong { FName Id; FHoamatTexts Title; FHoamatRadioWhen When; std::shared_ptr<const HoamatDsp::FSong> Score; };
struct FHoamatRadioItem
{
	FName Id, Kind, Voice;
	FHoamatRadioWhen When;
	int32 Priority = 1;
	float AgainHours = 6, DelayMinutes = 0;
	FHoamatTexts Text;
};
struct FHoamatRadioStation
{
	FName Id;
	float Frequency = 0;
	FString Name;
	FHoamatTexts About, Claim;
	/** Language of the voices: de, it or dialect */
	FString Spoken;
	FIntPoint Hours = FIntPoint(0, 1440);
	TMap<FName, FString> Voices;
	TArray<FHoamatRadioSong> Songs;
	TArray<FHoamatRadioItem> Items;
	std::shared_ptr<const HoamatDsp::FSong> Jingle, Bed;
};

struct FHoamatRadioEntry
{
	enum class EKind : uint8 { Song, Jingle, Item };
	EKind Kind = EKind::Song;
	int32 Index = 0;
	int32 Number = 0;
	double Start = 0;
	float Seconds = 0;
};

/** What the world looks like for a condition */
struct FHoamatRadioNow
{
	FDateTime Time;
	float Celsius = 15;
	const FHoamatRadioWorld* World = nullptr;
	const FHoamatRadioState* State = nullptr;
};

/** The stations and what they play. Every station goes on by itself; it is only worked out when somebody listens. */
class FHoamatRadioProgramme
{
public:
	explicit FHoamatRadioProgramme(uint32 Seed);

	TArray<FHoamatRadioStation> Stations; // by frequency
	TArray<FString> Problems;

	int32 Find(FName Station) const { return Stations.IndexOfByPredicate([Station](const FHoamatRadioStation& One) { return One.Id == Station; }); }
	bool IsOnAir(int32 Station, const FDateTime& Time) const;
	/** Seconds: the clock of the listener, goes on evenly. Heard is written for the items that come on. */
	const FHoamatRadioEntry& At(int32 Station, double Seconds, const FHoamatRadioNow& Now, TMap<FName, FDateTime>& Heard);
	std::shared_ptr<const HoamatDsp::FSong> ScoreOf(int32 Station, const FHoamatRadioEntry& Entry) const;

	static bool Fits(const FHoamatRadioWhen& When, const FHoamatRadioNow& Now, float DelayMinutes = 0);
	/** In the language of the game, or first in the given one */
	static FString Pick(const FHoamatTexts& Texts, const FString& First = FString());
	int32 ChooseItem(int32 Station, const FHoamatRadioNow& Now, const TMap<FName, FDateTime>& Heard) const;

private:
	struct FRun { TArray<FHoamatRadioEntry> Coming; FHoamatRadioEntry Current; bool bStarted = false; int32 SongsSinceTalk = 0, LastSong = -1, Number = 0; };
	void Plan(int32 Station, const FHoamatRadioNow& Now, TMap<FName, FDateTime>& Heard);
	int32 ChooseSong(int32 Station, const FHoamatRadioNow& Now);
	TArray<FRun> Runs;
	FRandomStream Random;
};
