#pragma once

#include "DspBasics.h"
#include <memory>

namespace HoamatDsp
{
	/** An instrument of the radio music as data */
	struct FInstrumentParams
	{
		float Saw = 0, Pulse = 0, Width = 0.5f, Sine = 0, Noise = 0; // what sounds at the start
		float Harmonics[8] = {};                     // organ pipes and reeds: strength of each partial
		float FmRatio = 1, FmIndex = 0, FmMs = 300;  // bells, electric piano, marimba
		float Pluck = 0, PluckSeconds = 2, PluckBright = 0.5f; // a string
		float Voices = 1, DetuneCents = 8;           // several reeds or strings together
		float SweepTones = 0, SweepMs = 40;          // begins this many semitones higher: drums, brass
		float CutHz = 16000, CutTrack = 0, CutTones = 0, CutMs = 200, CutQ = 0.7f; // lowpass; CutTones: opened by this many semitones at the start
		float HighHz = 0;
		float FormantHz[3] = {}, FormantTo[3] = {}, FormantGain[3] = {}, FormantMs = 200; // a mouth
		float AttackMs = 5, DecayMs = 200, Sustain = 0.7f, ReleaseMs = 80;
		float VibratoHz = 5.2f, VibratoCents = 0, VibratoDelayMs = 250;
		float Tremolo = 0;
		float MistuneCents = 3;                      // nobody plays exactly
		float Drive = 0;
		float Level = 1;
	};

	static const FParam InstrumentParamTable[] = {
		HOAMAT_PARAM(FInstrumentParams, "saw", Saw), HOAMAT_PARAM(FInstrumentParams, "pulse", Pulse), HOAMAT_PARAM(FInstrumentParams, "width", Width),
		HOAMAT_PARAM(FInstrumentParams, "sine", Sine), HOAMAT_PARAM(FInstrumentParams, "noise", Noise), HOAMAT_PARAM(FInstrumentParams, "harmonics", Harmonics),
		HOAMAT_PARAM(FInstrumentParams, "fmRatio", FmRatio), HOAMAT_PARAM(FInstrumentParams, "fmIndex", FmIndex), HOAMAT_PARAM(FInstrumentParams, "fmMs", FmMs),
		HOAMAT_PARAM(FInstrumentParams, "pluck", Pluck), HOAMAT_PARAM(FInstrumentParams, "pluckSeconds", PluckSeconds), HOAMAT_PARAM(FInstrumentParams, "pluckBright", PluckBright),
		HOAMAT_PARAM(FInstrumentParams, "voices", Voices), HOAMAT_PARAM(FInstrumentParams, "detuneCents", DetuneCents),
		HOAMAT_PARAM(FInstrumentParams, "sweepTones", SweepTones), HOAMAT_PARAM(FInstrumentParams, "sweepMs", SweepMs),
		HOAMAT_PARAM(FInstrumentParams, "cutHz", CutHz), HOAMAT_PARAM(FInstrumentParams, "cutTrack", CutTrack), HOAMAT_PARAM(FInstrumentParams, "cutTones", CutTones),
		HOAMAT_PARAM(FInstrumentParams, "cutMs", CutMs), HOAMAT_PARAM(FInstrumentParams, "cutQ", CutQ), HOAMAT_PARAM(FInstrumentParams, "highHz", HighHz),
		HOAMAT_PARAM(FInstrumentParams, "formantHz", FormantHz), HOAMAT_PARAM(FInstrumentParams, "formantTo", FormantTo), HOAMAT_PARAM(FInstrumentParams, "formantGain", FormantGain),
		HOAMAT_PARAM(FInstrumentParams, "formantMs", FormantMs), HOAMAT_PARAM(FInstrumentParams, "attackMs", AttackMs), HOAMAT_PARAM(FInstrumentParams, "decayMs", DecayMs),
		HOAMAT_PARAM(FInstrumentParams, "sustain", Sustain), HOAMAT_PARAM(FInstrumentParams, "releaseMs", ReleaseMs), HOAMAT_PARAM(FInstrumentParams, "vibratoHz", VibratoHz),
		HOAMAT_PARAM(FInstrumentParams, "vibratoCents", VibratoCents), HOAMAT_PARAM(FInstrumentParams, "vibratoDelayMs", VibratoDelayMs), HOAMAT_PARAM(FInstrumentParams, "tremolo", Tremolo),
		HOAMAT_PARAM(FInstrumentParams, "mistuneCents", MistuneCents), HOAMAT_PARAM(FInstrumentParams, "drive", Drive), HOAMAT_PARAM(FInstrumentParams, "level", Level),
	};

