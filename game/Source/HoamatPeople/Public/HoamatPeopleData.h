#pragma once

#include "CoreMinimal.h"
#include "HoamatPeopleData.generated.h"

class FJsonObject;
class FJsonValue;

HOAMATPEOPLE_API DECLARE_LOG_CATEGORY_EXTERN(LogHoamatPeople, Log, All);

UENUM(BlueprintType)
enum class EHoamatPeopleWeather : uint8
{
	Clear,
	Cloudy,
	Fog,
	Rain,
	Storm,
	Snow
};

struct FPeopleWeather
{
	EHoamatPeopleWeather Kind = EHoamatPeopleWeather::Clear;
	/** Degrees Celsius */
	float Temperature = 15;

	/** Rain, storm or snow: nobody likes to be outside */
	bool IsBad() const { return Kind >= EHoamatPeopleWeather::Rain; }
};

/** Fixed words of the data format, in the order of their numbers in the code */
namespace PeopleWords
{
	constexpr int32 MaxTraits = 11;
	constexpr int32 MaxNeeds = 7;
	enum ETrait : uint8 { Friendly, Sociable, Patient, Brave, Helpful, Humor, Pious, Diligent, Temper, Forgiving, LawAbiding };
	enum ENeed : uint8 { Hunger, Rest, Social, Fun, Faith, Outdoors, Shopping };

	/** Below 0 if unknown */
	int32 Trait(const FString& Word);
	int32 Need(const FString& Word);
	int32 SpotKind(const FString& Word);
	/** The word of a kind of spot, for example sit_table */
	FName SpotWord(int32 Kind);
}

/** Days are counted from 1 January 2000, minutes from its midnight */
namespace PeopleCalendar
{
	constexpr int32 MinutesPerDay = 1440;

	HOAMATPEOPLE_API int32 DayOf(const FDateTime& Date);
	HOAMATPEOPLE_API FDateTime DateOf(int32 Day);
	/** 0 = Monday */
	HOAMATPEOPLE_API int32 Weekday(int32 Day);
	/** 0 = spring, by month */
	int32 Season(const FDateTime& Date);
	FDateTime Easter(int32 Year);
}

enum class EPeopleLanguage : uint8 { De, It, En, Lld, Count };

/** One text in all its languages. Text is what the player reads, in the language of the game. */
struct FPeopleText
{
	FText Text;
	/** By EPeopleLanguage */
	FString Spoken[int32(EPeopleLanguage::Count)];
	FString Dialect;
};

struct FPeopleContext;

/** The "when" of the data format: everything that is set must be true */
struct FPeopleCondition
{
	bool bAlways = true;
	/** Bits, 0 = not asked */
	uint8 Weekdays = 0;
	uint8 Seasons = 0;
	uint8 Weathers = 0;
	/** Month * 100 + day, below 0 = not asked */
	int32 DateFrom = -1;
	int32 DateTo = -1;
	int32 TimeFrom = -1;
	int32 TimeTo = -1;
	/** 1 yes, 0 no, below 0 = not asked */
	int8 Holiday = -1;
	int8 Met = -1;
	TOptional<FFloatInterval> Temperature;
	TOptional<FFloatInterval> Age;
	TOptional<FFloatInterval> Opinion;
	TOptional<FFloatInterval> TownOpinion;
	TArray<FName> Holidays;
	TArray<FName> Persons;
	TArray<FName> Jobs;
	TArray<FName> Towns;
	TArray<FName> Places;
	TArray<FName> Doing;
	TArray<FName> Partner;
	TArray<EPeopleLanguage> Speaks;
	TArray<FName> Native;
	TArray<TPair<int32, FFloatInterval>> Traits;
	FName Remembers;
	int32 RememberDays = 100000;
	int32 RememberMin = 1;
	TArray<TPair<FName, FString>> Flags;
	TArray<TPair<FName, TArray<FName>>> Hooks;
	TArray<FPeopleCondition> Any;
	TArray<FPeopleCondition> Not;

	bool Test(const FPeopleContext& Context) const;
};

struct FPeopleSpot
{
	FName Id;
	uint8 Kind = 0;
	bool bIndoor = false;
	int32 Place = INDEX_NONE;
	/** Spots of one group face each other, below 0 = none */
	int32 Group = INDEX_NONE;
	/** World position in cm, without height */
	FVector2D Pos = FVector2D::ZeroVector;
	float Yaw = 0;
	/** In cm; only if the map gave one */
	TOptional<float> Height;
	/** Corners between the door and the spot, where the straight line is blocked */
	TArray<FVector2D> Via;
	/** Height of the seat above the floor in cm, 0 = not measured */
	float Seat = 0;
	/** Behind a closed door, in a house without a room or in one that has more of them: who goes there is not drawn */
	bool bHidden = false;
};

struct FPeopleOpen
{
	FPeopleCondition When;
	int32 From = 0;
	int32 To = 0;
};

