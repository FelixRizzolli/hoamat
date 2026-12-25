#include "HoamatUiSound.h"

#include "Components/AudioComponent.h"
#include "Dom/JsonObject.h"
#include "HoamatSettings.h"
#include "HoamatUiText.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundWaveProcedural.h"

namespace
{
	constexpr int32 SampleRate = 48000;

	struct FHoamatTone
	{
		TArray<uint8> Samples;
		float Seconds = 0;
		float Volume = 1;
	};

	/** Struck wood, stone or metal: tones that die away, each at its own speed, and a short knock of noise at the start */
	FHoamatTone Render(const FJsonObject& Data)
	{
		FHoamatTone Out;
		Data.TryGetNumberField(TEXT("volume"), Out.Volume);
		Data.TryGetNumberField(TEXT("seconds"), Out.Seconds);
		double Attack = 0.001;
		Data.TryGetNumberField(TEXT("attack"), Attack);
		const TArray<TSharedPtr<FJsonValue>>* Tones = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Knock = nullptr;
		Data.TryGetArrayField(TEXT("tones"), Tones);
		Data.TryGetArrayField(TEXT("knock"), Knock);
		const int32 Count = FMath::CeilToInt32(Out.Seconds * SampleRate);
		TArray<double> Wave;
		Wave.SetNumZeroed(Count);
		FRandomStream Random(7);
		double Peak = 1e-6;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double At = double(Index) / SampleRate;
			double Sum = 0;
			for (int32 Tone = 0; Tones && Tone < Tones->Num(); ++Tone)
			{
				const TArray<TSharedPtr<FJsonValue>>& Values = (*Tones)[Tone]->AsArray();
				Sum += Values[1]->AsNumber() * FMath::Sin(2 * UE_DOUBLE_PI * Values[0]->AsNumber() * At) * FMath::Exp(-At / Values[2]->AsNumber());
			}
			if (Knock)
			{
				Sum += (*Knock)[0]->AsNumber() * Random.FRandRange(-1.f, 1.f) * FMath::Exp(-At / (*Knock)[1]->AsNumber());
			}
			// soft at both ends, or it clicks
			Wave[Index] = Sum * FMath::Min(1., At / Attack) * FMath::Min(1., (Out.Seconds - At) / 0.01);
			Peak = FMath::Max(Peak, FMath::Abs(Wave[Index]));
		}
		Out.Samples.SetNumUninitialized(Count * sizeof(int16));
		int16* Sample = reinterpret_cast<int16*>(Out.Samples.GetData());
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Sample[Index] = int16(Wave[Index] / Peak * 32000);
		}
		return Out;
	}
}

void HoamatUi::PlayTone(const UObject* WorldContext, FName Id)
{
	static const TMap<FName, FHoamatTone> Sounds = []
	{
		TMap<FName, FHoamatTone> Out;
		const TSharedPtr<FJsonObject> File = LoadJson(TEXT("UI/sounds.json"));
		for (const auto& Entry : File->Values)
		{
			Out.Add(FName(*Entry.Key), Render(*Entry.Value->AsObject()));
		}
		return Out;
	}();
	const FHoamatTone* Sound = Sounds.Find(Id);
	const UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(WorldContext);
	if (!Sound || !Settings || !FApp::CanEverRenderAudio())
	{
		return;
	}
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>();
	Wave->SetSampleRate(SampleRate);
	Wave->NumChannels = 1;
	Wave->Duration = Sound->Seconds;
	Wave->SoundGroup = SOUNDGROUP_UI;
	Wave->SoundClassObject = Settings->GetSoundClass(TEXT("interface"));
	Wave->QueueAudio(Sound->Samples.GetData(), Sound->Samples.Num());
	// it plays while the game is paused as well
	UGameplayStatics::PlaySound2D(WorldContext, Wave, Sound->Volume);
}
