#pragma once

#include "CoreMinimal.h"
#include "HoamatBreakCore.h"
#include "HoamatDestructionGame.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatDestructionSubsystem.generated.h"

class AHoamatDestructionView;
class USpotLightComponent;
class UInstancedStaticMeshComponent;
class ULevel;
class UPrimitiveComponent;
class UStaticMeshComponent;

/** Kind, id of the damage list, place in cm, true if the player did it. Stage 1 damaged, 2 broken, 3 burnt (after 2 if it stood), 0 repaired. A thing that is repaired while it is not registered comes with its id only. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FHoamatThingBroke, FName, Kind, int64, Id, FVector, Place, int32, Stage, bool, bByPlayer);

/** Another game was loaded: ask GetStage or Recall again, there is no OnBroke for each thing */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHoamatBreakCompared);

/** For the performance line and the tests */
USTRUCT(BlueprintType)
struct FHoamatDestructionCounts
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Things = 0;
	/** Drawn bodies of things and pieces */
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Instances = 0;
	/** Pieces that physics moves */
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Active = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Resting = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Small = 0;
	/** Invisible boxes in use */
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Solid = 0;
	/** Since the world began */
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	int32 Broken = 0;
	/** Time of the last frame on the game thread, all of this module */
	UPROPERTY(BlueprintReadOnly, Category = "Destruction")
	float Milliseconds = 0;
};

/** Everything in the world that can be broken: who registers it, who hits it, who is told. All places are in cm. */
UCLASS()
class HOAMATDESTRUCTION_API UHoamatDestructionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UHoamatDestructionSubsystem* Get(const UObject* WorldContext);

	/** The neighbours; the caller keeps it alive. Null: alone. Things that are there already are compared again. */
	void SetGame(IHoamatDestructionGame* InGame);

	// --- things. The number is good until RemoveThing.

	/** Foot in the middle, x along the thing. -1 if there is no such kind. Neighbours that touch form a row by themselves. */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	int32 AddThing(FName Kind, FVector Foot, float Yaw, float Stretch = 1);

	/** A row of sections between two points, on the ground if there is one, with an end post on each side if EndKind is set */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	TArray<int32> AddRow(FName Kind, FName EndKind, FVector From, FVector To, bool bOnGround = true);

	/** Falls with what it stands or hangs on: flower box on rail, crates on a stall */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void PutOn(int32 Thing, int32 On);

	/** Lamps, poles and boxes on one cable, for example a number for each street. Not 0. */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void SetCircuit(int32 Thing, int32 Circuit);

	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void RemoveThing(int32 Thing);

	/** Makes the meshes of an actor breakable whose names are in breakables.json. Loaded levels are done by themselves. */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	int32 Adopt(AActor* Actor);

	// --- breaking

	/** A blow at a place: fist 1.2 kN and 0.12 kJ, axe about 6 and 0.4. True if something was hit. */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	bool HitAt(FVector Place, FVector Direction, float Kilonewtons, float Kilojoules, AActor* By);

	/** For HoamatPlayer OnStruck: shoves, and blows on meshes that were adopted. Other blows arrive as damage. */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void Struck(const FHitResult& Hit, bool bShoved, AActor* By);

	/** Strength 0..1, gas bottle to tank lorry */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void Explode(FVector Place, float Strength, AActor* By);

	// --- over time

	/** For HoamatSave OnChanged with stage 0, or the repair crews */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void RepairThing(int64 Id);

	/** For HoamatSave OnReloaded: shows everything as the damage list has it */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void CompareAll();

	/** Takes away the pieces, for example after sleeping */
	UFUNCTION(BlueprintCallable, Category = "Destruction")
	void Sweep();

	UPROPERTY(BlueprintAssignable, Category = "Destruction")
	FHoamatThingBroke OnBroke;

	UPROPERTY(BlueprintAssignable, Category = "Destruction")
	FHoamatBreakCompared OnCompared;

	// --- looking

	UFUNCTION(BlueprintPure, Category = "Destruction")
	int32 FindThing(FVector Place, float Radius = 100) const;

	/** For things that are not registered, for example because they are far away: the id AddThing would give ... */
	int64 MakeId(FName Kind, const FVector& Foot) const { return Neighbour().MakeId(Kind, Foot); }
	/** ... and how the damage list has it. False: whole. */
	bool Recall(int64 Id, uint8& Stage, float& Yaw) const { return Neighbour().Recall(Id, Stage, Yaw); }

	/** -1 if there is no such thing */
	UFUNCTION(BlueprintPure, Category = "Destruction")
	int32 GetStage(int32 Thing) const;

	UFUNCTION(BlueprintPure, Category = "Destruction")
	FHoamatDestructionCounts GetCounts() const;
	/** Pieces that lie in the air, for tests. Slow. */
	int32 NumHanging() const;

	const FBreakData& GetData() const { return Data; }
	FBreakCore& GetCore() { return Core; }
	/** The neighbours, or the stand-in */
	IHoamatDestructionGame& GetGame() { return Neighbour(); }
	/** Broken hydrants that run, metres */
	TArray<FVector> GetJets() const;
	bool IsPlayerActor(const AActor* Actor) const { return IsPlayer(Actor); }
	/** Vehicles near the player, cm */
	void EachVehicle(TFunctionRef<void(AActor*, const FVector&)> Do) const;
	/** Where the player looks from, cm */
	FVector GetViewer() const { return Viewer(); }

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** By the view, before physics */
	void Tick(float DeltaSeconds);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override;

