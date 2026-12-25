#include "HoamatFireCore.h"

namespace
{
	/** Seconds between two rounds of the heat */
	constexpr float Round = 0.5f;
	/** So many spots warm the others in one frame */
	constexpr int32 PerTick = 6;
	/** Side of a square of grass, metres */
	constexpr double Side = 3;
	/** Heat goes so far, metres between the edges */
	constexpr float Reach = 6;
	/** Heat per second that a full flame gives to what touches it */
	constexpr float Give = 0.05f;
	/** Heat per second that is lost again */
	constexpr float Lose = 0.01f;
	/** Water that a thing remembers, as heat below zero */
	constexpr float Wettest = -2;

	float EaseOf(const FBreakKind& Kind)
	{
		return Kind.Material == TEXT("Wood") ? 1.6f : Kind.Material == TEXT("Crates") ? 1.2f : 1.4f;
	}

	double Flat(const FVector& A, const FVector& B)
	{
		return FMath::Sqrt((A.X - B.X) * (A.X - B.X) + (A.Y - B.Y) * (A.Y - B.Y));
	}

	/** Metres from a place to the edge of a spot */
	double Gap(const FVector& At, const FFireSpot& Spot)
	{
		const double A = FMath::DegreesToRadians(double(Spot.Yaw)), X = At.X - Spot.At.X, Y = At.Y - Spot.At.Y;
		const double Along = FMath::Max(0.0, FMath::Abs(X * FMath::Cos(A) + Y * FMath::Sin(A)) - Spot.Size.X / 2);
		const double Through = FMath::Max(0.0, FMath::Abs(Y * FMath::Cos(A) - X * FMath::Sin(A)) - Spot.Size.Y / 2);
		return FMath::Sqrt(Along * Along + Through * Through);
	}

	/** What is not near a fire any more gets cold, and what is wet dries */
	template <typename TKeyed>
	void Settle(TKeyed& Map, float Change)
	{
		for (auto It = Map.CreateIterator(); It; ++It)
		{
			float& Value = It->Value;
			Value = Value > 0 ? FMath::Max(0.f, Value - Change) : FMath::Min(0.f, Value + Change);
			if (Value == 0)
			{
				It.RemoveCurrent();
			}
		}
	}
}

void FFireCore::Init(FBreakCore& InThings, const FBreakData& InData, const FFireLimits& InLimits)
{
	Things = &InThings;
	Data = &InData;
	Limits = InLimits;
	Reset();
}

void FFireCore::Reset()
{
	Spots.Reset();
	Blazes.Reset();
	Heat.Reset();
	GrassHeat.Reset();
	Burning.Reset();
	Black.Reset();
	News.Reset();
	Since = 0;
}

float FFireCore::BurnSeconds(const FBreakKind& Kind)
{
	const bool bBurns = Kind.Material == TEXT("Wood") || Kind.Material == TEXT("Vines") || Kind.Material == TEXT("Crates");
	return !bBurns || Kind.bProtected ? 0 : FMath::Clamp(25 + 9 * FMath::Sqrt(Kind.Mass), 30.f, 240.f);
}

FIntPoint FFireCore::SquareOf(const FVector& At)
{
	return FIntPoint(int32(FMath::FloorToDouble(At.X / Side)), int32(FMath::FloorToDouble(At.Y / Side)));
}

FFireBlaze* FFireCore::Find(int32 Id)
{
	for (FFireBlaze& One : Blazes)
	{
		if (One.Id == Id)
		{
			return &One;
		}
	}
	return nullptr;
}

const FFireBlaze* FFireCore::FindBlaze(int32 Id) const
{
	return const_cast<FFireCore*>(this)->Find(Id);
}

void FFireCore::Say(EFireNews What, const FFireSpot& Spot)
{
	FFireNews& One = News.AddDefaulted_GetRef();
	One.What = What;
	One.Fire = Spot.Fire;
	One.Thing = Spot.Thing;
	One.At = Spot.At;
	const FFireBlaze* Blaze = Find(Spot.Fire);
	One.bPlayer = Blaze && Blaze->bPlayer;
}