	struct FNote
	{
		int32_t Tick = 0, Length = 0;
		uint8_t Pitch = 60, Force = 100, Track = 0; // Pitch as in MIDI
	};

	struct FTrack
	{
		FInstrumentParams Instrument;
		float Gain = 1, Pan = 0.5f, Room = 0.2f;
	};

	/** A piece of music. Notes are sorted by Tick. */
	struct FSong
	{
		static constexpr int32_t TicksPerBeat = 96;
		float Bpm = 120, Level = 1;
		float RoomSeconds = 1.2f;
		float EchoBeats = 0, Echo = 0;
		float Wobble = 0;            // an old tape, in cents
		int32_t Ticks = 0;
		std::vector<FTrack> Tracks;
		std::vector<FNote> Notes;

		float SecondsPerTick() const { return 60 / (Bpm * TicksPerBeat); }
		float Seconds() const { return static_cast<float>(Ticks) * SecondsPerTick() + 1.5f; }
	};

	/** Plays a song */
	class FMusicSynth
	{
	public:
		FMusicSynth(std::shared_ptr<const FSong> InSong, float InRate, float StartSeconds = 0, uint32_t Seed = 1)
			: Song(std::move(InSong)), Rate(InRate), Random(Seed)
		{
			Tick = StartSeconds / Song->SecondsPerTick();
			while (Next < Song->Notes.size() && Song->Notes[Next].Tick < Tick) { ++Next; }
			for (FVoice& Voice : Voices) { Voice.String.Resize(static_cast<size_t>(Rate / 36)); }
			static constexpr float Metres[4] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f };
			for (int32_t i = 0; i < 4; ++i)
			{
				Lines[i].Resize(static_cast<size_t>(0.05f * Rate));
				Length[i] = Metres[i] * Rate;
				Back[i] = std::pow(0.001f, Metres[i] / std::max(Song->RoomSeconds, 0.1f));
				Damp[i].Lowpass(4200, Rate);
			}
			if (Song->Echo > 0) { EchoLine.Resize(static_cast<size_t>(Song->EchoBeats * 60 / Song->Bpm * Rate) + 8); }
			EchoTone.Lowpass(3000, Rate);
		}

		bool IsDone() const { return Tick * Song->SecondsPerTick() > Song->Seconds(); }

		void Run(float& Left, float& Right)
		{
			if ((Clock++ & 15) == 0) { Control(); }
			float Room = 0;
			Left = Right = 0;
			for (int32_t i = 0; i < Used; ++i)
			{
				FVoice& Voice = Voices[static_cast<size_t>(i)];
				if (!Voice.bOn) { continue; }
				const float X = Sound(Voice);
				Left += X * Voice.Left;
				Right += X * Voice.Right;
				Room += X * Voice.Room;
			}
			if (Song->Echo > 0)
			{
				const float Late = EchoTone.Low(EchoLine.Read(Song->EchoBeats * 60 / Song->Bpm * Rate));
				EchoLine.Write(Room + Late * Song->Echo);
				Room += Late * Song->Echo;
				Left += Late * Song->Echo * 0.5f;
				Right += Late * Song->Echo * 0.5f;
			}
			// a small room: four delays that feed each other
			float D[4], Sum = 0;
			for (int32_t i = 0; i < 4; ++i) { D[i] = Damp[i].Low(Lines[i].Read(Length[i])) * Back[i]; Sum += D[i]; }
			for (int32_t i = 0; i < 4; ++i) { Lines[i].Write(Room * 0.5f + D[i] - Sum * 0.5f); }
			Left = SoftClip((Left + D[0] - D[2]) * Song->Level);
			Right = SoftClip((Right + D[1] - D[3]) * Song->Level);
			Tick += 1 / (Song->SecondsPerTick() * Rate);
		}

