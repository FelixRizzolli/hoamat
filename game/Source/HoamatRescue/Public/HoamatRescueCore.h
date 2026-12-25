#pragma once

#include "CoreMinimal.h"

enum class ERescueRole : uint8
{
	/** Fire brigade: says what to do, holds the hose, lays the line to the hydrant, stands at the pump */
	Leader,
	Nozzle,
	Helper,
	Pump,
	/** Ambulance: two of them carry the stretcher */
	Medic,
	/** Policeman on foot */
	Officer
};

enum class ERescueAct : uint8
{
	Stand,
	Walk,
	Run,
	/** Water comes out of the hose in his hands */
	Spray,
	/** At the pump, the hydrant or beside somebody on the ground */
	Work,
	Carry,
	/** Out of the way of a vehicle */
	Dodge
};

enum class ERescuePhase : uint8
{
	/** The volunteers are on their way to the station */
	Alarm,
	Driving,
	Working,
	/** Everybody goes back to the vehicle */
	Packing,
	/** Done. Whoever ordered the unit dismisses it now. */
	Finished,
	/** Dismissed; gone as soon as the crew is in */
	Leaving,
	Lost
};

struct FRescueOrder
{
	/** FireEngine, Ambulance, Officer or a vehicle of the police */
	FName Kind;
	FVector To = FVector(0, 0, 0);
	FVector From = FVector(0, 0, 0);
	/** Goes where the player is */
	bool bFollow = false;
	bool bBlueLight = true;
};

struct FRescueVehicle
{
	FVector At = FVector(0, 0, 0);
	/** Degrees */
	float Yaw = 0;
	bool bThere = false;
	bool bLost = false;
};

struct FRescueFire
{
	FVector At = FVector(0, 0, 0);
	float Power = 0;
};

/** What the core needs from the game. Metres. Everything may stay as it is, then units only drive. */
class HOAMATRESCUE_API IRescueWorld
{
public:
	virtual ~IRescueWorld() = default;

	/** Number above 0, or 0 if it cannot drive */
	virtual int32 Drive(const FRescueOrder& Order) { return 0; }
	virtual void Redirect(int32 Vehicle, const FRescueOrder& Order) {}
	virtual FRescueVehicle Vehicle(int32 Vehicle) const { return FRescueVehicle(); }
	virtual void Leave(int32 Vehicle) {}

	/** The siren on the roof of the fire station */
	virtual void CallVolunteers(const FVector& Station) {}
	/** 0..24 */
	virtual float Hour() const { return 12; }
	virtual bool Weekend() const { return false; }

	virtual void Fires(const FVector& At, float Radius, TArray<FRescueFire>& Out) const {}
	virtual void Water(const FVector& At, float Radius, float Litres) {}
	/** m/s, where it blows to */
	virtual FVector Wind() const { return FVector(0, 0, 0); }
	virtual bool Hydrant(const FVector& At, float Radius, FVector& Out) const { return false; }

	/** Somebody who lies there and waits. Never a child. */
	virtual bool Patient(const FVector& At, float Radius, FVector& Out) const { return false; }
	/** He lies on the stretcher now, which is at At; bGone: he is in the ambulance */
	virtual void Carried(const FVector& At, bool bGone) {}

	virtual float Ground(const FVector& At) const { return float(At.Z); }
	/** Points on the way, without the first. Empty: straight on. */
	virtual void Way(const FVector& From, const FVector& To, TArray<FVector>& Out) const {}
	/** A vehicle comes too near: Out = direction to jump to */
	virtual bool Threat(const FVector& At, FVector& Out) const { return false; }
	virtual FVector Player() const { return FVector(0, 0, 0); }
};

struct FRescuePerson
{
	ERescueRole Role = ERescueRole::Leader;
	ERescueAct Act = ERescueAct::Stand;
	FVector At = FVector(0, 0, 0);
	float Yaw = 0;
	/** What he looks at, or sprays at */
	FVector Aim = FVector(0, 0, 0);
	/** He sits in the vehicle and is not shown */
	bool bInside = false;

	// how he gets there
	FVector Goal = FVector(0, 0, 0);
	TArray<FVector> Points;
	float Dodging = 0;
	FVector Away = FVector(0, 0, 0);
};

