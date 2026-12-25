#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatDamage.generated.h"

/** A thing of the world that is not as it was built: a sign, a fence post, a lamp, a window */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatBroken
{
	GENERATED_BODY()

	/** The same in every session, see UHoamatDamageSubsystem::MakeId */
	UPROPERTY(BlueprintReadWrite, Category = "Damage")
	int64 Id = 0;

	/** Where it stood */
	UPROPERTY(BlueprintReadWrite, Category = "Damage")
	FVector Location = FVector::ZeroVector;

	/** Meaning is up to the thing, for example 1 bent, 2 broken off, 3 burnt. 0 is whole. */
	UPROPERTY(BlueprintReadWrite, Category = "Damage")
	uint8 Stage = 0;

	/** Direction of the blow or the fall, in degrees */
	UPROPERTY(BlueprintReadWrite, Category = "Damage")
	float Yaw = 0;

	/** Playtime in seconds from which it may be repaired. Below zero: never by itself. */
	UPROPERTY(BlueprintReadWrite, Category = "Damage")
	double RepairAt = -1;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FHoamatThingChanged, const FHoamatBroken& /*Thing, Stage 0 when repaired*/);
DECLARE_MULTICAST_DELEGATE(FHoamatDamageReloaded);

/**
 * Remembers what is broken in the world, over streaming and saving. It does not break anything itself: the
 * destruction system calls Break, and when a piece of the world is streamed in it asks FindNear what to show broken.
 */
UCLASS()
class HOAMATSAVE_API UHoamatDamageSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UHoamatDamageSubsystem* Get(const UObject* WorldContext);

	/**
	 * Id from the kind of thing (for example the mesh) and the place where it was built, to 10 cm. It stays the
	 * same when the map is generated again, as long as the thing is not moved. Never use the current place.
	 */
	UFUNCTION(BlueprintPure, Category = "Damage")
	static int64 MakeId(FName Kind, FVector BuiltAt);

	/** Adds or changes an entry. RepairAfter is in seconds of playtime; below zero it stays broken. */
	UFUNCTION(BlueprintCallable, Category = "Damage")
	void Break(int64 Id, FVector Location, uint8 Stage, float Yaw, float RepairAfter);

	UFUNCTION(BlueprintCallable, Category = "Damage")
	void Repair(int64 Id);

	/** Null when it is whole */
	const FHoamatBroken* Find(int64 Id) const { return Things.Find(Id); }

	UFUNCTION(BlueprintPure, Category = "Damage")
	TArray<FHoamatBroken> FindNear(FVector Location, float Radius) const;

	UFUNCTION(BlueprintPure, Category = "Damage")
	int32 Count() const { return Things.Num(); }

	/** After Break and after a repair */
	FHoamatThingChanged OnChanged;

	/** Another game was loaded or started: compare everything again */
	FHoamatDamageReloaded OnReloaded;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return Things.Num() > 0; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override { return GetWorld(); }
	virtual TStatId GetStatId() const override;

	/** One compact text instead of an object per thing, because there can be thousands */
	static FString Pack(const TMap<int64, FHoamatBroken>& Things);
	static bool Unpack(const FString& Text, TMap<int64, FHoamatBroken>& Out);

private:
	TMap<int64, FHoamatBroken> Things;
	float Age = 0;
	/** The player must be this far away, so that nothing is repaired before his eyes */
	float RepairDistance = 15000;
	int32 MaxThings = 20000;
};
