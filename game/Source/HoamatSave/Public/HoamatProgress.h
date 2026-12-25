#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatProgress.generated.h"

/** The block "progress" of a save */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatProgressState
{
	GENERATED_BODY()

	/** Time in the game without menus and loading */
	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	double PlaytimeSeconds = 0;

	/** Metres driven with each vehicle, by the asset name of its data */
	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	TMap<FName, double> Odometer;

	/** Discovered places and when, in seconds of playtime */
	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	TMap<FName, double> Places;

	/** Highest speed ever driven, in km/h */
	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	float TopSpeedKmh = 0;
};

/** A place from places.json. Its name is the text "place.<id>". */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatPlace
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	FName Id;

	/** In the world, in cm. The height is not used. */
	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	FVector2D Location = FVector2D::ZeroVector;

	/** Coming this near discovers it, in cm */
	UPROPERTY(BlueprintReadOnly, Category = "Progress")
	float Radius = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatPlaceDiscovered, FName, Place);

/** Playtime, odometers and discovered places of the running game. They are saved with it. */
UCLASS()
class HOAMATSAVE_API UHoamatProgressSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UHoamatProgressSubsystem* Get(const UObject* WorldContext);

	UFUNCTION(BlueprintPure, Category = "Progress")
	const FHoamatProgressState& GetState() const { return State; }

	/** Metres driven with a vehicle. None means the one in use. */
	UFUNCTION(BlueprintPure, Category = "Progress")
	double GetOdometer(FName Vehicle) const;

	/** Metres driven with all vehicles */
	UFUNCTION(BlueprintPure, Category = "Progress")
	double GetTotalDistance() const;

	UFUNCTION(BlueprintPure, Category = "Progress")
	TArray<FHoamatPlace> GetPlaces() const { return Places; }

	UFUNCTION(BlueprintPure, Category = "Progress")
	bool IsDiscovered(FName Place) const { return State.Places.Contains(Place); }

	UFUNCTION(BlueprintPure, Category = "Progress")
	FName NearestPlace(FVector Location) const;

	UPROPERTY(BlueprintAssignable, Category = "Progress")
	FHoamatPlaceDiscovered OnPlaceDiscovered;

	/** The game tells which vehicle the player drives now. None when on foot. */
	void SetVehicle(FName Vehicle);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return bReady; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override { return GetWorld(); }
	virtual TStatId GetStatId() const override;

private:
	FHoamatProgressState State;
	TArray<FHoamatPlace> Places;
	FName Vehicle;
	float PlacesAge = 0;
	bool bReady = false;
};
