#pragma once

#include "CoreMinimal.h"
#include "HoamatMoney.h"
#include "HoamatPolice.h"
#include "HoamatRepair.h"
#include "HoamatTaskRunner.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatTasksSubsystem.generated.h"

class FTestTaskWorld;

/** One line of the task list and its markers */
USTRUCT(BlueprintType)
struct HOAMATTASKS_API FHoamatTaskView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Id;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	bool bStory = false;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	bool bTracked = false;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FText Title;
	/** What to do now */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FText Step;
	/** The mischief that is possible now, or empty */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FText Side;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Done = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Needed = 1;
	/** Below zero: no limit */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	float SecondsLeft = -1;
	/** Percent of what the load may suffer, below zero: it does not matter */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	float Damage = -1;
	/** goal load work search mischief photo fire herd race chase guard talk wait hide */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Marker;
	/** Unreal units, x to the east, y to the south */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	TArray<FVector2D> Locations;
};

/** A job that a person has now */
USTRUCT(BlueprintType)
struct HOAMATTASKS_API FHoamatTaskOffer
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Id;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Giver;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FText Title;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FText Pitch;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Cents = 0;
};

/** The police, for the display */
USTRUCT(BlueprintType)
struct HOAMATTASKS_API FHoamatAttentionView
{
	GENERATED_BODY()

	/** 0 to 5 */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Step = 0;
	/** 0 to 1: the way to the next lower step */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	float Fading = 0;
	/** Calm Search Chase Stop Held */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Phase;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	bool bSeen = false;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FVector2D SearchCentre = FVector2D::ZeroVector;
	/** Unreal units */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	float SearchRadius = 0;
	/** What an arrest would cost now */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 FineCents = 0;
};

/** A place where something is broken, for barriers, crews and the map */
USTRUCT(BlueprintType)
struct HOAMATTASKS_API FHoamatRepairView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Site = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Kind;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FText Name;
	/** 0 broken, 1 secured with tape, 2 the crew is working */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Stage = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FVector2D Location = FVector2D::ZeroVector;
	/** Kind of vehicle and things that stand there while they work */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Vehicle;
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	FName Prop;
	/** To make it good at once, 0 if it is paid */
	UPROPERTY(BlueprintReadOnly, Category = "Tasks")
	int32 Cents = 0;
};

/** For UHoamatSaveSubsystem::RegisterStruct under the name "tasks" */
USTRUCT()
struct HOAMATTASKS_API FHoamatTasksState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString Json;
};

/** What the game does for police, hospital and repairs. Every function may stay empty. Places in metres. */
class HOAMATTASKS_API IHoamatTasksGame
{
public:
	virtual ~IHoamatTasksGame() = default;
	virtual void MovePlayer(const FVector2D& To) {}
	virtual void SkipMinutes(int32 Minutes) {}
	/** The player cannot act while he is arrested or in hospital */
	virtual void HoldPlayer(bool bHeld) {}
	virtual void TakeForbiddenThings() {}
	virtual void TowVehicle(FName Vehicle, const FVector2D& To) {}
	/** For people and radio: police, chase, fence_broken ... */
	virtual void ReportDeed(FName What, const FVector2D& At) {}
	virtual void FireIsOut(int32 Id) {}
	virtual void WasPickedUp(int32 Id) {}
	/** Ids of the damage list that are whole again */
	virtual void RepairThings(const TArray<int64>& Things) {}
	virtual FText PersonName(FName Person) const;
};

/** Event: started step progress again side_open side_done turn done failed cancelled */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FHoamatTaskEvent, FName, Task, FName, Event, FText, Text, int32, Cents);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatMoneyChanged, FName, Why, int32, Change, int64, Balance);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatTasksAttention, int32, Step, int32, OldStep);
/** A short scene with police or hospital: what is said, for so many seconds */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FHoamatTaskScene, FName, Scene, FText, Text, float, Seconds, int32, Cents);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatRepairChanged, int32, Site, int32, Stage);

/**
 * Tasks, money, police and repairs in a running world. Reads the data and connects the parts with the
 * neighbours; until those are connected a small world of its own stands in. Without data nothing happens.
 */