	private:
		struct FVoice
		{
			bool bOn = false, bHeld = false;
			const FInstrumentParams* P = nullptr;
			float Hz = 440, Force = 1, Left = 0, Right = 0, Room = 0, OffTick = 0;
			float Time = 0, Env = 0, EnvStep = 0, Release = 0;
			int32_t Stage = 0, Count = 1;
			float Phase[3] = {}, Step[3] = {}, Fm = 0, FmStep = 0, FmNow = 0, VibratoPhase = 0;
			FBiquad Cut, Mouth[3];
			FOnePole High, Bright;
			FDelay String;
			float StringLength = 100, StringKeep = 0.99f;
			int32_t ExciteLeft = 0;
			float Tremble = 1;
			bool bCut = false, bMouth = false, bHarmonics = false;
		};

		static float Hertz(float Pitch) { return 440 * std::pow(2.f, (Pitch - 69) / 12); }

		void Control()
		{
			while (Next < Song->Notes.size() && Song->Notes[Next].Tick <= Tick) { Start(Song->Notes[Next++]); }
			WobblePhase += 16 / Rate;
			const float Bend = Song->Wobble > 0 ? Song->Wobble * (std::sin(2 * Pi * 0.7f * WobblePhase) + 0.4f * std::sin(2 * Pi * 4.3f * WobblePhase)) : 0;
			for (int32_t i = 0; i < Used; ++i) { if (Voices[static_cast<size_t>(i)].bOn) { Shape(Voices[static_cast<size_t>(i)], Bend); } }
			while (Used > 0 && !Voices[static_cast<size_t>(Used - 1)].bOn) { --Used; }
		}

		void Start(const FNote& Note)
		{
			int32_t Free = -1, Weak = 0;
			for (int32_t i = 0; i < MaxVoices && Free < 0; ++i)
			{
				if (!Voices[static_cast<size_t>(i)].bOn) { Free = i; }
				else if (Voices[static_cast<size_t>(i)].Env < Voices[static_cast<size_t>(Weak)].Env) { Weak = i; }
			}
			if (Free < 0) { Free = Weak; }
			Used = std::max(Used, Free + 1);
			const FTrack& Track = Song->Tracks[Note.Track];
			const FInstrumentParams& P = Track.Instrument;
			FVoice& V = Voices[static_cast<size_t>(Free)];
			FDelay Keep = std::move(V.String);
			V = FVoice();
			V.String = std::move(Keep);
			V.bOn = V.bHeld = true;
			V.P = &P;
			V.Hz = Hertz(static_cast<float>(Note.Pitch) + P.MistuneCents * 0.01f * Random.Normal() * 0.6f);
			V.Force = std::pow(static_cast<float>(Note.Force) / 127.f, 1.4f);
			const float Gain = Track.Gain * P.Level * V.Force;
			V.Left = Gain * std::cos(Track.Pan * Pi / 2);
			V.Right = Gain * std::sin(Track.Pan * Pi / 2);
			V.Room = Gain * Track.Room;
			V.OffTick = static_cast<float>(Note.Tick + Note.Length);
			V.Count = static_cast<int32_t>(Clamp(P.Voices, 1, 3));
			for (float& Phase : V.Phase) { Phase = Random.Unit(); }
			if (V.Count == 1 && P.SweepTones != 0) { V.Phase[0] = 0; }
			V.bCut = P.CutHz < 15000 || P.CutTones > 0;
			V.bMouth = P.FormantGain[0] > 0;
			for (const float Part : P.Harmonics) { V.bHarmonics = V.bHarmonics || Part > 0; }
			V.High.Lowpass(P.HighHz, Rate);
			if (P.Pluck > 0)
			{
				V.StringKeep = std::pow(0.001f, 1 / (V.Hz * P.PluckSeconds * std::pow(220 / V.Hz, 0.4f)));
				V.ExciteLeft = static_cast<int32_t>(Rate / V.Hz);
				V.Bright.Lowpass(500 + 9000 * P.PluckBright * (0.4f + 0.6f * V.Force), Rate);
				for (int32_t i = 0; i < static_cast<int32_t>(Rate / 36) + 8; ++i) { V.String.Write(0); }
			}
			Shape(V, 0);
		}