bool FFireCore::Add(int32 Fire, int32 Thing, const FVector& At)
{
	const FFireBlaze* Blaze = Find(Fire);
	if (!Blaze || Spots.Num() >= Limits.Most || Flat(Blaze->At, At) > Limits.Range || Blaze->Age > Limits.Seconds)
	{
		return false;
	}
	FFireSpot Spot;
	Spot.Fire = Fire;
	Spot.Thing = Thing;
	Spot.At = At;
	if (Thing == INDEX_NONE)
	{
		Spot.Size = FVector(Side, Side, 0.3);
		Spot.Whole = 14;
	}
	else
	{
		const FBreakThing& One = Things->Get(Thing);
		const FBreakKind& Kind = Things->KindOf(Thing);
		Spot.Whole = BurnSeconds(Kind);
		if (One.bProtected || One.bBurnt || Spot.Whole <= 0 || Burning.Contains(One.Id))
		{
			return false;
		}
		Spot.Id = One.Id;
		Spot.Yaw = One.Yaw;
		Spot.Size = FVector(Kind.Size.X * One.Stretch, Kind.Size.Y, One.Stage == 2 ? FMath::Min(Kind.Size.Z, 0.5) : Kind.Size.Z);
		Burning.Add(One.Id);
	}
	Spot.Left = Spot.Whole;
	Spots.Add(Spot);
	Say(EFireNews::Smoke, Spot);
	return true;
}

bool FFireCore::AddGrass(int32 Fire, const FVector& At)
{
	const FIntPoint Square = SquareOf(At);
	if (Black.Contains(Square))
	{
		return false;
	}
	for (const FBreakSafePlace& Safe : Data->Safe)
	{
		if (Flat(Safe.At, At) < Safe.Radius + Side)
		{
			return false;
		}
	}
	if (!Add(Fire, INDEX_NONE, FVector((Square.X + 0.5) * Side, (Square.Y + 0.5) * Side, At.Z)))
	{
		return false;
	}
	Black.Add(Square);
	return true;
}

int32 FFireCore::Ignite(const FVector& At, float Strength, const FFireWeather& Weather, bool bPlayer)
{
	const float Dry = Strength * Weather.Ignition;
	if (Dry <= 0.05f)
	{
		return 0;
	}
	// beside a fire that burns already it is the same fire
	int32 Fire = 0;
	for (const FFireBlaze& One : Blazes)
	{
		Fire = Flat(One.At, At) < 15 && One.Age < Limits.Seconds ? One.Id : Fire;
	}
	const bool bNew = Fire == 0;
	if (bNew)
	{
		FFireBlaze Blaze;
		Blaze.Id = LastFire + 1;
		Blaze.At = At;
		Blaze.bPlayer = bPlayer;
		Fire = Blaze.Id;
		Blazes.Add(Blaze);
	}
	TArray<int32> Near;
	Things->Near(At, 0.5f + 1.5f * Strength, Near);
	bool bTook = false;
	for (const int32 Thing : Near)
	{
		const FBreakThing& One = Things->Get(Thing);
		const FBreakKind& Kind = Things->KindOf(Thing);
		if (BurnSeconds(Kind) <= 0 || One.bProtected || One.bBurnt || At.Z > One.At.Z + Kind.Size.Z + 1 || At.Z < One.At.Z - 2)
		{
			continue;
		}
		// a match has to be tried more than once
		float& Now = Heat.FindOrAdd(One.Id);
		Now += Dry * 2;
		bTook |= Now >= EaseOf(Kind) && Add(Fire, Thing, One.At);
	}
	if (Grass && Dry * Grass(At) > 0.15f)
	{
		bTook |= AddGrass(Fire, At);
	}
	if (!bTook)
	{
		if (bNew)
		{
			Blazes.RemoveAt(Blazes.Num() - 1);
		}
		return 0;
	}
	if (bNew)
	{
		LastFire = Fire;
		FFireNews& One = News.AddDefaulted_GetRef();
		One.What = EFireNews::Began;
		One.Fire = Fire;
		One.At = At;
		One.bPlayer = bPlayer;
	}
	return Fire;
}

