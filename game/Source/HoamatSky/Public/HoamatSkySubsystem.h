#pragma once

#include "CoreMinimal.h"
#include "HoamatAstronomy.h"
#include "HoamatSkyTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatSkySubsystem.generated.h"

class AHoamatSky;
class FHoamatClimate;
struct FHoamatSkyData;

/** A flash of lightning. The thunder follows after ThunderDelay seconds, for HoamatSound */
USTRUCT(BlueprintType)
struct HOAMATSKY_API FHoamatLightning
{
	GENERATED_BODY()

	/** Where it strikes the ground */
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	FVector Location = FVector::ZeroVector;
	/** From the camera, metres */
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	float Distance = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	float ThunderDelay = 0;
	/** 0.5 weak to 1.5 strong */
	UPROPERTY(BlueprintReadOnly, Category = "Weather")
	float Strength = 1;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatWeatherChanged, FName, Before, FName, Now);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatLightningStruck, const FHoamatLightning&, Lightning);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatLampsSwitched, bool, bOn);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatHourStruck, int32, Hour);

/**
 * Time, sky, light and weather. The only class that other modules need.
 *
 * Runs by itself in every map with a SkyAtmosphere actor: it switches the sky lights of the map off and uses its own.
 * Times are local times (Central European, with summer time) unless the name says UTC.
 */