		void Shape(FVoice& V, float Bend)
		{
			const FInstrumentParams& P = *V.P;
			const float Ms = V.Time * 1000;
			if (V.bHeld && Tick >= V.OffTick) { V.bHeld = false; V.Stage = 3; }
			const float Block = 16000 / Rate; // ms
			float To = V.Env;
			switch (V.Stage)
			{
			case 0:
				To = V.Env + Block / std::max(P.AttackMs, 1.f);
				if (To >= 1) { To = 1; V.Stage = 1; }
				break;
			case 1:
				To = P.Sustain + (V.Env - P.Sustain) * std::exp(-Block * 3 / std::max(P.DecayMs, 1.f));
				if (P.Sustain <= 0 && To < 0.001f) { To = 0; V.bOn = V.Env > 0.0005f; }
				break;
			default:
				To = V.Env * std::exp(-Block * 4 / std::max(P.ReleaseMs, 1.f));
				if (To < 0.0008f) { To = 0; V.bOn = V.Env > 0.0005f; }
				break;
			}
			V.EnvStep = (To - V.Env) / 16;
			V.VibratoPhase += 16 / Rate * P.VibratoHz;
			const float Vibrato = P.VibratoCents * Step01(Ms, P.VibratoDelayMs, P.VibratoDelayMs * 2 + 1) * std::sin(2 * Pi * V.VibratoPhase);
			const float Sweep = P.SweepTones != 0 ? P.SweepTones * std::exp(-Ms / P.SweepMs) : 0;
			const float Hz = V.Hz * std::pow(2.f, (Vibrato + Bend) / 1200 + Sweep / 12);
			for (int32_t i = 0; i < V.Count; ++i)
			{
				const float Side = V.Count == 1 ? 0.f : static_cast<float>(i) - static_cast<float>(V.Count - 1) / 2;
				V.Step[i] = Hz * std::pow(2.f, Side * P.DetuneCents / 1200) / Rate;
			}
			V.FmStep = Hz * P.FmRatio / Rate;
			V.FmNow = P.FmIndex > 0 ? P.FmIndex * V.Force * std::exp(-Ms / P.FmMs) : 0;
			V.StringLength = Rate / Hz - 1.5f;
			if (V.bCut)
			{
				const float Open = P.CutTones * std::exp(-Ms / P.CutMs) * (0.3f + 0.7f * V.Force);
				V.Cut.Lowpass(P.CutHz * std::pow(V.Hz / 262, P.CutTrack) * std::pow(2.f, Open / 12), P.CutQ, Rate);
			}
			if (V.bMouth)
			{
				const float Part = Step01(Ms, 0, P.FormantMs);
				for (int32_t i = 0; i < 3; ++i) { V.Mouth[i].Bandpass(Mix(P.FormantHz[i], P.FormantTo[i] > 0 ? P.FormantTo[i] : P.FormantHz[i], Part), 7, Rate); }
			}
			V.Tremble = P.Tremolo > 0 ? 1 - P.Tremolo * (0.5f + 0.5f * std::sin(2 * Pi * V.VibratoPhase)) : 1;
			V.Time += 16 / Rate;
		}

		/** Takes the edge off a jump, so that high notes do not sound broken */
		static float Edge(float Phase, float Step)
		{
			if (Phase < Step) { const float T = Phase / Step; return T + T - T * T - 1; }
			if (Phase > 1 - Step) { const float T = (Phase - 1) / Step; return T * T + T + T + 1; }
			return 0;
		}

