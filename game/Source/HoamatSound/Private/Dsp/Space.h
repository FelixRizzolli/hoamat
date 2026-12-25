#pragma once

#include "DspBasics.h"

namespace HoamatDsp
{
	struct FSpaceInput
	{
		float Distance = 3;          // metres to the listener
		float EchoMetres[2] = {};    // extra way of the echo from the walls left and right
		float EchoGain[2] = {};
		float Inside = 0;            // 1: the listener sits in the closed cabin
		float Muffled = 0;           // 0..1: behind a house or a hill
	};

	/** How closed the cabin is */
	struct FCabin
	{
		float Hz = 700;              // what gets through the body
		float Gain = 0.5f;
		float BoomHz = 75, Boom = 0.6f;
	};

	/**
	 * The way from the source to the ear: travel time (which makes the Doppler effect by itself when the
	 * distance changes), loss of high tones in the air, echo from walls, and the cabin around the
	 * listener. How loud a sound still is at a distance is decided by Unreal's attenuation.
	 */
	class FSpace
	{
	public:
		FSpace(float InRate, const FCabin& InCabin, float MaxDistance = 600)
			: Rate(InRate), Cabin(InCabin)
		{
			Line.Resize(static_cast<size_t>((MaxDistance + 80) / SoundSpeed * Rate));
			Way.Time(0.06f, Rate);
			WaySmooth.Time(0.06f, Rate);
			Inside.Time(0.08f, Rate);
			for (FGlide& Gain : EchoGain) { Gain.Time(0.1f, Rate); }
			for (FGlide& Metres : EchoWay) { Metres.Time(0.4f, Rate); }
			Through[0].Lowpass(Cabin.Hz, 0.7f, Rate);
			Through[1].Lowpass(Cabin.Hz * 1.6f, 0.7f, Rate);
			Boom.Bandpass(Cabin.BoomHz, 1.4f, Rate);
			Wall[0].Lowpass(2600, Rate);
			Wall[1].Lowpass(2600, Rate);
			Air.Lowpass(18000, Rate);
			Air2.Lowpass(18000, Rate);
		}

		void Set(const FSpaceInput& Input)
		{
			const float To = Clamp(Input.Distance, 0, Line.MaxSamples() / Rate * SoundSpeed - 60);
			if (bFirst || std::fabs(To - Way.Target) > 25)
			{
				// a jump, such as a new camera: fade over instead of a squeal
				Old = WaySmooth.Value;
				Fade = bFirst ? 0.f : 1.f;
				Way.Jump(To);
				WaySmooth.Jump(To);
			}
			Way.Target = To;
			for (int32_t i = 0; i < 2; ++i)
			{
				EchoGain[i].Target = Clamp(Input.EchoGain[i], 0, 0.8f);
				EchoWay[i].Target = Clamp(Input.EchoMetres[i], 0, 55);
			}
			Inside.Target = Clamp(Input.Inside, 0, 1);
			if (bFirst) { Inside.Jump(Inside.Target); }
			// rough fit to the loss per metre in summer air; the shadow of a hill takes the high tones too
			const float Hz = 19000 / (1 + To / 45) * Mix(1, 0.06f, Clamp(Input.Muffled, 0, 1));
			Air.Lowpass(std::max(Hz, 250.f), Rate);
			Air2.Lowpass(std::max(Hz * 1.5f, 300.f), Rate);
			bFirst = false;
		}

		float Run(float X)
		{
			Line.Write(X);
			Way.Run();
			WaySmooth.Target = Way.Value;
			const float Metres = WaySmooth.Run();
			float Y = Line.Read(Metres / SoundSpeed * Rate);
			if (Fade > 0)
			{
				Y = Mix(Y, Line.Read(Old / SoundSpeed * Rate), Fade);
				Fade -= 1 / (0.03f * Rate);
			}
			for (int32_t i = 0; i < 2; ++i)
			{
				const float Gain = EchoGain[i].Run();
				const float Extra = EchoWay[i].Run();
				if (Gain > 0.002f) { Y += Gain * Wall[i].Low(Line.Read((Metres + Extra) / SoundSpeed * Rate)); }
			}
			Y = Air2.Low(Air.Low(Y));
			const float In = Inside.Run();
			if (In < 0.001f) { return Y; }
			const float Dull = Cabin.Gain * (Through[1].Run(Through[0].Run(Y)) + Cabin.Boom * Boom.Run(Y));
			return Mix(Y, Dull, In);
		}

	private:
		float Rate;
		FCabin Cabin;
		FDelay Line;
		FGlide Way, WaySmooth, Inside, EchoGain[2], EchoWay[2];
		FOnePole Wall[2], Air, Air2;
		FBiquad Through[2], Boom;
		float Old = 0, Fade = 0;
		bool bFirst = true;
	};
}
