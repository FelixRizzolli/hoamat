#pragma once

#include "CoreMinimal.h"
#include "HoamatMoney.h"
#include "HoamatPolice.h"
#include "HoamatRepair.h"
#include "HoamatTaskRunner.h"

/** Files of the test: name and text */
using FTaskFiles = TArray<TPair<FString, FString>>;

/** Metres by road between two places on the map */
using FTaskRoad = TFunction<float(const FVector2D&, const FVector2D&)>;

/** A small world without the engine: things that stand and move, a clock, people, police cars */
class FTestTaskWorld : public ITaskWorld, public ITaskPeople, public IPoliceUnits
{
public:
	struct FThing
	{
		int32 Id = 0;
		FTaskProp Prop;
		FVector2D At = FVector2D::ZeroVector;
		int32 CoursePoint = 0;
	};
	struct FCar
	{
		int32 Id = 0;
		FUnitOrder Order;
		FVector2D At = FVector2D::ZeroVector;
	};

	const FTaskData* Data = nullptr;
	FTaskRoad Road;
	FTaskMoment Clock;
	float ClockSpeed = 20;
	double PlayedMinutes = 0;
	FVector2D Me = FVector2D::ZeroVector;
	FVector2D MyVelocity = FVector2D::ZeroVector;
	FName Riding;
	bool bPoliceSees = false;
	/** Nobody is where he should be */
	bool bPeopleAway = false;
	/** Things and units cannot be found */
	bool bThingsVanish = false, bUnitsStuck = false, bHidden = false;
	float LaneWidth = 6;

	TArray<FThing> Things;
	TArray<FCar> Cars;
	int32 LastId = 0, Crimes = 0, Lent = 0, Blocks = 0, MostBlocks = 0;
	TArray<FName> SentKinds, BlockKinds, CrimeKinds;
	TMap<FName, FName> Hooks;
	TMap<FName, FString> Flags;
	TMap<FName, FVector2D> Persons;
	TMap<FName, float> Opinions;
	TMap<FName, int32> Memories;
	float TownOpinion = 0;

	void Move(float Seconds);
	void SkipMinutes(int32 Minutes);
	/** Goes towards a place along the roads; true when there */
	bool Go(const FVector2D& To, float MetresPerSecond, float Seconds, float Near = 1.5f);
	static float SpeedOf(FName Vehicle);

	// ITaskWorld
	virtual FTaskMoment Moment() const override { return Clock; }
	virtual FVector2D Player() const override { return Me; }
	virtual FName Vehicle() const override { return Riding; }
	virtual bool IsSeenByPolice() const override { return bPoliceSees; }
	virtual int32 Place(const FTaskProp& Prop) override;
	virtual bool Where(int32 Handle, FVector2D& Out) const override;
	virtual void Remove(int32 Handle) override;
	virtual void LendVehicle(FName Task, FName Vehicle, const FVector2D& Near) override;
	virtual void TakeVehicleBack(FName Task) override {}
	virtual void ReportCrime(const FTaskCrime& Crime, const FVector2D& At) override;

	// ITaskPeople
	virtual FName HookState(FName Hook) const override;
	virtual FString Flag(FName Name) const override { return Flags.FindRef(Name); }
	virtual int32 Remembers(FName What, float Days) const override { return Memories.FindRef(What); }
	virtual void SetHook(FName Hook, FName State) override { Hooks.Add(Hook, State); }
	virtual void SetFlag(FName Name, const FString& Value) override { Flags.Add(Name, Value); }
	virtual void ChangeOpinion(FName Person, float Opinion, float InTown) override;
	virtual bool WherePerson(FName Person, FVector2D& Out) const override;

	// IPoliceUnits
	virtual int32 Send(const FUnitOrder& Order) override;
	virtual void Change(int32 Unit, const FUnitOrder& Order) override;
	virtual FUnitSeen Get(int32 Unit) const override;
	virtual void Dismiss(int32 Unit) override;
	virtual float RoadWidth(const FVector2D& At) const override { return LaneWidth; }
	virtual bool FindBlock(const FVector2D& From, const FVector2D& Velocity, float Near, float Far, FVector2D& Out) const override;
	virtual void SetBlock(const FVector2D& At, FName What, bool bClosed) override;
};

/** Plays every job and story in every way and writes down what went wrong */
class FTaskChecks
{
public:
	/** What does not work */
	TArray<FString> Failures;
	/** What the writer or a neighbour should know */
	TArray<FString> Remarks;
	/** Numbers */
	TArray<FString> Report;
	int32 Played = 0;

	/** Economy, police and repair are among the files by their names */
	void Run(const FTaskFiles& Files, FTaskRoad Road);

private:
	struct FGame;
	FTaskData Data;
	FTaskFiles Files;
	FTaskRoad Road;

	const FString& File(const TCHAR* Name) const;
	void Fail(const FString& What);
	void Check(bool bGood, const FString& What);
	void CheckData();
	void CheckTimes();
	void CheckJobs();
	void CheckEvents();
	void CheckStories();
	void CheckMoney();
	void CheckPolice();
	void CheckRepair();
	void CheckSpeed();
};
