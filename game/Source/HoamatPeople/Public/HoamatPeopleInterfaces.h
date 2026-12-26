#pragma once

#include "CoreMinimal.h"
#include "HoamatPeopleData.h"

struct FPeopleLine;

/** Time, weather and ground. HoamatSky fills it; until then a stand-in does. */
class HOAMATPEOPLE_API IPeopleWorld
{
public:
	virtual ~IPeopleWorld() = default;

	/** Minutes since 1 January 2000 on the clock of the game */
	virtual double Now() const = 0;
	/** Minutes on the clock per real minute */
	virtual float ClockSpeed() const = 0;
	/** The real weather for past minutes and now, a forecast for later ones. Must always answer the same for a forecast. */
	virtual FPeopleWeather WeatherAt(int32 Minute) const = 0;
	/** Height of the ground in cm, searched near Height */
	virtual float Ground(const FVector2D& At, float Height) const = 0;
};

/** A job that a person has for the player */
struct FPeopleOffer
{
	FName Id;
	/** Short, for the list of answers */
	FText Title;
	/** What the person says about it */
	FText Pitch;
};

/** Jobs in talks. A task system fills it. The titles appear as answers, then the pitch with yes and no. */
class HOAMATPEOPLE_API IPeopleOffers
{
public:
	virtual ~IPeopleOffers() = default;
	virtual TArray<FPeopleOffer> Offers(FName Person) const = 0;
	/** The player has a reason to meet this person now. These get a body even while the stand-in figures are off. */
	virtual bool IsAwaited(FName Person) const { return Offers(Person).Num() > 0; }
	/** False if it is not possible now; Answer then says why */
	virtual bool Accept(FName Offer, FText& Answer) = 0;
};

enum class EPeopleWay : uint8
{
	Walk,
	Cycle,
	/** Own vehicle */
	Drive,
	/** Passenger or bus */
	Ride
};

enum class EPeopleMove : uint8 { None, Waiting, Moving, Arrived, Blocked, Interrupted, NoWay };

struct FPeopleTrip
{
	/** Index in FPeopleData::Persons */
	int32 Person = INDEX_NONE;
	FVector From = FVector::ZeroVector;
	FVector To = FVector::ZeroVector;
	EPeopleWay Way = EPeopleWay::Walk;
	/** Real seconds; 0 = at once */
	float ArriveIn = 0;
	/** m/s */
	float WalkSpeed = 1.35f;
	FName Vehicle;
};

struct FPeopleMove
{
	EPeopleMove State = EPeopleMove::None;
	FVector Position = FVector::ZeroVector;
	float Yaw = 0;
	/** cm/s */
	float Speed = 0;
	bool bInVehicle = false;
};

/** How persons get from A to B outdoors. Made to fit IHoamatTravel of HoamatTraffic. */
class HOAMATPEOPLE_API IPeopleMovement
{
public:
	virtual ~IPeopleMovement() = default;

	/** Replaces a running trip of the person. False if there is no way. */
	virtual bool Start(const FPeopleTrip& Trip) = 0;
	virtual void Cancel(int32 Person) = 0;
	virtual FPeopleMove Get(int32 Person) const = 0;
	/** Where somebody is after a part of the way, for persons without a body */
	virtual FVector2D OnTheWay(const FVector2D& From, const FVector2D& To, EPeopleWay Way, float Part) const = 0;
	/** True if Start follows real ways. Then nobody appears in between while the way is not known. */
	virtual bool HasWays() const { return false; }
	/** The way that Start would take on foot, with both ends. False if there is none. Costs a search. */
	virtual bool Route(const FVector& From, const FVector& To, TArray<FVector>& Points) const { return false; }
	virtual void Tick(float Seconds) = 0;
};

/** The visible persons. The character team fills it; until then a stand-in shows simple figures. */
class HOAMATPEOPLE_API IPeopleBodies
{
public:
	virtual ~IPeopleBodies() = default;

	virtual void Show(int32 Person, const FPeoplePerson& Who, const FVector& Feet, float Yaw) = 0;
	virtual void Hide(int32 Person) = 0;
	/** Every frame for every visible person. bNear is false when little detail is enough. */
	virtual void Place(int32 Person, const FVector& Feet, float Yaw, float Speed, bool bInVehicle, bool bNear) = 0;
	/** A named wish from the list in the data format, kept until the next one. SpotKind is a word of the data format like sit or sit_table, empty on the way. */
	virtual void Gesture(int32 Person, FName Name, FName Prop, FName SpotKind) = 0;
	/** Height of the seat in cm for the next gesture, 0 = usual */
	virtual void Seat(int32 Person, float Height) {}
	/** Turns the head, and the upper body if needed. Null looks ahead again. */
	virtual void LookAt(int32 Person, const FVector* Point) = 0;
	virtual void Say(int32 Person, const FPeopleLine& Line) = 0;
	/** Called once after all persons of a frame */
	virtual void EndFrame() {}
};