struct FPeoplePlace
{
	FName Id;
	FName Kind;
	FName Town;
	FPeopleText Name;
	FVector2D Pos = FVector2D::ZeroVector;
	float Yaw = 0;
	/** In cm */
	float Radius = 1000;
	/** Building of the map, empty for open places */
	FName Building;
	/** The last steps on foot in cm: from the way that everybody uses to the door. Empty if there is nothing in between. */
	TArray<FVector> Path;
	bool bIndoor = false;
	/** A house of the map without a room that can be entered: who goes in is gone at the door */
	bool bClosed = false;
	bool bShelter = false;
	TArray<FPeopleOpen> Open;
	int32 FirstSpot = 0;
	int32 NumSpots = 0;
	/** One bit per kind of spot */
	uint32 SpotKinds = 0;
};

struct FPeopleActivity
{
	FName Id;
	FPeopleText Name;
	TArray<FName> Tags;
	/** Best first */
	TArray<uint8> SpotKinds;
	uint32 SpotMask = 0;
	TArray<FName> PlaceKinds;
	int32 MinMinutes = 20;
	int32 MaxMinutes = 60;
	bool bOutdoor = false;
	bool bAnyWeather = false;
	FName Gesture;
	FName Prop;

	// choice for free time
	bool bFree = false;
	float Base = 0;
	float NeedWeight[PeopleWords::MaxNeeds] = {};
	float TraitWeight[PeopleWords::MaxTraits] = {};
	int32 MaxPerDay = 1;
	/** In cm */
	float MaxDistance = 200000;
	TArray<TPair<int32, int32>> Times;
	FPeopleCondition When;
	float Gives[PeopleWords::MaxNeeds] = {};

	/** Places that offer it, from place_kinds and spots */
	TArray<int32> Places;
};

enum class EPeopleAt : uint8 { Place, Home, Work, School, Church, Any };

struct FPeopleBlock
{
	FName Id;
	uint32 Key = 0;
	TArray<TPair<int32, float>> Activities;
	EPeopleAt At = EPeopleAt::Place;
	int32 Place = INDEX_NONE;
	int32 From = 0;
	int32 To = 0;
	FPeopleCondition When;
	bool bMust = false;
	int32 Priority = 0;
	float Chance = 1;
	int32 Jitter = 10;
	bool bFamily = false;
	TArray<FName> With;
};

struct FPeoplePlan
{
	FName Id;
	int32 Wake = 390;
	int32 Sleep = 1320;
	TArray<FPeopleBlock> Blocks;
};

struct FPeopleJob
{
	FName Id;
	FPeopleText Name;
	FPeopleText NameFemale;
	int32 Plan = INDEX_NONE;
	FName Outfit;
};

struct FPeopleRelation
{
	int32 Other = INDEX_NONE;
	/** What this person is to the other: "parent" = is a parent of */
	FName Kind;
	float Closeness = 0;
};

/** Wishes to the character team. Json holds the whole "look" object. */
struct FPeopleLook
{
	FName Ref;
	float Height = 1.72f;
	FName Outfit;
	/** Free words such as slim, or grey_short */
	FName Build;
	FName Hair;
	FString Json;
};

struct FPeoplePerson
{
	FName Id;
	uint32 Key = 0;
	FString First;
	FString Last;
	TCHAR Gender = TEXT('d');
	FDateTime Born;
	int32 Town = INDEX_NONE;
	int32 Job = INDEX_NONE;
	int32 Home = INDEX_NONE;
	int32 Work = INDEX_NONE;
	int32 School = INDEX_NONE;
	int32 Church = INDEX_NONE;
	int32 Plan = INDEX_NONE;
	int32 Bed = INDEX_NONE;
	float Traits[PeopleWords::MaxTraits];
	/** 0 none, 1 little, 2 good, 3 native */
	uint8 Languages[int32(EPeopleLanguage::Count)] = {};
	/** Code of the first language, also of one the game does not have */
	FName MotherTongue;
	bool bDialect = false;
	FName Vehicle;
	bool bVehicleForWork = false;
	bool bVehicleForFar = false;
	bool bVehicleAlways = false;
	FPeopleLook Look;
	/** By activity, 1 = as everybody */
	TMap<int32, float> Likes;
	TArray<FPeopleBlock> Blocks;
	FPeopleText Bio;
	TArray<FPeopleRelation> Relations;

	int32 AgeOn(const FDateTime& Date) const;
	const FPeopleRelation* RelationTo(int32 Other) const;
};

enum class EPeopleEffect : uint8 { Opinion, TownOpinion, OpinionOf, Flag, Remember, Hook, Gesture, LeadTo, Event };

struct FPeopleEffect
{
	EPeopleEffect Kind = EPeopleEffect::Opinion;
	float Number = 0;
	FName Name;
	FString Value;
};

struct FPeopleChoice
{
	FPeopleText Text;
	FPeopleCondition When;
	TArray<FPeopleEffect> Effects;
	int32 Next = INDEX_NONE;
};