UCLASS()
class HOAMATSKY_API UHoamatSkySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UHoamatSkySubsystem();
	UHoamatSkySubsystem(FVTableHelper& Helper);
	virtual ~UHoamatSkySubsystem() override;

	static UHoamatSkySubsystem* Get(const UObject* WorldContext);

	// ---- time ----

	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FDateTime GetLocalTime() const;
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FDateTime GetUtcTime() const { return Utc; }
	/** Jumps in time. The ground gets the water and snow that the weather of the weeks before has left */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void SetLocalTime(FDateTime Local);
	/** Lets hours pass, for sleeping or waiting */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void SkipHours(float Hours);
	/** Seconds in the game per real second: 1 real time, 0 stands still */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void SetTimeScale(float Scale);
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetTimeScale() const { return TimeScale; }
	/** Speeds for the settings menu: 4, 10 and 20. A day then takes 6, 2.4 or 1.2 hours of play */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	TArray<float> GetTimeScaleChoices() const;
	/** The speed the player has chosen in the settings. Not part of a saved game */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetPreferredTimeScale() const;
	/** Sets the speed and keeps it in the user settings. For the settings menu; missions use SetTimeScale */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void SetPreferredTimeScale(float Scale);
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	EHoamatSeason GetSeason() const;

	// ---- light ----

	/** Points to the sun */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FVector GetSunDirection() const { return Bodies.Sun.Direction; }
	/** Degrees over the level horizon */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetSunElevation() const { return Bodies.Sun.Elevation; }
	/** False while the sun is behind the mountains around Montan */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	bool IsSunOverMountains() const;
	/** Light on open ground in lux */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetLightLevel() const { return Lux; }
	/** Street lamps are lit; vehicles of the traffic can use it for their lights */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	bool AreLampsOn() const { return bLampsOn; }
	const FHoamatSkyBodies& GetBodies() const { return Bodies; }

	// ---- weather ----

	/** Name of the present weather as in weather.json, for example Rain */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FName GetWeather() const;
	/** Name to show to the player */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	static FText GetWeatherTitle(FName Weather);
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	TArray<FName> GetWeatherNames() const;
	/** All numbers of the present weather, mixed during a change */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FHoamatWeatherLook GetWeatherLook() const { return Look; }
	/** Holds one kind of weather until ReleaseWeather. Seconds is the real time of the change */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	bool ForceWeather(FName Weather, float Seconds = 20);
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void ReleaseWeather(float Seconds = 20);
	/** The weather that will come if none is forced */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	TArray<FHoamatForecast> GetForecast(float Hours = 48);
	/** Lets lightning strike, for missions. The next one of a thunderstorm comes by itself */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void Strike(FVector Location, float Strength = 1);

	// ---- at a point ----

	/** Air, degrees Celsius */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetTemperature(FVector Location) const;
	/** Wind with gusts, cm per second */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FVector GetWind(FVector Location) const;
	/** Wind of the weather and the valley without gusts, cm per second. For what makes its own gusts, such as plants */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FVector GetMeanWind(FVector Location) const;
	/** Rain and snow, mm per hour */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetPrecipitation() const { return Look.Precipitation; }
	/** Height in metres above which it snows, if anything falls */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	float GetSnowLine() const;
	/** State of open ground. bFindRoof looks for a roof above, which costs one line trace */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	FHoamatSurfaceState GetSurface(FVector Location, bool bFindRoof = false) const;
	/** What rain, wetness and wind do to a fire. Costs one line trace */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	FHoamatFireWeather GetFireWeather(FVector Location) const;
	/** Something solid within 30 m above the point */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	bool IsSheltered(FVector Location) const;

	/** In a room: a roof above and walls on most sides. Casts up to nine rays, so do not ask for hundreds of places in one frame. */
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	bool IsIndoors(FVector Location) const;

	// ---- presets, quality, saving ----

	/** A moment from presets.json, for example GoldenHour or FirstSnow */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	bool ApplyPreset(FName Preset);
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	TArray<FName> GetPresetNames() const;
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	static FText GetPresetTitle(FName Preset);

	/** 0 low, 1 medium, 2 high, 3 epic. -1, as at the start: clouds and rain follow sg.EffectsQuality, fog and cloud shadows sg.ShadowQuality */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void SetQuality(int32 Level);
	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	int32 GetQuality() const { return Effects; }

	UFUNCTION(BlueprintPure, Category = "Hoamat|Sky")
	FHoamatSkySave GetSave() const;
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void SetSave(const FHoamatSkySave& Save);
	/** The same as one block of bytes, name of the block: Sky */
	TArray<uint8> GetSaveBytes() const;
	bool SetSaveBytes(const TArray<uint8>& Bytes);

	/** Shows the sky in a map without a SkyAtmosphere, too */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void StartSky();
	/** Gives the map its own lights back */
	UFUNCTION(BlueprintCallable, Category = "Hoamat|Sky")
	void StopSky();
	AHoamatSky* GetSkyActor() const { return Sky; }

	UPROPERTY(BlueprintAssignable, Category = "Hoamat|Sky")
	FHoamatWeatherChanged OnWeatherChanged;
	UPROPERTY(BlueprintAssignable, Category = "Hoamat|Sky")
	FHoamatLightningStruck OnLightning;
	UPROPERTY(BlueprintAssignable, Category = "Hoamat|Sky")
	FHoamatLampsSwitched OnLampsSwitched;
	/** Every full hour, for church bells and opening times */
	UPROPERTY(BlueprintAssignable, Category = "Hoamat|Sky")
	FHoamatHourStruck OnHour;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TUniquePtr<FHoamatClimate> Climate;
	TUniquePtr<FHoamatSkyData> Data;
	bool bLoaded = false;

	UPROPERTY()
	TObjectPtr<AHoamatSky> Sky;

	FDateTime Utc;
	float TimeScale = 10;
	int32 Seed = 1;
	int32 Quality = -1;
	int32 Effects = -1;
	int32 Shadows = -1;
	void FollowQuality();
	int32 LastHour = -1;

	FHoamatSkyBodies Bodies;
	float Lux = 0;
	bool bLampsOn = false;
	/** 0 off to 1 on; lamps need a moment to warm up */
	float LampGlow = 0;

	FHoamatWeatherLook Look;
	/** Look at the start of a forced change */
	FHoamatWeatherLook ChangeFrom;
	float ChangeSeconds = 0;
	float ChangeTime = 0;
	FName Forced;
	FName Shown;
	float ValleyTemperature = 10;

	FHoamatSkyGround Ground;
	float GroundHours = 0;

	/** Steady clock for gusts, real seconds without pause */
	double WindTime = 0;
	float NextStrike = -1;
	float RoomAge = 0;
	float Indoors = 0;
	bool bInRoom = false;
	/** Counts random strikes, so that a test sees the same ones */
	FRandomStream Random;

	void Refresh(float RealSeconds, bool bJump);
	void UpdateLamps(float RealSeconds, bool bJump);
	void UpdateLightning(float RealSeconds);
	FVector ViewPoint() const;
};