struct FRescueUnit
{
	int32 Id = 0;
	FRescueOrder Order;
	ERescuePhase Phase = ERescuePhase::Alarm;
	/** Seconds in this phase */
	float Age = 0;
	/** Seconds until the volunteers are there */
	float Wait = 0;
	int32 Vehicle = 0;
	FRescueVehicle Seen;
	TArray<FRescuePerson> Crew;

	/** Litres in the tank */
	float Tank = 0;
	bool bHydrant = false;
	bool bLine = false;
	FVector HydrantAt = FVector(0, 0, 0);
	/** Seconds without water until the next tanker is there */
	float Refill = 0;
	/** The one on the roof sprays at MonitorAim */
	bool bMonitor = false;
	FVector MonitorAim = FVector(0, 0, 0);
	/** Seconds in which nothing burned here */
	float Quiet = 0;
	float Think = 0;
	FVector Target = FVector(0, 0, 0);
	bool bTarget = false;

	/** Ambulance: 0 goes there, 1 helps, 2 carries, 3 loads, 4 done */
	int32 Care = 0;
	float CareTime = 0;
	FVector Stretcher = FVector(0, 0, 0);
	float StretcherYaw = 0;
	bool bStretcher = false, bOnIt = false;
	/** The way from the vehicle to the nozzle, for the picture */
	TArray<FVector> Hose;
};

struct FRescueLimits
{
	int32 Units = 12;
	float Tank = 1000;
	/** Litres a second: from the hose, from the roof, out of the hydrant */
	float HoseFlow = 5, MonitorFlow = 14, HydrantFlow = 13;
	float HoseLength = 100;
	/** They stand so far from what burns, and never nearer than the second */
	float Stand = 9, Nearest = 5.5f;
	/** The water reaches so far */
	float Reach = 14, MonitorReach = 28;
	/** They look for embers so long before they pack up */
	float Watch = 20;
	float MostWork = 900;
	/** Without a hydrant the next tanker takes so long */
	float Tanker = 75;
};

/**
 * Fire engine, ambulance and policeman on foot: alarm, way there, work, way back. Who is sent where the desk of
 * HoamatTasks decides, how a vehicle drives HoamatTraffic does. Plain C++, metres and seconds, left-handed like Unreal.
 */
class HOAMATRESCUE_API FRescueCore
{
public:
	void Init(IRescueWorld& InWorld, const FRescueLimits& InLimits = FRescueLimits());
	/** Number above 0, or 0 if there are too many */
	int32 Send(const FRescueOrder& Order);
	void Change(int32 Unit, const FRescueOrder& Order);
	void Dismiss(int32 Unit);
	void Tick(float Seconds);

	const FRescueUnit* Find(int32 Unit) const;
	/** The policeman himself or the vehicle */
	FVector PlaceOf(const FRescueUnit& Unit) const;
	const TArray<FRescueUnit>& GetUnits() const { return Units; }
	/** Seconds from the siren until the engine leaves */
	static float VolunteerSeconds(float Hour, bool bWeekend);

private:
	void SetPhase(FRescueUnit& Unit, ERescuePhase Phase);
	void GetOut(FRescueUnit& Unit);
	bool GetIn(FRescueUnit& Unit, float Seconds);
	void FightFire(FRescueUnit& Unit, float Seconds);
	void Help(FRescueUnit& Unit, float Seconds);
	void Patrol(FRescueUnit& Unit, float Seconds);
	/** True when he is there */
	bool Go(FRescuePerson& Person, const FVector& Goal, float Speed, float Seconds, float Near = 0.4f);
	void Look(FRescuePerson& Person, const FVector& At, float Seconds);
	void LayHose(FRescueUnit& Unit);
	/** A place beside the vehicle, metres forward and right of its middle */
	FVector Beside(const FRescueVehicle& Vehicle, float Forward, float Right) const;
	bool Avoid(FRescuePerson& Person, float Seconds);

	IRescueWorld* World = nullptr;
	FRescueLimits Limits;
	TArray<FRescueUnit> Units;
	int32 Last = 0;
};
