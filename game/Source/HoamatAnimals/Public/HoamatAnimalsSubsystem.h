#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatAnimalCore.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatAnimalsSubsystem.generated.h"

class FAnimalModel;
class UBoxComponent;
class UInstancedStaticMeshComponent;

UENUM(BlueprintType)
enum class EHoamatAnimalEvent : uint8
{
	/** A herd got out through a hole in the fence; Count are outside */
	Escaped,
	/** All are back */
	Returned,
	Frightened,
	/** Thrown clear by a vehicle. It gets up again; nobody is hurt. */
	Bumped,
	/** A goat rammed the player; Push in cm/s */
	Rammed,
	OnRoad,
	OffRoad,
	Chase,
	ChaseEnd,
	BeesAngry,
	BeesCalm,
};

/** Something the owner, the neighbours, the police or a task may want to know */
USTRUCT(BlueprintType)
struct HOAMATANIMALS_API FHoamatAnimalEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	EHoamatAnimalEvent What = EHoamatAnimalEvent::Frightened;

	/** Id of the herd in groups.json and of its species, for example cow */
	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FName Group;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FName Species;

	/** Number for Lead and LetGo */
	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	int32 Animal = 0;

	/** Person who minds, may be empty: then the nearest farm */
	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FName Owner;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	bool bByPlayer = false;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	int32 Count = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FVector Push = FVector::ZeroVector;

	/** The person or vehicle, if it is an actor */
	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	TWeakObjectPtr<AActor> Actor;
};

USTRUCT(BlueprintType)
struct HOAMATANIMALS_API FHoamatAnimalInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	int32 Animal = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FName Species;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FName Group;

	UPROPERTY(BlueprintReadOnly, Category = "Animals")
	FVector Location = FVector::ZeroVector;
};

/** One herd with a hole in its fence or outside of it. All others are as always and need no saving. */
USTRUCT()
struct HOAMATANIMALS_API FHoamatAnimalsHerdSave
{
	GENERATED_BODY()

	UPROPERTY()
	FName Group;

	UPROPERTY()
	bool bGap = false;

	UPROPERTY()
	FVector2D Gap = FVector2D::ZeroVector;

	UPROPERTY()
	bool bEscaped = false;

	UPROPERTY()
	bool bOnRoad = false;

	UPROPERTY()
	TArray<FVector2D> Outside;
};

/** Block "animals" of the saved game */
USTRUCT()
struct HOAMATANIMALS_API FHoamatAnimalsSave
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FHoamatAnimalsHerdSave> Herds;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatOnAnimalEvent, const FHoamatAnimalEvent&, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatOnAnimalSound, FName, Sound, FVector, Location, float, Strength);

/** Solid body of a large animal near a vehicle. Slow vehicles have to stop for it. */
UCLASS(NotPlaceable, Transient)
class HOAMATANIMALS_API AHoamatAnimalBody : public AActor
{
	GENERATED_BODY()

public:
	AHoamatAnimalBody();

	UPROPERTY()
	TObjectPtr<UBoxComponent> Box;

	int32 Animal = INDEX_NONE;
};

/**
 * The animals of the area. Starts by itself on the maps named in animals.json. It knows no other game module:
 * whoever joins the modules calls the functions below and listens to the two events.
 */