private:
	friend class AHoamatDestructionView;

	struct FMoverKnown
	{
		TWeakObjectPtr<UPrimitiveComponent> Body;
		FVector Half = FVector::ZeroVector, Middle = FVector::ZeroVector;
		bool bVehicle = false;
	};

	void HitThing(int32 Thing, const FVector& Place, const FVector& Direction, float Kilonewtons, float Kilojoules, AActor* By);
	void FindMovers();
	void DriveMovers(float DeltaSeconds);
	void PassNews();
	int32 Register(FName Kind, const FVector& Foot, float Yaw, float Stretch);
	/** The angle at which a fallen thing lies on the ground that is there */
	void LayDown(int32 Thing);
	void Join(int32 Thing);
	void OnLevelAdded(ULevel* Level, UWorld* InWorld);
	void OnLevelRemoved(ULevel* Level, UWorld* InWorld);
	int32 AdoptMesh(UStaticMeshComponent* Mesh, TArray<TPair<UStaticMeshComponent*, int32>>& With);
	/** Wires to the masts at their ends, which may be in another level */
	void TieSpans();
	/** What stands on a table or a bar falls with it */
	void StackUp(const TArray<int32>& Things);
	/** The lights of the map at lamps that are out */
	void SwitchLights();
	void SwitchLight(int32 Thing);
	void AdoptWith(const TArray<TPair<UStaticMeshComponent*, int32>>& With);
	FVector Viewer() const;
	bool IsPlayer(const AActor* Actor) const;
	IHoamatDestructionGame& Neighbour() { return Game ? *Game : Alone; }
	const IHoamatDestructionGame& Neighbour() const { return Game ? *Game : Alone; }

	FBreakData Data;
	FBreakCore Core;
	IHoamatDestructionGame Alone;
	IHoamatDestructionGame* Game = nullptr;

	UPROPERTY()
	TObjectPtr<AHoamatDestructionView> View;

	struct FSpan
	{
		FVector From = FVector::ZeroVector, To = FVector::ZeroVector;
		int32 Start = INDEX_NONE, End = INDEX_NONE;
	};
	TMap<int32, FSpan> Spans;
	/** Wires whose mast has fallen, for the next frame */
	TArray<int32> Torn;
	/** Gas bottles and fire bowls, for the next frame */
	struct FLater
	{
		FVector Place = FVector::ZeroVector;
		float Strength = 0;
		bool bExplodes = false;
	};
	TArray<FLater> Later;
	TArray<FMoverKnown> Movers;
	/** Of each moving body in the last frame (cm/s, cm), to see a crash */
	struct FSpeed
	{
		FVector Velocity = FVector::ZeroVector, At = FVector::ZeroVector;
		int32 Drive = -1;
	};
	TMap<TObjectKey<UPrimitiveComponent>, FSpeed> Speeds;
	int32 Drives = 0;
	TMap<TObjectKey<ULevel>, TArray<int32>> OfLevel;
	TMap<TObjectKey<ULevel>, TArray<TWeakObjectPtr<USpotLightComponent>>> LightsOf;
	/** Who broke it last, for people and traffic */
	TWeakObjectPtr<AActor> Culprit;
	float SinceMovers = 0, SinceSolid = 0;
	int32 NumBroken = 0;
	float LastMilliseconds = 0;
	FDelegateHandle Added, Removed;
};
