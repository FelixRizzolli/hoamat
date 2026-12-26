#pragma once

#include "CoreMinimal.h"
#include "HoamatPeopleInterfaces.h"
#include "HoamatPeopleRoutes.h"

class UHoamatPeopleSettings;

enum class EPeopleEntry : uint8
{
	/** From the daily plan */
	Block,
	/** Chosen for free time */
	Free,
	Sleep,
	/** Not a place: the point where a changed plan starts */
	OnTheWay
};

/** One stay of a person. The way there begins at Arrive - Travel; before that the person stands around at the last place. */
struct FPeopleEntry
{
	/** Minutes since 1 January 2000. From is the end of the entry before. */
	int32 From = 0;
	int32 Arrive = 0;
	int32 End = 0;
	int32 Travel = 0;
	int32 Activity = INDEX_NONE;
	int32 Place = INDEX_NONE;
	int32 Spot = INDEX_NONE;
	const FPeopleBlock* Block = nullptr;
	/** In cm */
	FVector2D Pos = FVector2D::ZeroVector;
	EPeopleEntry Kind = EPeopleEntry::Free;
	EPeopleWay Way = EPeopleWay::Walk;
	bool bMust = false;
	/** Travel comes from the length of the real way */
	bool bMeasured = false;

	int32 Leave() const { return FMath::Max(From, Arrive - Travel); }
};

/** What became of the plans */
struct FPeopleReport
{
	/** Duties that were due and possible */
	int32 Duties = 0;
	int32 Done = 0;
	int32 Late = 0;
	// missed duties by reason
	int32 NoSpot = 0;
	int32 Closed = 0;
	int32 NoPlace = 0;
	int32 TooLate = 0;
	// not missed, but not done
	int32 Overruled = 0;
	int32 BadWeather = 0;
	int32 WishesDropped = 0;
	int32 Replans = 0;
	/** Free time by activity */
	TMap<int32, int32> Free;
	TArray<FString> Notes;

	int32 Missed() const { return NoSpot + Closed + NoPlace + TooLate; }
};

/** Where a person is by the clock */
struct FPeopleWhere
{
	int32 Entry = INDEX_NONE;
	FVector2D Pos = FVector2D::ZeroVector;
	/** 0 to 1 while on the way, below 0 otherwise */
	float Way = -1;
	bool bIndoor = false;
	/** On the way, but only guessed: a straight line instead of the real way */
	bool bGuessed = false;
	/** Of the real way, in cm */
	TOptional<float> Height;
};

/**
 * Makes the day of every person: duties first, then wishes, then free time chosen by what the person needs and
 * likes. Every stay reserves its spot for exactly its time, so two persons never plan the same one.
 * A day only depends on the seed, the date and the weather, so nothing of it needs to be saved.
 */
class HOAMATPEOPLE_API FPeoplePlanner
{
public:
	FPeopleReport Report;

	void Init(const FPeopleData& InData, const UHoamatPeopleSettings& InSettings, const IPeopleWorld& InWorld, uint32 InSeed);

	/** Forgets everything; the persons sleep until they wake up on this day */
	void Start(int32 Day);

	/** Plans a day in small steps. Days must follow each other. */
	void BeginDay(int32 Day);
	/** One person, one step. False when the day is finished. */
	bool Step();
	void PlanDay(int32 Day);
	/** The last day that is planned completely */
	int32 PlannedDay() const { return Phase == EPhase::Done ? Today : Today - 1; }
	bool IsPlanning() const { return Phase != EPhase::Done; }

	/** Changes the rest of the day, for example because it rains. Pos is where the person really is. */
	void Replan(int32 Person, int32 Now, const FVector2D& Pos);

	/** True if the plan of the next hours would have the person stand in the rain */
	bool IsInBadWeather(int32 Person, int32 Now, int32 Minutes) const;

	/** Bad weather that is there now is expected to last a while, whatever the forecast says. 0 for nothing. */
	void ExpectBadUntil(int32 Minute) { BadUntil = Minute; }

	/** Removes what ended before a minute */
	void Forget(int32 Before);

	const TArray<FPeopleEntry>& Entries(int32 Person) const { return Plans[Person]; }
	/** Goes up when the entries of a person change */
	int32 Version(int32 Person) const { return Versions[Person]; }

	/** The first entry that has not ended yet */
	int32 Find(int32 Person, double Now) const;
	FPeopleWhere Where(int32 Person, double Now, const IPeopleMovement& Movement) const;

	/** Where the trip after this entry begins */
	FVector2D StartOf(const FPeopleEntry& Before) const;
	/** On the ground, at the place of the entry */
	FVector HeightAt(const FPeopleEntry& Entry, const FVector2D& Pos) const;