UCLASS()
class HOAMATTASKS_API UHoamatTasksSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UHoamatTasksSubsystem();
	UHoamatTasksSubsystem(FVTableHelper& Helper);
	virtual ~UHoamatTasksSubsystem();

	static UHoamatTasksSubsystem* Get(const UObject* WorldContext);

	/** Reads the files and begins a new game. Empty folders: Content/Hoamat/Tasks and Content/Hoamat/People/Data. */
	bool StartTasks(const FString& Folder = FString(), const FString& PeopleFolder = FString());
	bool IsReady() const { return bReady; }

	// --- neighbours. Null goes back to the stand-in. The caller keeps the object alive until then.

	void ConnectWorld(ITaskWorld* In);
	void ConnectPeople(ITaskPeople* In);
	void ConnectUnits(IPoliceUnits* In);
	void ConnectGame(IHoamatTasksGame* In) { Game = In; }

	// --- tasks

	UFUNCTION(BlueprintPure, Category = "Tasks")
	TArray<FHoamatTaskView> GetTasks() const;
	/** Jobs of a person now; None for all */
	UFUNCTION(BlueprintPure, Category = "Tasks")
	TArray<FHoamatTaskOffer> GetOffers(FName Person) const;
	/** False: WhyNot says why */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	bool StartJob(FName Id);
	UFUNCTION(BlueprintPure, Category = "Tasks")
	FText WhyNot(FName Id) const;
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void CancelTask(FName Id);
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void TrackTask(FName Id);

	/** The player used something that ITaskWorld::Place made */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void UseThing(int32 Handle);
	/** A talk with this person has ended */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void Talked(FName Person);
	/** Something with a name happened, for example herd_escaped to the herd About, whose owner is Person. Jobs may begin or end by it, see "on" and "event" in event_jobs.json. */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void ReportEvent(FName Event, FName About, FVector Location, FName Person, bool bByPlayer = true);
	/** From HoamatVehicles::OnImpact */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void ReportImpact(float KilometresPerHour);
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void ReportVehicleLost(FName Vehicle);

	// --- money

	UFUNCTION(BlueprintPure, Category = "Tasks")
	int64 GetMoney() const { return Money.Balance(); }
	UFUNCTION(BlueprintPure, Category = "Tasks")
	int64 GetDebt() const { return Money.Debt(); }
	/** Cents; 0 if a reward pays for it */
	UFUNCTION(BlueprintPure, Category = "Tasks")
	int32 GetPrice(FName Id) const { return Money.PriceNow(Id); }
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	bool Buy(FName Id, float Count = 1) { return Money.Buy(Id, Count); }

	// --- police, fire, hospital. Places in Unreal units.

	/** Offence: a crime of HoamatPeople or an id of police.json. True if the police now know of it. */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	bool ReportOffence(FName Offence, FVector Location, float Severity, float Certainty, bool bCalled, bool bOfficerSaw);
	UFUNCTION(BlueprintPure, Category = "Tasks")
	FHoamatAttentionView GetAttention() const;
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void Surrender() { Police.Surrender(); }
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void ChangeLooks() { Police.ChangeLooks(); }
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void PlayerKnockedOut();
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	void ReportFire(int32 Id, FVector Location, float Size, bool bNoticed);
	/** False for children, who are never hurt */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	bool ReportHurt(int32 Id, FVector Location, bool bChild, bool bNoticed);

	// --- repair

	/**
	 * Kind of repair.json; Thing is the id of the damage list or 0. Returns the site. If the player did it and nobody
	 * has seen him yet, pass bPlayerSeen = false and bByPlayer = true: the first ReportOffence near it within half an
	 * hour makes it known, and without one there is a weaker complaint when somebody finds it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	int32 ReportBroken(FName Kind, int64 Thing, FVector Location, bool bPlayerSeen, bool bByPlayer = false);
	UFUNCTION(BlueprintPure, Category = "Tasks")
	TArray<FHoamatRepairView> GetRepairs() const;
	UFUNCTION(BlueprintCallable, Category = "Tasks")
	bool PayForRepair(int32 Site);
	/** 0 to 100 */
	UFUNCTION(BlueprintPure, Category = "Tasks")
	float GetGuilt(FName Town) const { return Repair.GuiltOf(Town); }

	// --- save

	/** Not in the middle of an arrest or in hospital */
	UFUNCTION(BlueprintPure, Category = "Tasks")
	bool CanSave() const { return Police.CanSave(); }
	FHoamatTasksState CaptureState() const;
	/** Null starts a new game */
	void RestoreState(const FHoamatTasksState* State);

	// --- events

	UPROPERTY(BlueprintAssignable, Category = "Tasks")
	FHoamatTaskEvent OnTask;
	UPROPERTY(BlueprintAssignable, Category = "Tasks")
	FHoamatMoneyChanged OnMoney;
	UPROPERTY(BlueprintAssignable, Category = "Tasks")
	FHoamatTasksAttention OnAttention;
	UPROPERTY(BlueprintAssignable, Category = "Tasks")
	FHoamatTaskScene OnScene;
	UPROPERTY(BlueprintAssignable, Category = "Tasks")
	FHoamatRepairChanged OnRepair;

	// --- the parts, for tests and links

	const FTaskData& GetData() const { return Data; }
	FTaskRunner& GetRunner() { return Runner; }
	/** The world as the tasks see it: the connected one or the stand-in */
	ITaskWorld& GetRunnerWorld() { return *World; }
	FHoamatPolice& GetPolice() { return Police; }
	FHoamatMoney& GetMoneyBook() { return Money; }
	/** Moves by hand in tests; follows the player otherwise */
	FTestTaskWorld& GetStandIn() { return *StandIn; }

	// --- UTickableWorldSubsystem

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	/** For the people and the radio */
	void TellDeed(int32 Site);
	FTaskData Data;
	FTaskRunner Runner;
	FHoamatMoney Money;
	FHoamatPolice Police;
	FHoamatRepair Repair;
	TUniquePtr<FTestTaskWorld> StandIn;
	IHoamatTasksGame NoGame;
	ITaskWorld* World = nullptr;
	ITaskPeople* People = nullptr;
	IPoliceUnits* Units = nullptr;
	IHoamatTasksGame* Game = nullptr;
	bool bReady = false;
	float UntilRepair = 0;
	int32 ScenesPlayed = 0;
	FVector2D LastPlayer = FVector2D::ZeroVector;
	FVector2D Velocity = FVector2D::ZeroVector;

	IHoamatTasksGame& Neighbour() { return Game ? *Game : NoGame; }
	const IHoamatTasksGame& Neighbour() const { return Game ? *Game : NoGame; }
	void Reconnect();
	void MoveStandIn(float Seconds);
	void PassTaskNews();
	void PassPoliceNews();
	void PassRepairNews();
	FText Words(const FString& In) const;
};
