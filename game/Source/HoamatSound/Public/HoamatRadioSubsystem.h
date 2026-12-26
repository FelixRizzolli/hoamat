#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatRadioSubsystem.generated.h"

class UHoamatSoundSubsystem;
class UHoamatSynthComponent;
class UHoamatVehicleSound;
struct FHoamatRadioEntry;
class FHoamatRadioProgramme;

/** What the player did and when, so that the stations can talk about it */
USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatRadioEvent
{
	GENERATED_BODY()

	/** For example fire, vines_broken, chase, helped: see radio.json */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	FName What;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	FDateTime Time;
};

/** Block "radio" of a saved game */
USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatRadioState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	FName Station;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	bool bOn = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	float Volume = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	TArray<FHoamatRadioEvent> Events;

	/** When each item was heard last */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	TMap<FName, FDateTime> Heard;
};

/** The part of the world that the stations know, beside time and temperature */
USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatRadioWorld
{
	GENERATED_BODY()

	/** clear, cloudy, rain, snow, fog or storm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	FName Weather = TEXT("clear");

	/** Reputation in the village, -100 to 100 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	float TownReputation = 0;

	/** State of each story: none, offered, active, turn, done, failed */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Radio")
	TMap<FName, FName> Hooks;
};

USTRUCT(BlueprintType)
struct HOAMATSOUND_API FHoamatRadioStationInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Radio")
	FName Id;

	/** MHz */
	UPROPERTY(BlueprintReadOnly, Category = "Radio")
	float Frequency = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Radio")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "Radio")
	FText About;

	UPROPERTY(BlueprintReadOnly, Category = "Radio")
	bool bOnAir = true;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatRadioSubtitle, FText, Speaker, FText, Text, float, Seconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatRadioNowPlaying, FText, Station, FText, Title);

/**
 * The radio in the vehicles: invented stations that go on while nobody listens, music played by code and
 * spoken items as subtitles, because there are no voices yet. Data: radio.json, music.json, instruments.json.
 */
UCLASS()
class HOAMATSOUND_API UHoamatRadioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Radio in the vehicle of the player. A possessed vehicle is found by itself; call this if the player only sits in it. */
	UFUNCTION(BlueprintCallable, Category = "Radio")
	void TurnOn(AActor* Vehicle);

	UFUNCTION(BlueprintCallable, Category = "Radio")
	void TurnOff();

	UFUNCTION(BlueprintPure, Category = "Radio")
	bool IsPlaying() const;

	/** The next station that is on the air, in the order of the frequencies */
	UFUNCTION(BlueprintCallable, Category = "Radio")
	void NextStation() { Step(1); }

	UFUNCTION(BlueprintCallable, Category = "Radio")
	void PreviousStation() { Step(-1); }

	UFUNCTION(BlueprintCallable, Category = "Radio")
	void SetStation(FName Station);

	UFUNCTION(BlueprintCallable, Category = "Radio")
	void SetVolume(float To) { State.Volume = FMath::Clamp(To, 0.f, 1.f); }

	UFUNCTION(BlueprintPure, Category = "Radio")
	TArray<FHoamatRadioStationInfo> GetStations() const;

	UFUNCTION(BlueprintPure, Category = "Radio")
	FName GetStation() const { return State.Station; }

	/** Music from another vehicle, heard outside of it. None ends it. */
	UFUNCTION(BlueprintCallable, Category = "Radio")
	void SetVehicleRadio(AActor* Vehicle, FName Station);

	/** The player did something the stations may talk about. Report it once, when it happens. */
	UFUNCTION(BlueprintCallable, Category = "Radio")
	void AddEvent(FName What);

	UFUNCTION(BlueprintCallable, Category = "Radio")
	void SetWorld(const FHoamatRadioWorld& To) { World = To; }

	UFUNCTION(BlueprintPure, Category = "Radio")
	FHoamatRadioState GetState() const { return State; }

	UFUNCTION(BlueprintCallable, Category = "Radio")
	void SetState(const FHoamatRadioState& To);

	/** Subtitles as they are spoken (dialect, German, Italian) instead of the language of the game */
	UPROPERTY(BlueprintReadWrite, Category = "Radio")
	bool bAsSpoken = false;

	UPROPERTY(BlueprintAssignable, Category = "Radio")
	FHoamatRadioSubtitle OnSubtitle;

	UPROPERTY(BlueprintAssignable, Category = "Radio")
	FHoamatRadioNowPlaying OnNowPlaying;

	/** What is on the air now, for the log and tests */
	FString Describe() const;

private:
	struct FSet;

	void Step(int32 Direction);
	void FindVehicle();
	TSharedPtr<FSet> MakeSet(AActor* Vehicle, FName Station);
	bool Update(FSet& Set, bool bOwn);
	void Announce(const FHoamatRadioEntry& Entry, float Late);

	UPROPERTY(Transient)
	TObjectPtr<UHoamatSoundSubsystem> Sound;

	TSharedPtr<FHoamatRadioProgramme> Programme;
	TSharedPtr<FSet> Own;
	TArray<TSharedPtr<FSet>> Others;
	FHoamatRadioState State;
	FHoamatRadioWorld World;
	TWeakObjectPtr<AActor> LastPawn;
	bool bHasSound = false;
	double LookAgain = 0;
};