	/**
	 * Searches the next way that this person walks within some minutes, if it is not known yet, and lets them
	 * leave in time for its real length. Arrivals stay as planned. True if it made a search.
	 */
	bool FindWay(int32 Person, double Now, int32 Minutes, const IPeopleMovement& Movement);

	/** Pairs of reservations of the same spot at the same time. Must be 0. */
	int32 CountDoubleUse() const;

	/** One number for all plans, to compare two runs */
	uint32 Fingerprint() const;

private:
	FPeopleRoutes Routes;

	enum class EPhase : uint8 { Duties, Wishes, Free, Done };

	/** A block of today, not yet at its final time */
	struct FWish
	{
		const FPeopleBlock* Block = nullptr;
		int32 Owner = INDEX_NONE;
		int32 From = 0;
		int32 To = 0;
		int32 Activity = INDEX_NONE;
		int32 Place = INDEX_NONE;
		int32 Spot = INDEX_NONE;
		bool bMust = false;
		bool bSleep = false;
	};

	struct FUse
	{
		int32 From;
		int32 To;
		int32 Person;
	};

	struct FOwnedBlock
	{
		const FPeopleBlock* Block;
		int32 Owner;
	};

	/** The state while the free time of a day is filled */
	struct FFill
	{
		int32 Person = 0;
		int32 Age = 0;
		int32 Time = 0;
		FVector2D Pos = FVector2D::ZeroVector;
		int32 Place = INDEX_NONE;
		bool bVehicle = false;
		/** Entries of this fill start here */
		int32 First = 0;
		float Needs[PeopleWords::MaxNeeds] = {};
		TMap<int32, int32> Counts;
		int32 Last = INDEX_NONE;
		/** Wants a roof quickly */
		bool bInRain = false;
	};

	struct FWay
	{
		EPeopleWay Way = EPeopleWay::Walk;
		int32 Minutes = 0;
	};

	const FPeopleData* Data = nullptr;
	const UHoamatPeopleSettings* Settings = nullptr;
	const IPeopleWorld* World = nullptr;
	uint32 Seed = 0;
	float ClockFactor = 1;
	int32 BadUntil = 0;

	TArray<TArray<FOwnedBlock>> Blocks;
	TArray<TArray<int32>> Family;
	TArray<TArray<FPeopleEntry>> Plans;
	TArray<int32> Versions;
	/** Reservations by spot, sorted by time */
	TArray<TArray<FUse>> Ledger;

	int32 Today = 0;
	EPhase Phase = EPhase::Done;
	int32 Cursor = 0;
	TArray<int32> Order;
	TArray<TArray<FWish>> Wishes;
	FPeopleContext DayContext;
	/** Opening times around today by place, as absolute minutes. Only for places that have any. */
	TArray<TArray<TPair<int32, int32>>> OpenTimes;

	int32 WakeOf(int32 Person, int32 Day) const;
	FPeopleContext ContextAt(int32 Person, int32 Minute) const;
	bool IsBadAt(int32 Minute) const;

	void Collect(int32 Person);
	bool TrimWeather(int32 Activity, int32& From, int32& To) const;
	/** Staff do their duties also while the place is closed to customers: inventory, cleaning, baking at night */
	bool IsStaff(int32 Person, int32 Place) const;
	bool TrimOpen(int32 Place, int32& From, int32& To, bool bStaff) const;
	void Reserve(int32 Person, bool bMust);
	void Miss(int32 Person, const FWish& Wish, int32& Counter, const TCHAR* Why);
	void Fill(int32 Person);
	void FillGaps(FFill& State, TArray<FWish>& Fixed);
	bool AddFree(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd);
	bool AddFollow(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd);
	bool AddShelter(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd);
	bool AddHome(FFill& State, const FVector2D& NextPos, int32 NextPlace, int32 GapEnd);
	void AddEntry(FFill& State, FPeopleEntry Entry);
	void Pass(FFill& State, int32 Minutes) const;

	FWay WayTo(const FFill& State, const FVector2D& To, int32 ToPlace) const;
	FVector2D PosOf(int32 Place, int32 Spot) const;

	int32 FindSpot(int32 Person, int32 Place, int32 Activity, int32 From, int32 To) const;
	bool IsFree(int32 Spot, int32 From, int32 To, int32 Person) const;
	void Claim(int32 Spot, int32 From, int32 To, int32 Person);
	/** Changes a reservation that began at From. To <= NewFrom removes it. */
	void Shrink(int32 Spot, int32 From, int32 Person, int32 NewFrom, int32 NewTo);
};
