#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "HoamatSoundTypes.generated.h"

/** The volume sliders of the settings. Every sound belongs to one group below Master. */
UENUM(BlueprintType)
enum class EHoamatSoundGroup : uint8
{
	Master,
	Engine,
	World,
	Music,
	Speech
};

/** Everything worth saving. Plain numbers from 0 to 1. */
USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatSoundSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Master = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Engine = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float World = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Music = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Speech = 1;
};

/** Time and weather, as the sky module knows them. Decides which animals sing and when bells strike. */
USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatSoundConditions
{
	GENERATED_BODY()

	/** Local time of the game */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	FDateTime Time = FDateTime(2026, 6, 15, 10, 0, 0);

	/** Game seconds per real second */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float ClockSpeed = 1;

	/** Height of the sun in degrees. Above 90: work it out from the time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float SunHeight = 999;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Celsius = 18;

	/** Wind in m/s, direction it blows to */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	FVector Wind = FVector(2, 0, 0);

	/** 0 dry, 1 heavy rain */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Rain = 0;

	/** 0 dry, 1 standing water on the roads */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float WetGround = 0;

	/** 0 none, 1 everything covered: snow swallows sound */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	float Snow = 0;
};

/** What a vehicle sounds like at this moment. Filled every frame. */
USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatVehicleSoundState
{
	GENERATED_BODY()

	/** Name in Content/Hoamat/Sound/vehicles.json, for example Golf */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	FName Sound;

	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Rpm = 0;

	/** 0..1, how much fuel is burnt; 0 with a closed throttle */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Load = 0;

	/** Behind the gearbox */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float ShaftRpm = 0;

	/** -1 reverse, 0 neutral. A change is heard. */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	int32 Gear = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	bool bEngineOn = true;

	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	bool bStarter = false;

	/** cm/s */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	FVector Velocity = FVector::ZeroVector;

	/** cm/s of the tyres over the ground, the worst wheel */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Slip = 0;

	/** 0..1, part of the wheels on the ground */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Contact = 1;

	/** Name in surfaces.json. None: the sound module looks at the ground itself. */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	FName Surface;

	/** -1 less than none .. 1: the hardest hit of a spring since the last frame */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float SuspensionHit = 0;

	/** Engine damage, 0..1 */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Damage = 0;

	/** 0..1, how flat the worst tyre is */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float FlatTyre = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	bool bIndicator = false;

	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	bool bHorn = false;

	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	bool bHandbrake = false;

	/** The listener sits inside the closed cabin. An open door or a lost window: a value between 0 and 1. */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Inside = 0;

	/** Name of a siren in tones.json, None is silent */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	FName Siren;

	/** Burning, 0..1 */
	UPROPERTY(BlueprintReadWrite, Category = "Sound")
	float Fire = 0;
};

UINTERFACE(MinimalAPI)
class UHoamatVehicleSoundSource : public UInterface
{
	GENERATED_BODY()
};

/** A vehicle implements this to be heard. Without it, a Chaos vehicle is read directly, with less detail. */
class HOAMATSOUND_API IHoamatVehicleSoundSource
{
	GENERATED_BODY()

public:
	/** Called every frame. State keeps its values from the last call. */
	virtual void GetVehicleSoundState(FHoamatVehicleSoundState& State) const = 0;

	/** Return true if the vehicle calls UHoamatVehicleSound::Impact itself; otherwise hits are guessed from jumps of the speed */
	virtual bool ReportsImpacts() const { return false; }
};
