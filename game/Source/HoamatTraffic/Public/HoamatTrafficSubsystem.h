#pragma once

#include "CoreMinimal.h"
#include "HoamatTrafficTypes.h"
#include "HoamatTravel.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatTrafficSubsystem.generated.h"

class AHoamatTrafficActor;
struct FHoamatTrafficImpl;

/**
 * Vehicles and passers-by around the player. Starts by itself in game worlds whose map is listed in
 * Content/Hoamat/Traffic/traffic.json, or with -HoamatTraffic=<name of a .lanes file>. Distances in cm.
 */
UCLASS()
class HOAMATTRAFFIC_API UHoamatTrafficSubsystem : public UTickableWorldSubsystem, public IHoamatTravel
{
	GENERATED_BODY()

public:
	UHoamatTrafficSubsystem();
	UHoamatTrafficSubsystem(FVTableHelper& Helper);
	virtual ~UHoamatTrafficSubsystem() override;

	static UHoamatTrafficSubsystem* Get(const UWorld* World);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** False if this map has no lanes */
	UFUNCTION(BlueprintPure, Category = "Traffic")
	bool IsRunning() const;

	/** Call it when the hour or the weather changes. Without it it is a dry working day in June, 10 o'clock. */
	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void SetConditions(const FHoamatTrafficConditions& Conditions);

	/** Everything that happens, for sound, people and police */
	FHoamatTrafficReported OnReport;

	/** Set by HoamatPeople: false for children, who run home instead of being hurt. Passers-by are adults. */
	TFunction<bool(FName /*Person*/)> CanBeHurt;

	/** Null to draw simple figures again */
	void SetBodies(IHoamatTrafficBodies* Bodies);

	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void GetVehicles(FVector Place, float Radius, TArray<FHoamatTrafficVehicle>& Vehicles) const;

	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void GetPersons(FVector Place, float Radius, TArray<FHoamatTrafficPerson>& Persons) const;

	/**
	 * Turns a vehicle of the traffic into a real one with physics, at its place and speed, for example
	 * because the player wants to drive it. With bDriverOut the driver stands beside it afterwards.
	 */
	UFUNCTION(BlueprintCallable, Category = "Traffic")
	AActor* TakeVehicle(int32 Id, bool bDriverOut);

	/** The traffic minds the player, everything the player drives and all pawns by itself. This is for other
	 *  things on the road: barriers, crates, a cow. Destroyed actors are forgotten. */
	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void AddObstacle(AActor* Actor);

	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void RemoveObstacle(AActor* Actor);

	/** A shot, a fire, a madman: people run, drivers turn round, race off or leave their cars. Strength 0 to 1. */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Chaos")
	void Frighten(FVector Place, float Radius, float Strength = 1);

	/** Knocks a passer-by over. False: no such person. */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Chaos")
	bool KnockDown(int32 PersonId, float Seconds = 6);

	/** Takes a passer-by away at once, also one who lies on the ground, for example into an ambulance. A named person's trip ends as Interrupted. */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Chaos")
	bool RemovePerson(int32 PersonId);

	/** Nobody drives into the circle any more; vehicles choose another way or turn round. Close and open with the same numbers. */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Chaos")
	void CloseRoad(FVector Place, float Radius, bool bClosed);

	/** From edge to edge in cm, 0 if there is no road within 30 m */
	UFUNCTION(BlueprintPure, Category = "Traffic")
	float RoadWidth(FVector Place) const;

	/** True if the middle of a lane, also inside a junction, passes closer than Within cm: what stands there is in the way of the traffic */
	UFUNCTION(BlueprintPure, Category = "Traffic")
	bool IsOnLane(FVector Place, float Within = 160) const;

	/**
	 * Follows the road from Place the way somebody with this velocity goes, straight on at junctions, and gives
	 * the narrowest place between Near and Far cm that is no junction. False: no road, or it ends before.
	 */
	UFUNCTION(BlueprintCallable, Category = "Traffic")
	bool FindRoadAhead(FVector Place, FVector Velocity, float Near, float Far, FHoamatRoadSpot& Spot) const;

	/**
	 * Puts a vehicle without a driver there, for example across the road as a block. The others drive round it if there is
	 * room; use CloseRoad as well so that they choose another way. Returns its number for TakeVehicle and RemoveVehicle, 0: no such kind or no road near.
	 */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Units")
	int32 PlaceVehicle(FName Kind, const FTransform& At);

	/** Drives with blue light and siren */
	UFUNCTION(BlueprintPure, Category = "Traffic|Units")
	bool HasBlueLight(int32 VehicleId) const;

	/** Takes away what PlaceVehicle has put there */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Units")
	bool RemoveVehicle(int32 Id);

	/** As many vehicles and persons as traffic.json allows at any hour, for measuring */
	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void SetFull(bool bFull);

	/** Returns the number of the unit, 0 if there is no such kind. It is on its way until DismissUnit. */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Units")
	int32 SendUnit(const FHoamatUnitOrder& Order);

	/** Another goal for a unit; Kind and From do not matter */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Units")
	bool ChangeUnit(int32 UnitId, const FHoamatUnitOrder& Order);

	UFUNCTION(BlueprintCallable, Category = "Traffic|Units")
	FHoamatUnitStatus GetUnit(int32 UnitId) const;

	/** The unit switches off its blue light, drives away and vanishes out of sight */
	UFUNCTION(BlueprintCallable, Category = "Traffic|Units")
	void DismissUnit(int32 UnitId);

	UFUNCTION(BlueprintCallable, Category = "Traffic|Save")
	FHoamatTrafficSave GetSave() const;

	UFUNCTION(BlueprintCallable, Category = "Traffic|Save")
	void SetSave(const FHoamatTrafficSave& Save);

	UFUNCTION(BlueprintCallable, Category = "Traffic")
	FHoamatTrafficStats GetStats() const;

	UFUNCTION(BlueprintCallable, Category = "Traffic")
	void ResetStats();

	// IHoamatTravel
	virtual bool StartTrip(const FHoamatTrip& Trip) override;
	virtual void InterruptTrip(FName Person) override;
	virtual bool ResumeTrip(FName Person) override;
	virtual void CancelTrip(FName Person) override;
	virtual FHoamatTripStatus GetTrip(FName Person) const override;
	virtual float EstimateTrip(const FHoamatTrip& Trip) const override;
	virtual bool GetRoute(const FHoamatTrip& Trip, TArray<FVector>& Points) const override;
	virtual bool IsOnRoad(const FVector& Point, bool& bCrossing) const override;
	virtual FHoamatTripChanged& OnTripChanged() override { return TripChanged; }

private:
	friend struct FHoamatTrafficImpl;

	UPROPERTY(Transient)
	TObjectPtr<AHoamatTrafficActor> Drawn;

	TUniquePtr<FHoamatTrafficImpl> Impl;
	FHoamatTripChanged TripChanged;
};