void FFireCore::Warm(const FFireSpot& From, float Seconds, const FFireWeather& Weather)
{
	const double Wind = FMath::Sqrt(Weather.Wind.X * Weather.Wind.X + Weather.Wind.Y * Weather.Wind.Y);
	const auto Share = [&](const FVector& To, double Metres)
	{
		const double Way = Flat(To, From.At);
		// with the wind up to four times as much, against it nearly nothing
		const double With = Way > 0.1 && Wind > 0.1 ? ((To.X - From.At.X) * Weather.Wind.X + (To.Y - From.At.Y) * Weather.Wind.Y) / Way : 0;
		return float(Give * From.Power * Seconds * Weather.Ignition * FMath::Clamp(1 + 0.3 * With, 0.1, 4.0) / (1 + Metres * Metres));
	};
	const bool bGrass = From.Thing == INDEX_NONE;
	TArray<int32> Near;
	Things->Near(From.At, Reach + float(From.Size.X) / 2, Near);
	for (const int32 Thing : Near)
	{
		const FBreakThing& One = Things->Get(Thing);
		const FBreakKind& Kind = Things->KindOf(Thing);
		if (One.bProtected || One.bBurnt || Burning.Contains(One.Id) || BurnSeconds(Kind) <= 0)
		{
			continue;
		}
		// the ends of the other one count too: neighbours in a row touch each other
		const double A = FMath::DegreesToRadians(double(One.Yaw));
		const FVector Half = FVector(FMath::Cos(A), FMath::Sin(A), 0) * (Kind.Size.X * One.Stretch / 2);
		const double Metres = FMath::Min(Gap(One.At, From), FMath::Min(Gap(One.At + Half, From), Gap(One.At - Half, From)));
		const double Up = FMath::Max(0.0, FMath::Max(One.At.Z - From.At.Z - From.Size.Z - 2, From.At.Z - One.At.Z - Kind.Size.Z));
		if (Metres > Reach || Up > 4)
		{
			continue;
		}
		float& Now = Heat.FindOrAdd(One.Id);
		// grass burns too short to give much
		Now += Share(One.At, Metres + Up) * (bGrass ? 2.f : 1.f);
		if (Now >= EaseOf(Kind))
		{
			Add(From.Fire, Thing, One.At);
		}
	}
	if (!Grass)
	{
		return;
	}
	const FIntPoint Middle = SquareOf(From.At);
	const int32 Wide = bGrass ? 1 : 2;
	for (int32 X = -Wide; X <= Wide; ++X)
	{
		for (int32 Y = -Wide; Y <= Wide; ++Y)
		{
			const FIntPoint Square(Middle.X + X, Middle.Y + Y);
			const FVector To((Square.X + 0.5) * Side, (Square.Y + 0.5) * Side, From.At.Z);
			const double Metres = FMath::Max(0.0, Gap(To, From) - Side / 2);
			if (Black.Contains(Square) || Metres > 2)
			{
				continue;
			}
			const float Dry = Grass(To);
			if (Dry <= 0.05f)
			{
				continue;
			}
			float& Now = GrassHeat.FindOrAdd(Square);
			Now += Share(To, Metres) * Dry;
			if (Now >= 0.5f)
			{
				AddGrass(From.Fire, To);
			}
		}
	}
}