struct FPeopleNode
{
	FName Id;
	TArray<FPeopleText> Texts;
	FName Gesture;
	FName Mood;
	FName Voice;
	TArray<FPeopleEffect> Effects;
	TArray<FPeopleChoice> Choices;
	int32 Next = INDEX_NONE;
};

enum class EPeopleRepeat : uint8 { Always, Daily, Once };

struct FPeopleDialogue
{
	FName Id;
	FPeopleCondition Who;
	FPeopleCondition When;
	int32 Priority = 0;
	EPeopleRepeat Repeat = EPeopleRepeat::Always;
	int32 Start = 0;
	TArray<FPeopleNode> Nodes;
};

struct FPeopleRemark
{
	FName Id;
	FName Event;
	FPeopleCondition Who;
	FPeopleCondition When;
	int32 Priority = 0;
	float Cooldown = 10;
	FName Gesture;
	TArray<FPeopleText> Texts;
};

/** Something a later task system can build on. This module only stores the state and reports changes. */
struct FPeopleHook
{
	FName Id;
	int32 Giver = INDEX_NONE;
	/** place, person or item */
	FName TargetKind;
	FName Target;
	FName State;
	TArray<FName> States;
	FPeopleText Title;
};

struct FPeopleHoliday
{
	FName Id;
	/** Month * 100 + day, or days after Easter if bEaster */
	int32 From = 0;
	int32 To = 0;
	bool bEaster = false;
	bool bPublic = true;
};

/** What a condition is asked about. The part below "live" is empty while planning. */
struct FPeopleContext
{
	const class FPeopleData* Data = nullptr;
	const FPeoplePerson* Person = nullptr;
	int32 Day = 0;
	int32 Weekday = 0;
	int32 Season = 0;
	/** Month * 100 + day */
	int32 MonthDay = 101;
	FDateTime Date;
	bool bPublicHoliday = false;
	TArray<FName, TInlineAllocator<4>> Holidays;
	FPeopleWeather Weather;

	// live
	int32 Minute = 0;
	int32 Place = INDEX_NONE;
	int32 Activity = INDEX_NONE;
	FName Partner;
	const class FPeopleMind* Mind = nullptr;
	int32 PersonIndex = INDEX_NONE;
};

/** All persons, places, plans and texts, read from the JSON files described in the data format */
class HOAMATPEOPLE_API FPeopleData
{
public:
	TArray<FName> Towns;
	TArray<FVector2D> TownCentres;
	TArray<FPeopleHoliday> Calendar;
	TArray<FPeopleJob> Jobs;
	TArray<FPeoplePlace> Places;
	TArray<FPeopleSpot> Spots;
	TArray<FPeopleActivity> Activities;
	TArray<FPeoplePlan> Plans;
	TArray<FPeoplePerson> Persons;
	TArray<FPeopleDialogue> Dialogues;
	TArray<FPeopleRemark> Remarks;
	TArray<FPeopleHook> Hooks;

	/** Answers in talks that are not in the data: yes, no and goodbye */
	FPeopleText Accept;
	FPeopleText Refuse;
	FPeopleText Leave;

	/** Spots of each group */
	TArray<TArray<int32>> Groups;

	/** Activities the code itself needs; made if the data does not have them */
	int32 Sleep = INDEX_NONE;
	int32 StayHome = INDEX_NONE;
	int32 Shelter = INDEX_NONE;

	/** Reads all files below a folder. False if there are none or no persons. Problems are also logged. */
	bool Load(const FString& Folder, TArray<FString>& Problems);

	/** Where the common ways reach a spot or a place: trips begin and end here. In cm. */
	FVector2D EntranceOf(int32 Place, int32 Spot = INDEX_NONE) const;
	/** The door, or the middle of an open place. In cm; the height is 0 if the map gave none. */
	FVector DoorOf(int32 Place) const;
	/** Nobody is seen inside this house from now on. It needs a path to its door. */
	void CloseHouse(int32 Place);

	int32 FindPerson(FName Id) const { return Find(PersonById, Id); }
	int32 FindPlace(FName Id) const { return Find(PlaceById, Id); }
	int32 FindActivity(FName Id) const { return Find(ActivityById, Id); }
	int32 FindHook(FName Id) const { return Find(HookById, Id); }

	/** Fills in the date part of a context */
	void SetDay(FPeopleContext& Context, int32 Day) const;

private:
	TMap<FName, int32> PersonById;
	TMap<FName, int32> PlaceById;
	TMap<FName, int32> ActivityById;
	TMap<FName, int32> PlanById;
	TMap<FName, int32> JobById;
	TMap<FName, int32> TownById;
	TMap<FName, int32> HookById;

	static int32 Find(const TMap<FName, int32>& Map, FName Id)
	{
		const int32* Index = Map.Find(Id);
		return Index ? *Index : INDEX_NONE;
	}

	friend class FPeopleReader;
};
