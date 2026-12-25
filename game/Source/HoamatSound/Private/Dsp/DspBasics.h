#pragma once

// Small building blocks for sound synthesis. Only the C++ standard library, so that the same code
// runs in the game and in the offline tools.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace HoamatDsp
{
	constexpr float Pi = 3.14159265f;
	constexpr float SoundSpeed = 343.f;

	inline float Clamp(float X, float Low, float High) { return X < Low ? Low : (X > High ? High : X); }
	inline float Mix(float A, float B, float Part) { return A + (B - A) * Part; }
	inline float FromDb(float Db) { return std::pow(10.f, Db / 20.f); }
	inline float Step01(float X, float From, float To) { const float T = Clamp((X - From) / (To - From), 0.f, 1.f); return T * T * (3 - 2 * T); }

	/** Factor per sample of a decay to 1/e in this time */
	inline float Decay(float Seconds, float Rate) { return std::exp(-1.f / std::max(Seconds * Rate, 0.05f)); }

	/** Soft limit: straight up to 0.5, never above 1 */
	inline float SoftClip(float X)
	{
		const float A = std::fabs(X);
		if (A <= 0.5f) { return X; }
		const float Y = 0.5f + 0.5f * std::tanh((A - 0.5f) * 2.f);
		return X < 0 ? -Y : Y;
	}

	class FRandom
	{
	public:
		explicit FRandom(uint32_t Seed = 1) : State(Seed * 2654435761u + 0x9E3779B9u) { if (State == 0) { State = 1; } }
		uint32_t Next() { State ^= State << 13; State ^= State >> 17; State ^= State << 5; return State; }
		/** 0..1 */
		float Unit() { return static_cast<float>(Next() >> 8) * (1.f / 16777216.f); }
		/** -1..1 */
		float Noise() { return Unit() * 2.f - 1.f; }
		/** Roughly normal, standard deviation 1 */
		float Normal() { return (Unit() + Unit() + Unit() + Unit() - 2.f) * 1.732f; }
		float Between(float A, float B) { return A + (B - A) * Unit(); }
		/** Even on a logarithmic scale, for frequencies */
		float BetweenLog(float A, float B) { return A * std::pow(std::max(B, 1.f) / std::max(A, 1.f), Unit()); }

	private:
		uint32_t State;
	};

	struct FOnePole
	{
		float Y = 0;
		float K = 1;
		void Lowpass(float Hz, float Rate) { K = 1.f - std::exp(-2.f * Pi * Clamp(Hz, 0.01f, Rate * 0.45f) / Rate); }
		float Low(float X) { Y += K * (X - Y) + 1e-20f; return Y; }
		float High(float X) { return X - Low(X); }
	};

	struct FBiquad
	{
		float B0 = 1, B1 = 0, B2 = 0, A1 = 0, A2 = 0, Z1 = 0, Z2 = 0;

		float Run(float X)
		{
			const float Y = B0 * X + Z1;
			Z1 = B1 * X - A1 * Y + Z2 + 1e-20f;
			Z2 = B2 * X - A2 * Y;
			return Y;
		}
		void Lowpass(float Hz, float Q, float Rate)
		{
			float C, Alpha;
			Prepare(Hz, Q, Rate, C, Alpha);
			Set((1 - C) / 2, 1 - C, (1 - C) / 2, 1 + Alpha, -2 * C, 1 - Alpha);
		}
		void Highpass(float Hz, float Q, float Rate)
		{
			float C, Alpha;
			Prepare(Hz, Q, Rate, C, Alpha);
			Set((1 + C) / 2, -1 - C, (1 + C) / 2, 1 + Alpha, -2 * C, 1 - Alpha);
		}
		/** Gain 1 at the centre */
		void Bandpass(float Hz, float Q, float Rate)
		{
			float C, Alpha;
			Prepare(Hz, Q, Rate, C, Alpha);
			Set(Alpha, 0, -Alpha, 1 + Alpha, -2 * C, 1 - Alpha);
		}

	private:
		static void Prepare(float Hz, float Q, float Rate, float& C, float& Alpha)
		{
			const float W = 2 * Pi * Clamp(Hz, 5.f, Rate * 0.45f) / Rate;
			C = std::cos(W);
			Alpha = std::sin(W) / (2 * std::max(Q, 0.05f));
		}
		void Set(float InB0, float InB1, float InB2, float InA0, float InA1, float InA2)
		{
			B0 = InB0 / InA0; B1 = InB1 / InA0; B2 = InB2 / InA0; A1 = InA1 / InA0; A2 = InA2 / InA0;
		}
	};

	/** A sine that rings and dies away, such as one mode of a bell or a piece of sheet metal */
	struct FRing
	{
		float A1 = 0, A2 = 0, Gain = 0, Y1 = 0, Y2 = 0;
		void Tune(float Hz, float Seconds, float Rate)
		{
			const float W = 2 * Pi * Clamp(Hz, 5.f, Rate * 0.45f) / Rate;
			const float R = Decay(Seconds, Rate);
			A1 = 2 * R * std::cos(W);
			A2 = -R * R;
			Gain = std::sin(W);
		}
		/** One unit of input starts a sine of height 1 */
		float Run(float X)
		{
			const float Y = Gain * X + A1 * Y1 + A2 * Y2 + 1e-20f;
			Y2 = Y1;
			Y1 = Y;
			return Y;
		}
	};

	/** Rises and falls exponentially after each hit; hits add up. Starts at 0, so it never clicks. */
	struct FPulse
	{
		float Slow = 0, Fast = 0, KSlow = 0, KFast = 0, Height = 1;
		void Shape(float RiseSeconds, float FallSeconds, float Rate)
		{
			const float Fall = std::max(FallSeconds, RiseSeconds * 1.2f);
			KSlow = Decay(Fall, Rate);
			KFast = Decay(RiseSeconds, Rate);
			// top of the curve, to make it 1
			const float T = std::log(Fall / RiseSeconds) / (1 / RiseSeconds - 1 / Fall);
			Height = 1 / std::max(std::exp(-T / Fall) - std::exp(-T / RiseSeconds), 0.05f);
		}
		void Hit(float Strength) { Slow += Strength * Height; Fast += Strength * Height; }
		float Run() { Slow = Slow * KSlow + 1e-20f; Fast = Fast * KFast + 1e-20f; return Slow - Fast; }
	};

	class FDelay
	{
	public:
		void Resize(size_t Samples)
		{
			size_t Size = 16;
			while (Size < Samples + 4) { Size *= 2; }
			Buffer.assign(Size, 0.f);
			Mask = Size - 1;
			At = 0;
		}
		void Write(float X) { At = (At + 1) & Mask; Buffer[At] = X; }
		float MaxSamples() const { return static_cast<float>(Buffer.size()) - 4.f; }
		/** 0 is the newest sample */
		float Read(float Samples) const
		{
			const float D = Clamp(Samples, 0.f, MaxSamples());
			const size_t Whole = static_cast<size_t>(D);
			const float Part = D - static_cast<float>(Whole);
			const float A = Buffer[(At - Whole) & Mask];
			const float B = Buffer[(At - Whole - 1) & Mask];
			return A + (B - A) * Part;
		}

	private:
		std::vector<float> Buffer;
		size_t Mask = 0;
		size_t At = 0;
	};

	/** Glides to its target */
	struct FGlide
	{
		float Value = 0, Target = 0, K = 1;
		void Time(float Seconds, float Rate) { K = 1 - Decay(Seconds, Rate); }
		void Jump(float To) { Value = Target = To; }
		float Run() { Value += K * (Target - Value); return Value; }
	};

	// Parameters by name, so that the game and the tools read the same JSON files.
	struct FParam
	{
		const char* Name;
		size_t Offset;
		int32_t Max;
	};

	/** Copies numbers into a struct made of floats. Lists shorter than the field are padded with 0. */
	template <typename ParamsType, size_t Num>
	bool SetParam(ParamsType& Params, const FParam (&Table)[Num], const char* Name, const float* Values, int32_t Count)
	{
		for (const FParam& Param : Table)
		{
			if (std::strcmp(Param.Name, Name) == 0)
			{
				float* const Field = reinterpret_cast<float*>(reinterpret_cast<char*>(&Params) + Param.Offset);
				for (int32_t i = 0; i < Param.Max; ++i) { Field[i] = i < Count ? Values[i] : 0.f; }
				return Count <= Param.Max;
			}
		}
		return false;
	}
}

#define HOAMAT_PARAM(Struct, Name, Field) { Name, offsetof(Struct, Field), static_cast<int32_t>(sizeof(Struct::Field) / sizeof(float)) }
