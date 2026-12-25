#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "HoamatSoundTypes.h"
#include "HoamatVehicleSound.generated.h"

class UHoamatSoundSubsystem;
class UHoamatSynthComponent;
struct FHoamatVehicleSoundData;

/**
 * All sounds of one vehicle: engine, exhaust, gears, tyres, wind, doors, horn, siren, fire.
 * UHoamatSoundSubsystem adds it to every vehicle by itself. Up close the engine and the exhaust are two
 * sources in their places, further away the whole vehicle is one, and only the nearest ones are heard.
 */
UCLASS(ClassGroup = Sound, meta = (BlueprintSpawnableComponent))
class HOAMATSOUND_API UHoamatVehicleSound : public UActorComponent
{
	GENERATED_BODY()

public:
	UHoamatVehicleSound();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Name in vehicles.json. None: from the interface or from the name of the vehicle's data asset (DA_Golf). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	FName Sound;

	/** Instead of the interface: fills the state every frame. For code that joins two modules. */
	TFunction<void(FHoamatVehicleSoundState&)> Reader;

	/** True if Impact is called by somebody else; then hits are not guessed from jumps of the speed */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	bool bImpactsReported = false;

	/** A sound of the body from shots.json, for example DoorOpen, Handbrake. Strength 0..1. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayBody(FName Shot, float Strength = 0.7f);

	/** The door of this vehicle, thrown or opened */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayDoor(bool bOpen, float Strength = 0.7f);

	/** The vehicle hit something. Material: Metal, Glass, Wood, Stone, Vines, Crates, Body. Strength 0..1. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void Impact(FName Material, float Strength, FVector Where);

	const FHoamatVehicleSoundState& GetState() const { return State; }

	/** Null until the first frame */
	const TSharedPtr<const FHoamatVehicleSoundData>& GetData() const { return Data; }

	/** Set by the subsystem: 0 silent, 1 one source, 2 everything */
	void SetDetail(int32 To);
	int32 GetDetail() const { return Detail; }
	/** Parked, engine off: needs no source */
	bool IsQuiet() const;
	/** For tests: costs and levels */
	const TArray<TObjectPtr<UHoamatSynthComponent>>& GetParts() const { return Parts; }

private:
	void ReadState(float DeltaTime);
	void ReadChaosVehicle(float DeltaTime);
	void FindData();
	void Update(float DeltaTime);
	UHoamatSynthComponent* MakePart(uint8 Parts, const FVector& Place);
	void RemoveParts();
	void MeasureBody();
	FVector PlaceOf(const FVector& FromGround) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHoamatSynthComponent>> Parts;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatSynthComponent> Horn;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatSynthComponent> Siren;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatSynthComponent> Fire;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatSoundSubsystem> Subsystem;

	TSharedPtr<const FHoamatVehicleSoundData> Data;
	FHoamatVehicleSoundState State;
	FName DataName, SirenName, Ground;
	FVector LastVelocity = FVector::ZeroVector;
	float GroundLeft = 0, IndicatorLeft = 0, ImpactPause = 0, SpringPause = 0, SmoothLoad = 0;
	TArray<float> LastSprings;
	FBox Body = FBox(ForceInit);
	int32 Detail = 0, LastGear = 0;
	bool bLastHandbrake = false, bIndicatorTick = false, bFirst = true, bWarned = false;
};