		float Sound(FVoice& V)
		{
			const FInstrumentParams& P = *V.P;
			float X = 0;
			float Push = 0;
			if (V.FmNow > 0.001f)
			{
				V.Fm += V.FmStep;
				V.Fm -= std::floor(V.Fm);
				Push = V.FmNow * std::sin(2 * Pi * V.Fm) / (2 * Pi);
			}
			for (int32_t i = 0; i < V.Count; ++i)
			{
				float& Phase = V.Phase[i];
				Phase += V.Step[i];
				if (Phase >= 1) { Phase -= 1; }
				if (P.Saw > 0) { X += P.Saw * (2 * Phase - 1 - Edge(Phase, V.Step[i])); }
				if (P.Pulse > 0)
				{
					float Other = Phase + 1 - P.Width;
					if (Other >= 1) { Other -= 1; }
					X += P.Pulse * ((Phase < P.Width ? 1.f : -1.f) + Edge(Phase, V.Step[i]) - Edge(Other, V.Step[i]));
				}
				if (P.Sine > 0) { X += P.Sine * std::sin(2 * Pi * (Phase + Push)); }
				if (V.bHarmonics)
				{
					// partials by the rule sin(n+1) = 2 cos * sin(n) - sin(n-1)
					const float C = 2 * std::cos(2 * Pi * Phase);
					float A = 0, B = std::sin(2 * Pi * Phase);
					for (int32_t n = 0; n < 8 && static_cast<float>(n + 1) * V.Step[i] < 0.45f; ++n)
					{
						X += P.Harmonics[n] * B;
						const float Following = C * B - A;
						A = B;
						B = Following;
					}
				}
			}
			if (P.Noise > 0) { X += P.Noise * Random.Noise(); }
			if (P.Pluck > 0)
			{
				float In = 0;
				if (V.ExciteLeft > 0) { --V.ExciteLeft; In = Random.Noise(); }
				const float Old = V.String.Read(V.StringLength);
				const float Y = V.Bright.Low(In * 1.4f) + V.StringKeep * (0.5f * Old + 0.5f * V.String.Read(V.StringLength + 1));
				V.String.Write(Y);
				X += P.Pluck * Y * 1.5f;
			}
			if (V.bMouth)
			{
				const float In = X;
				X = 0.05f * In;
				for (int32_t i = 0; i < 3; ++i) { X += P.FormantGain[i] * V.Mouth[i].Run(In); }
			}
			if (V.bCut) { X = V.Cut.Run(X); }
			if (P.HighHz > 0) { X = V.High.High(X); }
			if (P.Drive > 0) { X = std::tanh(X * (1 + P.Drive)) / (1 + 0.35f * P.Drive); }
			V.Env += V.EnvStep;
			return X * std::max(V.Env, 0.f) * V.Tremble;
		}

		static constexpr int32_t MaxVoices = 40;
		std::shared_ptr<const FSong> Song;
		float Rate;
		FRandom Random;
		double Tick = 0; // a float would lose steps in a long piece
		size_t Next = 0;
		uint32_t Clock = 0;
		int32_t Used = 0;
		float WobblePhase = 0;
		FVoice Voices[MaxVoices];
		FDelay Lines[4], EchoLine;
		float Length[4] = {}, Back[4] = {};
		FOnePole Damp[4], EchoTone;
	};

	/** What the loudspeakers and the reception make of it */
	struct FSpeakerParams
	{
		float LowHz = 110, HighHz = 9000; // small old ones: 250 and 4500
		float BoxHz = 190, Box = 0.35f;
		float Drive = 0.4f;
	};

	class FSpeaker
	{
	public:
		FSpeaker(const FSpeakerParams& P, float InRate, uint32_t Seed) : Rate(InRate), Random(Seed), Drive(1 + P.Drive), Box(P.Box)
		{
			Low.Highpass(P.LowHz, 0.8f, Rate);
			High.Lowpass(P.HighHz, 0.7f, Rate);
			Body.Bandpass(P.BoxHz, 1.5f, Rate);
			Hiss.Bandpass(3200, 0.5f, Rate);
			Station.Time(0.06f, Rate);
			Station.Jump(0);
		}

		/** 1: clear, 0: only noise, as in a tunnel or between two stations */
		void SetReception(float To) { Station.Target = Clamp(To, 0, 1); }

		float Run(float X)
		{
			const float Clear = Station.Run();
			// FM: the station stays clear for long, then the noise comes quickly
			const float Lost = (1 - Clear) * (1 - Clear);
			float Y = X * std::sqrt(Clear) + (Lost * 0.16f + 0.0012f) * Hiss.Run(Random.Noise()) * (1 + 0.5f * Crackle());
			Y = High.Run(Low.Run(Y));
			Y += Box * Body.Run(Y);
			return std::tanh(Y * Drive) / Drive;
		}

	private:
		float Crackle()
		{
			if (Random.Unit() < 12 / Rate) { Pop = Random.Between(1, 4); }
			Pop *= 0.997f;
			return Pop;
		}

		float Rate;
		FRandom Random;
		float Drive, Box, Pop = 0;
		FBiquad Low, High, Body, Hiss;
		FGlide Station;
	};
}
