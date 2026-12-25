#pragma once

#include "CoreMinimal.h"
#include "HoamatFireCore.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatFireSubsystem.generated.h"

class AHoamatFireView;
class UHoamatDestructionSubsystem;

/** Number of the fire, place in cm, true if the player lit it */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatFireBegan, int32, Fire, FVector, Place, bool, bByPlayer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatFireOut, int32, Fire, FVector, Place);

USTRUCT(BlueprintType)
struct FHoamatFireInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	int32 Fire = 0;
	/** The strongest place in it: aim here */
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	FVector Place = FVector::ZeroVector;
	/** 0 a smoking post .. 1 a dozen things in full flames */
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	float Size = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Fire")
	bool bByPlayer = false;
};

/** Block "fire" of HoamatSave */
USTRUCT(BlueprintType)
struct HOAMATDESTRUCTION_API FHoamatFireSave
{
	GENERATED_BODY()

	UPROPERTY()
	FString Fires;
};

/** Fires in the world: who lights them, who puts them out, who is told. Places in cm. */
UCLASS()
class HOAMATDESTRUCTION_API UHoamatFireSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UHoamatFireSubsystem* Get(const UObject* WorldContext);

	/** Strength 0..1: match to petrol. Number of the fire, 0 if nothing there burns. */
	UFUNCTION(BlueprintCallable, Category = "Fire")
	int32 Ignite(FVector Place, float Strength, AActor* By);

	/** For hoses, extinguishers and buckets: call it as long as the water hits, with the litres of that time */
	UFUNCTION(BlueprintCallable, Category = "Fire")
	void Water(FVector Place, float Radius, float Litres);

	/** About 1 beside a burning fence */
	UFUNCTION(BlueprintPure, Category = "Fire")
	float HeatAt(FVector Place) const { return Core.HeatAt(Place / 100); }

	UFUNCTION(BlueprintPure, Category = "Fire")
	TArray<FHoamatFireInfo> GetFires() const;

	UFUNCTION(BlueprintCallable, Category = "Fire")
	FHoamatFireSave GetSave() const;
	/** Is loaded in the next frame, when the damage list is there too */
	UFUNCTION(BlueprintCallable, Category = "Fire")
	void SetSave(const FHoamatFireSave& Save);

	UPROPERTY(BlueprintAssignable, Category = "Fire")
	FHoamatFireBegan OnFireBegan;
	UPROPERTY(BlueprintAssignable, Category = "Fire")
	FHoamatFireOut OnFireOut;

	const FFireCore& GetCore() const { return Core; }
	/** Milliseconds of the last frame, without drawing */
	float GetMilliseconds() const { return LastMilliseconds; }

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	/** By the view */
	void Tick(float DeltaSeconds);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override;

private:
	void PassNews();
	void LoadNow();
	void Around();
	/** Sounds of fires that are gone */
	void Quiet(int32 Fire);

	FFireCore Core;
	UPROPERTY()
	TObjectPtr<UHoamatDestructionSubsystem> Break;
	UPROPERTY()
	TObjectPtr<AHoamatFireView> View;
	FFireWeather Weather;
	FString Pending;
	bool bPending = false;
	/** Seconds that a vehicle stood in the heat */
	TMap<TWeakObjectPtr<AActor>, float> Hot;
	TMap<int32, FVector> Sounds;
	float SinceWeather = 100, SinceAround = 0, SinceDanger = 0;
	float LastMilliseconds = 0;
};