void FFireCore::Tick(float Seconds, const FFireWeather& Weather)
{
	if (Spots.Num() == 0 && Heat.Num() == 0 && GrassHeat.Num() == 0)
	{
		return;
	}
	for (FFireBlaze& One : Blazes)
	{
		One.Age += Seconds;
		One.Num = 0;
		One.Power = 0;
	}
	const float Rain = FMath::Exp(-Weather.Damping * Seconds);
	bool bFell = false;
	for (int32 i = Spots.Num() - 1; i >= 0; --i)
	{
		FFireSpot& Spot = Spots[i];
		Spot.Age += Seconds;
		const FFireBlaze* Blaze = Find(Spot.Fire);
		const bool bGone = Spot.Thing != INDEX_NONE && (!Things->IsLive(Spot.Thing) || Things->Get(Spot.Thing).Id != Spot.Id);
		const bool bOld = Blaze && Blaze->Age > Limits.Seconds;
		// put out by water since the last time
		const bool bWet = Spot.Power < 0.02f;
		if (Spot.bFlames)
		{
			// up in some ten seconds, down when there is little left
			const float Goal = bOld ? 0 : FMath::Clamp(Spot.Left / (0.3f * Spot.Whole), 0.12f, 1.f);
			Spot.Power += (Goal - Spot.Power) * (1 - FMath::Exp(-Seconds * (Spot.Thing == INDEX_NONE ? 0.5f : 0.2f)));
			Spot.Left -= Seconds * (0.3f + 0.7f * Spot.Power);
		}
		else
		{
			Spot.Power = FMath::Min(0.15f, Spot.Power + 0.03f * Seconds);
			if (Spot.Age >= Limits.Warning && Spot.Power > 0.08f && !bGone && !bOld)
			{
				Spot.bFlames = true;
				Say(EFireNews::Flames, Spot);
			}
		}
		Spot.Power *= Rain;
		if (bGone || bWet || Spot.Left <= 0 || Spot.Power < 0.02f || (bOld && !Spot.bFlames))
		{
			// half burnt is burnt
			const bool bBurnt = Spot.Left < 0.5f * Spot.Whole;
			if (!bGone && bBurnt && Spot.Thing != INDEX_NONE)
			{
				// one after the other, else a whole row falls in the same frame
				if (bFell)
				{
					Spot.Left = 0;
					continue;
				}
				bFell = true;
			}
			if (!bGone)
			{
				Say(bBurnt ? EFireNews::Burnt : EFireNews::Saved, Spot);
				if (bBurnt && Spot.Thing != INDEX_NONE)
				{
					Things->Burn(Spot.Thing, Blaze && Blaze->bPlayer);
				}
			}
			Burning.Remove(Spot.Id);
			if (Spot.Id != 0)
			{
				Heat.Add(Spot.Id, bWet ? Wettest : 0.f);
			}
			Spots.RemoveAt(i);
		}
	}
	const int32 Num = Spots.Num();
	for (int32 i = 0; i < Num; ++i)
	{
		Spots[i].Due += Spots[i].bFlames ? Seconds : 0;
	}
	// new spots come to the end of the list while this goes on
	for (int32 n = 0, Did = 0; n < Num && Did < PerTick; ++n)
	{
		Turn = Turn + 1 < Num ? Turn + 1 : 0;
		if (Spots[Turn].Due >= Round)
		{
			const FFireSpot Spot = Spots[Turn];
			Spots[Turn].Due = 0;
			Did += 1;
			Warm(Spot, Spot.Due, Weather);
		}
	}
	Since += Seconds;
	if (Since >= Round)
	{
		const float Passed = Since;
		Since = 0;
		Settle(Heat, Lose * Passed);
		Settle(GrassHeat, Lose * Passed);
	}
	for (const FFireSpot& Spot : Spots)
	{
		if (FFireBlaze* Blaze = Find(Spot.Fire))
		{
			Blaze->Num += 1;
			Blaze->Power += Spot.Power;
		}
	}
	for (int32 i = Blazes.Num() - 1; i >= 0; --i)
	{
		if (Blazes[i].Num == 0)
		{
			FFireNews& One = News.AddDefaulted_GetRef();
			One.What = EFireNews::Out;
			One.Fire = Blazes[i].Id;
			One.At = Blazes[i].At;
			One.bPlayer = Blazes[i].bPlayer;
			Blazes.RemoveAt(i);
		}
	}
	if (Blazes.Num() == 0)
	{
		// the meadow can burn again another day
		Black.Reset();
	}
}

