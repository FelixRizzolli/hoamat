#pragma once

#include "CoreMinimal.h"
#include "HoamatDeeds.h"
#include "HoamatPeopleMind.generated.h"

class FPeopleData;

/** Something a person remembers about the player */
USTRUCT()
struct HOAMATPEOPLE_API FHoamatPersonMemory
{
	GENERATED_BODY()

	UPROPERTY()
	FName What;

	/** Minutes since 1 January 2000, of the last time */
	UPROPERTY()
	int32 Minute = 0;

	UPROPERTY()
	int32 Count = 0;
};

USTRUCT()
struct HOAMATPEOPLE_API FHoamatPersonState
{
	GENERATED_BODY()

	UPROPERTY()
	FName Person;

	/** -100 to 100 */
	UPROPERTY()
	float Opinion = 0;

	/** The worst opinion since the last time everything was forgiven */
	UPROPERTY()
	float Worst = 0;

	UPROPERTY()
	bool bMet = false;

	UPROPERTY()
	TArray<FHoamatPersonMemory> Memories;
};

/**
 * Everything of the people that belongs into a save. Where somebody is is not part of it: the day plan
 * follows from Seed and the date. Names instead of numbers, so that new persons do not break old saves.
 */
USTRUCT()
struct HOAMATPEOPLE_API FHoamatPeopleState
{
	GENERATED_BODY()

	UPROPERTY()
	int64 Seed = 0;

	/** Only persons who have something to remember */
	UPROPERTY()
	TArray<FHoamatPersonState> Persons;

	/** By town */
	UPROPERTY()
	TMap<FName, float> Towns;

	UPROPERTY()
	TMap<FName, FString> Flags;

	UPROPERTY()
	TMap<FName, FName> Hooks;

	/** "person/dialogue" and the day it was last held */
	UPROPERTY()
	TMap<FName, int32> Talks;

	UPROPERTY()
	TArray<FHoamatDeed> Deeds;
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FPeopleHookChanged, FName /*Hook*/, FName /*Old*/, FName /*New*/);

/** What the persons think of the player and what they remember, and the state of flags and hooks */
class HOAMATPEOPLE_API FPeopleMind
{
public:
	TMap<FName, FString> Flags;
	FPeopleHookChanged OnHookChanged;
	FHoamatDeedDone OnDeed;

	void Reset(const FPeopleData& InData);

	float OpinionOf(int32 Person) const { return Persons[Person].Opinion; }
	float TownOpinion(int32 Town) const { return Towns.IsValidIndex(Town) ? Towns[Town] : 0; }
	bool HasMet(int32 Person) const { return Persons[Person].bMet; }
	void Meet(int32 Person) { Persons[Person].bMet = true; }

	/** How often since a minute */
	int32 Remembers(int32 Person, FName What, int32 Since) const;
	void Remember(int32 Person, FName What, int32 Minute);

	/** Changes the opinion of a person and, a little, that of the town */
	void Judge(int32 Person, float Change);
	void JudgeTown(int32 Town, float Change);

	/** Anger fades with the days, faster for forgiving persons. Friends and family hear what happened. */
	void NextDay(int32 Minute);

	/** True once, when somebody who was angry is no longer */
	bool TakeForgiveness(int32 Person);

	/** Writes down what the player did */
	void NoteDeed(FName What, const FVector& Location, FName Person, int32 Minute, bool bSeen);
	const TArray<FHoamatDeed>& Deeds() const { return Done; }
	const FHoamatDeed* FindDeed(FName What, int32 Since, bool bOnlySeen) const;

	FName HookState(FName Hook) const;
	bool SetHook(FName Hook, FName State);

	int32 LastTalk(int32 Person, FName Dialogue) const;
	void NoteTalk(int32 Person, FName Dialogue, int32 Day);

	void Save(FHoamatPeopleState& Out) const;
	void Load(const FHoamatPeopleState& In);

private:
	const FPeopleData* Data = nullptr;
	TArray<FHoamatPersonState> Persons;
	TArray<float> Towns;
	TMap<FName, FName> Hooks;
	TMap<FName, int32> Talks;
	TArray<FHoamatDeed> Done;

	FName TalkKey(int32 Person, FName Dialogue) const;
};
