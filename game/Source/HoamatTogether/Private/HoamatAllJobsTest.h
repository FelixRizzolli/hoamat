#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatAllJobsTest.generated.h"

class AHoamatPerson;
class AHoamatVehicle;
class UHoamatTasksSubsystem;
struct FTaskRun;
struct FTaskStep;
struct FTaskStepRun;

/**
 * With -HoamatAllJobs=<report> every job and story is begun and played on the real map, by moving the player from place
 * to place, and the game quits. It looks for what is missing in the world: the giver, ground at the places, vehicles,
 * things. The ways, the driving and the talks are not tested. -HoamatOnlyJobs=a,b plays only these. See
 * tools\test-all-jobs.ps1.
 */
UCLASS()
class UHoamatAllJobsTest : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return !ReportFile.IsEmpty(); }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual TStatId GetStatId() const override;

private:
	enum class EPhase : uint8 { WaitForGame, Fall, Stand, Lie, Begin, Play, Rest };

	FString ReportFile;
	TArray<FString> Report;
	TArray<FName> Jobs;
	int32 Index = 0;
	EPhase Phase = EPhase::WaitForGame;
	float Seconds = 0;
	/** Since the run has changed */
	float Still = 0;
	FString LastState;
	int32 Good = 0, WithRemarks = 0;

	TWeakObjectPtr<AHoamatPerson> Me;
	/** What does not work, and what is only worth knowing */
	TArray<FString> Faults, Remarks;
	TSet<FString> Said;
	FVector2D At = FVector2D::ZeroVector;
	float SincePut = 0;
	bool bGround = false;
	bool bJumped = false;
	bool bKeyTried = false;
	bool bHeld = false;
	int32 Side = 0;
	/** Where the feet were put, and on what */
	FVector Put = FVector::ZeroVector;
	FString Surface;
	/** Before the player was dropped below the world */
	FVector Home = FVector::ZeroVector;
	bool bCarFell = false;
	bool bSlid = false;
	bool bFallFault = false;
	/** Things whose place has been looked at, and how many of them are not where the marker says or cannot be reached */
	TSet<int32> Looked;
	int32 WrongPlaces = 0;
	/** Markers that were looked at, those on a road, and those inside a wall or with goods on a road */
	TSet<FString> Markers;
	/** Where moving things have to go; the same keys as in Markers */
	TSet<FString> Goals;
	int32 OnRoad = 0;
	int32 BadMarkers = 0;
	int32 Unloads = 0;
	int32 FarUnloads = 0;
	void CheckUnload(const FTaskRun& Run, const FTaskStep& Step, const FVector2D& Marker, const FVector& Floor);
	/** Before the first job: the two wanted falls */
	int32 RescuesBefore = 0;
	void LookAtThings(const FTaskRun& Run, const FTaskStepRun& On, const FString& Where);
	/** Whether a person gets there on foot from any side, over the last metres */
	bool CanWalkTo(const FVector& Thing) const;
	void Drop();
	/** Places on a meadow, and their slope in degrees as Z */
	TArray<FVector> Slopes;
	bool StandOnSlopes(float DeltaSeconds);
	/** Knocked down and sent away while he lies, as after a fight on the way to the hospital. True when it is over. */
	bool JumpWhileLying(float DeltaSeconds);
	bool bLay = false;
	/** The same once more while a vehicle holds him */
	bool bHeldNext = false;
	/** True when it is over */
	bool IsBack(const TCHAR* Who);
	int32 Slips = 0;
	FString SideNote;
	int32 DoneBefore = 0;

	UHoamatTasksSubsystem* Tasks() const;
	APlayerController* Player() const;
	void Note(const FString& What);
	void Fault(const FString& What);
	void Remark(const FString& What);
	void Begin(FName Id);
	void Over(FName Id, bool bDone, const FString& Why);
	void Finish();

	void Act(const FTaskRun& Run, const FTaskStep& Step, const FTaskStepRun& On, float DeltaSeconds);
	/** Metres. True when he is there and has ground under him. */
	bool Go(const FVector2D& To, const FString& Where, float DeltaSeconds);
	void Walk();
	bool Drive(FName Vehicle, const FName Job);
	AHoamatVehicle* Lent(FName Job, FName Vehicle) const;
	void HoldKey(bool bDown);
};
