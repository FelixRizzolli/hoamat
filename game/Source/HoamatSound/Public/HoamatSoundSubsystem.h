#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "HoamatSoundTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "HoamatSoundSubsystem.generated.h"

class UHoamatSynthComponent;
class UHoamatVehicleSound;
class USoundSubmix;
class UHoamatLimiterPreset;
class USubmixEffectReverbPreset;

namespace HoamatDsp { struct FShotParams; }

/** Walls around the listener */
struct FHoamatSurroundings
{
	/** Metres to the wall on the left and right of the listener, 0 if there is none */
	float Wall[2] = {};
	/** 0 open field, 1 closed on all sides */
	float Closed = 0;
	bool bRoof = false;
};

/**
 * The sound of the world: volume groups, short sounds at a place, steps, animals, wind, water, bells and
 * sirens. All of it is generated; the data is in Content/Hoamat/Sound/*.json.
 */
UCLASS()
class HOAMATSOUND_API UHoamatSoundSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UHoamatSoundSubsystem();
	virtual ~UHoamatSoundSubsystem() override;

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Volumes
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void ApplySettings(const FHoamatSoundSettings& To);

	UFUNCTION(BlueprintPure, Category = "Sound")
	const FHoamatSoundSettings& GetSettings() const { return Settings; }

	/** Set this as the submix of your own sounds, for example music and speech, so that the sliders work for them */
	UFUNCTION(BlueprintPure, Category = "Sound")
	USoundSubmix* GetGroup(EHoamatSoundGroup Group) const;

	// Time and weather, from the sky module
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void SetConditions(const FHoamatSoundConditions& To);

	UFUNCTION(BlueprintPure, Category = "Sound")
	const FHoamatSoundConditions& GetConditions() const { return Conditions; }

	// Short sounds
	/** A sound of shots.json at a place. Strength 0..1. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayShot(FName Shot, FVector Where, float Strength = 0.7f);

	/** One footstep. Ground: a name of surfaces.json, for example from GroundOf. Speed in cm/s. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayStep(FName Ground, FVector Where, float Speed = 150, float Kilograms = 75);

	/** Something breaks or is hit. Material: Metal, Glass, Wood, Stone, Vines, Crates, Body. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayImpact(FName Material, FVector Where, float Strength = 0.7f);

	/** Explosion, heard far away; starts no fire by itself */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayExplosion(FVector Where, float Strength = 1);

	/** Call it at the moment of the flash; the thunder comes later by itself */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayThunder(FVector Lightning);

	/** Somebody hoots, for vehicles without a sound component. Tone: HornSingle, HornTwin, HornTwinDeep, HornBuzz. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void PlayHorn(FName Tone, FVector Where, float Seconds = 0.6f);

	/** Which ground this is, from the physical material, the material or the mesh. Asphalt if unknown. */
	UFUNCTION(BlueprintPure, Category = "Sound")
	FName GroundOf(const FHitResult& Hit) const;

	// Lasting sounds. The key is free, for example the name of the burning thing.
	/** A bed of world.json such as Fire or Fountain at a place, until EndLasting. Calling it again changes place and strength. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void SetLasting(FName Key, FName Bed, FVector Where, float Strength = 1);

	UFUNCTION(BlueprintCallable, Category = "Sound")
	void EndLasting(FName Key);

	/** The siren on the roof of the fire station calls the volunteers: three tones of 15 s. Place: part of its name, Montan or Auer; None for all. */
	UFUNCTION(BlueprintCallable, Category = "Sound")
	void CallFireBrigade(FName Place = NAME_None);

	/** For tests and cutscenes: hear from here instead of the player's camera */
	void SetListener(const FVector& Where, const FRotator& Facing) { bOwnListener = true; ListenerAt = Where; ListenerFacing = Facing; }

	const FVector& GetListener() const { return ListenerAt; }
	const FHoamatSurroundings& GetSurroundings() const { return Around; }

	/** What sounds right now, for the log and tests */
	FString Describe() const;

	// For the parts of this module
	UHoamatSynthComponent* MakeSynth(AActor* Owner, EHoamatSoundGroup Group, bool bInSpace, int32 Channels = 0);
	void AddVehicle(UHoamatVehicleSound* Vehicle);
	void RemoveVehicle(UHoamatVehicleSound* Vehicle);

private:
	struct FShotVoice;
	struct FWorldVoice;
	struct FStrike { int32 Church = 0, Bell = 0; double At = 0; float Strength = 0.7f; };
	struct FLasting { FName Bed; FVector Where; float Strength = 1; };

	void MakeGroups();
	void FindListener();
	void LookAround();
	void ChooseVehicles();
	void UpdateWorld();
	void UpdateLasting();
	void UpdateBells();
	void Send(const HoamatDsp::FShotParams& Params, const FVector& Where, float Strength, bool bFar);
	void Strike(const FStrike& Now);
	void StartRoofSiren(int32 Siren, FName Tone);
	void WantWorldVoice(FName Key, FName Sound, float Gain, float Strength, const FVector* Where);
	void OnActorSpawned(AActor* Actor);
	AActor* GetHolder();

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundSubmix>> Groups;

	/** The reverb of engines and of the world, below their groups so that the sliders work for it too */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundSubmix>> Echoes;

	UPROPERTY(Transient)
	TObjectPtr<USubmixEffectReverbPreset> Reverb;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatLimiterPreset> Limiter;

	/** Carries the components of the world sounds */
	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;

	TArray<TWeakObjectPtr<UHoamatVehicleSound>> Vehicles;
	TArray<TSharedPtr<FShotVoice>> Shots;
	TMap<FName, TSharedPtr<FWorldVoice>> WorldVoices;
	TMap<int32, TSharedPtr<FShotVoice>> Bells;
	TArray<FStrike> Strikes;
	TMap<FName, FLasting> Lasting;

	FHoamatSoundSettings Settings;
	FHoamatSoundConditions Conditions;
	FHoamatSurroundings Around;
	FVector ListenerAt = FVector::ZeroVector;
	FRotator ListenerFacing = FRotator::ZeroRotator;
	FDateTime BellTime;
	FDelegateHandle SpawnHandle;
	bool bOwnListener = false, bReady = false;
	float LookLeft = 0, WorldLeft = 0, ChooseLeft = 0;
	uint32 Seed = 1;
	/** Sounds that somebody asked for and that do not exist; each is said once */
	TSet<FName> Missing;
};