void FFireCore::Water(const FVector& At, float Radius, float Litres)
{
	int32 Hit = 0;
	for (const FFireSpot& Spot : Spots)
	{
		Hit += Gap(At, Spot) <= Radius ? 1 : 0;
	}
	for (FFireSpot& Spot : Spots)
	{
		if (Gap(At, Spot) <= Radius)
		{
			// a burning section of fence needs some 15 litres, a shed about 45
			const float Needs = 6 + (Spot.Thing == INDEX_NONE ? 0 : 2.f * FMath::Sqrt(Things->IsLive(Spot.Thing) ? Things->KindOf(Spot.Thing).Mass : 1.f));
			Spot.Power = FMath::Max(0.f, Spot.Power - Litres / float(Hit) / Needs);
		}
	}
	TArray<int32> Near;
	Things->Near(At, Radius, Near);
	for (const int32 Thing : Near)
	{
		const FBreakThing& One = Things->Get(Thing);
		if (!Burning.Contains(One.Id) && BurnSeconds(Things->KindOf(Thing)) > 0)
		{
			float& Now = Heat.FindOrAdd(One.Id);
			Now = FMath::Max(Wettest, Now - 0.1f * Litres);
		}
	}
	if (!Grass)
	{
		return;
	}
	const FIntPoint Middle = SquareOf(At);
	const int32 Wide = FMath::Min(4, FMath::CeilToInt32(Radius / Side));
	for (int32 X = -Wide; X <= Wide; ++X)
	{
		for (int32 Y = -Wide; Y <= Wide; ++Y)
		{
			float& Now = GrassHeat.FindOrAdd(FIntPoint(Middle.X + X, Middle.Y + Y));
			Now = FMath::Max(Wettest, Now - 0.1f * Litres);
		}
	}
}

float FFireCore::HeatAt(const FVector& At) const
{
	float Sum = 0;
	for (const FFireSpot& Spot : Spots)
	{
		const double Metres = Gap(At, Spot);
		if (Spot.bFlames && Metres < 12 && At.Z > Spot.At.Z - 2 && At.Z < Spot.At.Z + Spot.Size.Z + 5)
		{
			Sum += Spot.Power * (Spot.Thing == INDEX_NONE ? 0.4f : 1.f) / float(1 + Metres * Metres);
		}
	}
	return Sum;
}

FString FFireCore::Save() const
{
	FString Out = FString::Printf(TEXT("1;%d"), LastFire);
	for (const FFireBlaze& One : Blazes)
	{
		Out += FString::Printf(TEXT(";B,%d,%.2f,%.2f,%.2f,%.1f,%d"), One.Id, One.At.X, One.At.Y, One.At.Z, One.Age, One.bPlayer ? 1 : 0);
	}
	for (const FFireSpot& One : Spots)
	{
		Out += FString::Printf(TEXT(";S,%d,%lld,%.2f,%.2f,%.2f,%.3f,%.1f,%.1f,%d"), One.Fire, One.Id, One.At.X, One.At.Y, One.At.Z, One.Power, One.Left, One.Age, One.bFlames ? 1 : 0);
	}
	return Out;
}

void FFireCore::Load(const FString& Text)
{
	Reset();
	TArray<FString> Parts;
	Text.ParseIntoArray(Parts, TEXT(";"));
	if (Parts.Num() < 2 || Parts[0] != TEXT("1"))
	{
		return;
	}
	LastFire = FCString::Atoi(*Parts[1]);
	for (int32 i = 2; i < Parts.Num(); ++i)
	{
		TArray<FString> V;
		Parts[i].ParseIntoArray(V, TEXT(","));
		if (V.Num() == 7 && V[0] == TEXT("B"))
		{
			FFireBlaze& One = Blazes.AddDefaulted_GetRef();
			One.Id = FCString::Atoi(*V[1]);
			One.At = FVector(FCString::Atod(*V[2]), FCString::Atod(*V[3]), FCString::Atod(*V[4]));
			One.Age = FCString::Atof(*V[5]);
			One.bPlayer = V[6] == TEXT("1");
		}
		else if (V.Num() == 10 && V[0] == TEXT("S"))
		{
			const int64 Id = FCString::Atoi64(*V[2]);
			const int32 Thing = Id ? Things->FindById(Id) : INDEX_NONE;
			const FVector At(FCString::Atod(*V[3]), FCString::Atod(*V[4]), FCString::Atod(*V[5]));
			const int32 Before = Spots.Num();
			if (Id ? Thing != INDEX_NONE && Add(FCString::Atoi(*V[1]), Thing, At) : AddGrass(FCString::Atoi(*V[1]), At))
			{
				FFireSpot& One = Spots[Before];
				One.Power = FMath::Clamp(FCString::Atof(*V[6]), 0.f, 1.f);
				One.Left = FMath::Clamp(FCString::Atof(*V[7]), 0.f, One.Whole);
				One.Age = FCString::Atof(*V[8]);
				One.bFlames = V[9] == TEXT("1");
			}
		}
	}
	News.Reset();
}
