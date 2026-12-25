#pragma once

#include "CoreMinimal.h"
#include "HoamatTaskData.h"

enum class ERepairStage : uint8
{
	/** Lies there as it broke */
	Broken,
	/** Tape and a cone, nobody works */
	Secured,
	/** The crew is there */
	Working,
	Whole
};

struct HOAMATTASKS_API FRepairKind
{
	FName Id;
	FTaskText Name;
	FName Crew;
	/** Hours until somebody has seen it and secures it, and until work may begin */
	float SecureHours = 2, WaitHours = 12;
	/** Working minutes for one piece */
	int32 Minutes = 60;
	/** What the damage costs, for paying it */
	int32 Cents = 0;
	/** 0 to 100, what the town holds against the player for one */
	float Guilt = 2;
	/** What people and radio remember, for example fence_broken */
	FName Deed;
};

struct HOAMATTASKS_API FRepairCrew
{
	FName Id;
	FTaskText Name;
	int32 From = 450, To = 1020;
	bool bWeekend = false;
	/** So many places at the same time */
	int32 Teams = 1;
	/** Vehicle and things that stand there while they work */
	FName Vehicle, Prop;
};

/** Everything of one kind that broke at one place */
struct HOAMATTASKS_API FRepairSite
{
	int32 Id = 0;
	FName Kind, Town;
	FVector2D At = FVector2D::ZeroVector;
	/** Ids of HoamatSave's damage list */
	TArray<int64> Things;
	int32 Count = 0;
	int64 Broke = 0;
	/** Working minutes still to do */
	float Left = 0;
	ERepairStage Stage = ERepairStage::Broken;
	bool bPaid = false;
	/** Guilt that goes when it is whole */
	float Guilt = 0;
	/** The player did it, but nobody has seen it yet: guilt of these pieces, not counted */
	float Hidden = 0;
};

struct HOAMATTASKS_API FRepairNews
{
	int32 Site = 0;
	ERepairStage Stage = ERepairStage::Broken;
	FName Kind;
	FVector2D At = FVector2D::ZeroVector;
	/** Secured: whoever found it suspects the player, although nobody saw him */
	bool bComplaint = false;
	/** Filled for Whole: these are repaired now */
	TArray<int64> Things;
};

/** Broken things are mended by crews in their working hours, and the towns forgive day by day. */
class HOAMATTASKS_API FHoamatRepair
{
public:
	bool Read(const FString& Json, const FTaskData& InData, TArray<FString>& Problems);
	void Reset(int64 Minute);

	/** Returns the site, 0 for an unknown kind. Guilt only if somebody saw the player do it; else it stays hidden in the site. */
	int32 Broke(FName Kind, int64 Thing, const FVector2D& At, int64 Minute, bool bPlayerSeen, bool bByPlayer = false);

	/**
	 * Somebody has seen or heard the player there. Hidden guilt within Metres and the last Minutes counts now.
	 * Sites that nobody knew of come back, for the deed.
	 */
	TArray<int32> Witnessed(const FVector2D& At, float Metres, int64 Minute, int32 Minutes, float Certainty);

	/** Works through all hours since the last call, also after sleeping for a week */
	void Advance(const FTaskMoment& Moment);

	/** What it costs to make it good; the crew comes sooner and the town forgives */
	int32 CostOf(int32 Site) const;
	void SetPaid(int32 Site);
	/** The player lends a hand for some working minutes */
	void Help(int32 Site, float Minutes);

	/** 0 to 100 by town */
	float GuiltOf(FName Town) const { return Guilt.FindRef(Town); }
	/** 0 to 1 for the police, from the town nearest to a place */
	float KnownAt(const FVector2D& At) const;
	/** For a good deed */
	void Forgive(FName Town, float Points);

	const TArray<FRepairSite>& All() const { return Sites; }
	const FRepairSite* Find(int32 Site) const;
	const FRepairKind* Kind(FName Id) const { return Kinds.Find(Id); }
	const FRepairCrew* Crew(FName Id) const { return Crews.Find(Id); }

	TArray<FRepairNews> News;

	void Save(FJsonObject& Out) const;
	void Load(const FJsonObject* In, int64 Minute);

private:
	const FTaskData* Data = nullptr;
	TMap<FName, FRepairKind> Kinds;
	TMap<FName, FRepairCrew> Crews;
	float GuiltPerDay = 6, JoinMetres = 15, PaidFactor = 0.25f;
	TArray<FRepairSite> Sites;
	TMap<FName, float> Guilt;
	int64 Done = 0;
	int32 LastId = 0;

	void SetStage(FRepairSite& Site, ERepairStage Stage);
	void Blame(FRepairSite& Site, float Part);
	FName TownAt(const FVector2D& At) const;
};