UCLASS()
class HOAMATANIMALS_API UHoamatAnimalsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UHoamatAnimalsSubsystem* Get(const UObject* WorldContext);

	// --- what the others tell

	/** From the sky, now and then. Rain 0..1. */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	void SetConditions(float Hour, int32 Month, float Celsius, float Rain);

	/** Needed to get cows off the road */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	void ReportHorn(FVector Location, bool bByPlayer = true);

	/** Crash 0.4, shot or thunder 1, explosion 2 */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	void ReportBang(FVector Location, float Loud = 1, bool bByPlayer = true);

	/** A fence or gate is broken or open. True if there is a pasture that animals can leave now. */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	bool OpenFence(FVector Location);

	UFUNCTION(BlueprintCallable, Category = "Animals")
	void CloseFence(FVector Location);

	/** Somebody hit a hive */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	bool DisturbBees(FVector Location, AActor* By);

	/** Takes a cow, horse, donkey, sheep or goat on the rope. False if it does not want to. */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	bool Lead(int32 Animal, AActor* By);

	UFUNCTION(BlueprintCallable, Category = "Animals")
	void LetGo(int32 Animal);

	/** The owner fetches them himself */
	UFUNCTION(BlueprintCallable, Category = "Animals")
	void BringHome(FName Group);

	UFUNCTION(BlueprintCallable, Category = "Animals")
	TArray<FHoamatAnimalInfo> FindNear(FVector Location, float Radius, FName Species = NAME_None) const;

	/** Word for the dogs, "ape" or "vespa", from the vehicle. Without it the name of the actor's class counts. */
	TFunction<FName(const AActor&)> KindOf;
	/** Children and others that no goat and no bee may touch */
	TFunction<bool(const AActor&)> IsProtected;
	/** Vehicles and persons that are no actors, for example those of the traffic */
	TFunction<void(TArray<FAnimalMover>&)> MoreMovers;

	UPROPERTY(BlueprintAssignable, Category = "Animals")
	FHoamatOnAnimalEvent OnAnimalEvent;

	/** Names for HoamatSound */
	UPROPERTY(BlueprintAssignable, Category = "Animals")
	FHoamatOnAnimalSound OnAnimalSound;

	/** A goat pushes characters by itself. Off if somebody else does it. */
	UPROPERTY(BlueprintReadWrite, Category = "Animals")
	bool bPushCharacters = true;

	// --- saving

	FHoamatAnimalsSave GetSave() const;
	void SetSave(const FHoamatAnimalsSave& From);

	// --- for tests and tools

	const FAnimalCore& GetCore() const { return Core; }
	/** Null while the species is drawn as a stand-in */
	FAnimalModel* GetModel(FName Species) const;
	/** Other groups than those of the map */
	void UseGroups(const TArray<FAnimalGroupData>& Groups, uint32 Seed = 1);
	/** Looks from here instead of from the camera */
	void SetViewer(const FVector& Location) { bOwnViewer = true; ViewerAt = Location; }
	/** Simple shapes instead of the models, to compare the frame time. Needs -HoamatAnimalsBoth. */
	bool bStandIns = false;
	bool bHidden = false;
	int32 CountDrawn() const;
	int32 CountBodies() const;
	/** Milliseconds of the last frame: thinking with ground traces, and drawing */
	float ThinkMs = 0, DrawMs = 0;

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	struct FPart
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		/** Middle and size in metres for the usual animal */
		FVector At = FVector::ZeroVector;
		FVector Size = FVector::OneVector;
		/** 0 body, 1 head, 2.. legs or wings: how it moves */
		int32 Role = 0;
		/** Drawn from far away too */
		bool bFar = false;
		TArray<FTransform> Places;
	};
	struct FMoverActor
	{
		TWeakObjectPtr<AActor> Actor;
		FAnimalMover Mover;
		FVector2D Half = FVector2D(0.3, 0.3);
	};

	FAnimalCore Core;
	TArray<TArray<FPart>> Looks;
	/** Per species, empty for the stand-ins */
	TArray<TSharedPtr<FAnimalModel>> Models;
	TArray<FMoverActor> Actors;
	TArray<FAnimalMover> Movers;
	float LookLeft = 0;
	bool bReady = false;
	bool bOwnViewer = false;
	FVector ViewerAt = FVector::ZeroVector;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AHoamatAnimalBody>> Bodies;

	void Load();
	void MakeLooks(const FString& Json);
	void FindActors();
	void ReadMovers();
	void Draw();
	void PlaceBodies();
	void SendNews();
};
