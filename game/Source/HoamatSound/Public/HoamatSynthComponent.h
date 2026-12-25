#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "HoamatSynthComponent.generated.h"

class FHoamatVoice;
struct FHoamatVoiceLink;

/** Plays one generated sound. Made by the sound module only; other modules use UHoamatSoundSubsystem. */
UCLASS(ClassGroup = Sound, NotBlueprintable)
class HOAMATSOUND_API UHoamatSynthComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UHoamatSynthComponent(const FObjectInitializer& ObjectInitializer);

	/** Makes the sound generator for a sample rate; called again when the sound device changes */
	TFunction<TSharedPtr<FHoamatVoice, ESPMode::ThreadSafe>(float)> MakeVoice;

	/** The way from the game to the generator */
	TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe> Link;

	void SetChannels(int32 Channels) { NumChannels = Channels; }

protected:
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;
};
