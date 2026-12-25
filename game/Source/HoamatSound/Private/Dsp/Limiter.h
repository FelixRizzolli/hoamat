#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace HoamatDsp
{
	/** Keeps the sum of all sounds below Top. Looks ahead, so that not even the first sample of a crash is cut off. */
	class FLimiter
	{
	public:
		FLimiter(float InTop, float LookSeconds, float ReleaseSeconds, float Rate, int InChannels)
			: Top(InTop), Release(1 - std::exp(-1 / (ReleaseSeconds * Rate))), Channels(InChannels), Num(std::max<size_t>(static_cast<size_t>(LookSeconds * Rate), 1))
			, Delay((Num - 1) * static_cast<size_t>(InChannels)), Gains(Num, 1.f), MinValue(Num + 1), MinAt(Num + 1), Sum(static_cast<double>(Num))
		{
		}

		int GetChannels() const { return Channels; }

		/** In and Out may be the same */
		void Run(const float* In, float* Out, int Frames)
		{
			for (int i = 0; i < Frames; ++i, ++Now)
			{
				float Peak = 0;
				for (int c = 0; c < Channels; ++c) { Peak = std::max(Peak, std::fabs(In[i * Channels + c])); }
				// smallest gain of the last Num frames
				const float Wanted = Peak > Top ? Top / Peak : 1.f;
				while (Last != First && MinValue[Before(Last)] >= Wanted) { Last = Before(Last); }
				MinValue[Last] = Wanted;
				MinAt[Last] = Now;
				Last = After(Last);
				if (MinAt[First] + Num <= Now) { First = After(First); }
				Level = std::min(MinValue[First], Level + (1 - Level) * Release);
				// their mean goes down evenly and is at the wanted gain when the peak comes out of the delay
				Sum += static_cast<double>(Level) - Gains[GainAt];
				Gains[GainAt] = Level;
				GainAt = GainAt + 1 == Num ? 0 : GainAt + 1;
				const float Gain = static_cast<float>(Sum / static_cast<double>(Num));
				for (int c = 0; c < Channels; ++c)
				{
					float X = In[i * Channels + c];
					if (!Delay.empty()) { std::swap(X, Delay[DelayAt]); DelayAt = DelayAt + 1 == Delay.size() ? 0 : DelayAt + 1; }
					Out[i * Channels + c] = X * Gain;
				}
			}
		}

	private:
		size_t Before(size_t i) const { return i == 0 ? Num : i - 1; }
		size_t After(size_t i) const { return i == Num ? 0 : i + 1; }

		float Top, Release, Level = 1;
		int Channels;
		size_t Num;
		std::vector<float> Delay, Gains, MinValue;
		std::vector<size_t> MinAt;
		double Sum;
		size_t Now = 0, First = 0, Last = 0, GainAt = 0, DelayAt = 0;
	};
}
