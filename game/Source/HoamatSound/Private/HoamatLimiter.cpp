#include "HoamatLimiter.h"

void FHoamatLimiter::Init(const FSoundEffectSubmixInitData& InitData)
{
	SampleRate = InitData.SampleRate;
}

void FHoamatLimiter::OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData)
{
	// the number of channels is known only now, and it changes with the output device
	if (!Limiter || Limiter->GetChannels() != InData.NumChannels)
	{
		const FHoamatLimiterSettings Settings;
		Limiter = MakeUnique<HoamatDsp::FLimiter>(Settings.Top, Settings.LookSeconds, Settings.ReleaseSeconds, SampleRate, InData.NumChannels);
	}
	Limiter->Run(InData.AudioBuffer->GetData(), OutData.AudioBuffer->GetData(), InData.NumFrames);
}
