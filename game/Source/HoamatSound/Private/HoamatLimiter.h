#pragma once

#include "Dsp/Limiter.h"
#include "Sound/SoundEffectSubmix.h"
#include "HoamatLimiter.generated.h"

USTRUCT()
struct FHoamatLimiterSettings
{
	GENERATED_BODY()

	/** Highest sample that leaves the limiter */
	UPROPERTY()
	float Top = 0.94f;

	UPROPERTY()
	float LookSeconds = 0.005f;

	UPROPERTY()
	float ReleaseSeconds = 0.18f;
};

/** On the master group: many engines, a crash and a siren at once are louder than the output can be */
class FHoamatLimiter : public FSoundEffectSubmix
{
public:
	virtual void Init(const FSoundEffectSubmixInitData& InitData) override;
	virtual void OnPresetChanged() override {}
	virtual void OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData) override;

private:
	float SampleRate = 48000;
	TUniquePtr<HoamatDsp::FLimiter> Limiter;
};

UCLASS()
class UHoamatLimiterPreset : public USoundEffectSubmixPreset
{
	GENERATED_BODY()

public:
	EFFECT_PRESET_METHODS(HoamatLimiter)

	UPROPERTY()
	FHoamatLimiterSettings Settings;
};
