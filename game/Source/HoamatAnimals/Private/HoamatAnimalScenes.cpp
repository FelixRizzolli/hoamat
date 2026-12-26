#include "HoamatAnimalScenes.h"

namespace
{
	/** A slope, no houses */
	struct FSlope : IAnimalGround
	{
		virtual bool Height(const FVector2D& At, float Near, float& Up) const override
		{
			Up = 300 + float(At.X) * 0.1f + FMath::Sin(float(At.Y) * 0.05f);
			return true;
		}
	};

	FString Text(double Value, int32 Digits = 1)
	{
		const int64 Scale = Digits == 0 ? 1 : Digits == 1 ? 10 : 100;
		const int64 Whole = int64(Value * double(Scale) + (Value < 0 ? -0.5 : 0.5));
		const int64 Size = Whole < 0 ? -Whole : Whole;
		FString Out = (Whole < 0 ? FString(TEXT("-")) : FString()) + LexToString(Size / Scale);
		if (Digits > 0)
		{
			const FString Rest = LexToString(Size % Scale);
			Out += FString(TEXT(".")) + (Digits == 2 && Rest.Len() < 2 ? FString(TEXT("0")) : FString()) + Rest;
		}
		return Out;
	}

	/** One herd in a world of its own */
	struct FStage
	{
		FSlope Ground;
		FAnimalCore Core;
		TArray<FAnimalMover> Movers;
		TArray<FAnimalNews> News;
		int32 Sounds = 0;
		FVector2D Viewer = FVector2D::ZeroVector;

		FStage(const FAnimalData& All, FName Species, int32 Count, float Radius, uint32 Seed, bool bPasture = false)
		{
			Core.Data = All;
			Core.Data.Groups.Reset();
			FAnimalGroupData Group;
			Group.Id = FName(TEXT("stage"));
			Group.Species = All.Find(Species);
			Group.Count = Count;
			Group.Radius = Radius;
			if (bPasture)
			{
				Group.Area.Add(FVector2D(-Radius, -Radius));
				Group.Area.Add(FVector2D(Radius, -Radius));
				Group.Area.Add(FVector2D(Radius, Radius));
				Group.Area.Add(FVector2D(-Radius, Radius));
			}
			Core.Data.Groups.Add(Group);
			const FAnimalSpecies& S = All.Species[Group.Species];
			Core.Conditions.Hour = S.IsOut(12) ? 12.f : 23.f;
			Core.Conditions.Celsius = 24;
			Core.Start(Seed);
		}

		void Step(float Seconds = 1 / 60.f)
		{
			for (FAnimalMover& Mover : Movers)
			{
				Mover.At = Mover.At + Mover.Velocity * double(Seconds);
				Ground.Height(Mover.At, 0, Mover.Up);
			}
			Core.Tick(Seconds, Viewer, Movers, Ground);
			for (const FAnimalNews& Item : Core.News)
			{
				News.Add(Item);
			}
			Sounds += Core.Sounds.Num();
			Core.News.Reset();
			Core.Sounds.Reset();
		}
		void Run(float Seconds)
		{
			for (int32 i = 0; i < int32(Seconds * 60); ++i)
			{
				Step();
			}
		}
		int32 Heard(EAnimalNews What) const
		{
			int32 Number = 0;
			for (const FAnimalNews& Item : News)
			{
				Number += Item.What == What;
			}
			return Number;
		}
		const TArray<FAnimal>& Animals() const
		{
			static const TArray<FAnimal> None;
			return Core.GetHerds().Num() ? Core.GetHerds()[0].Animals : None;
		}
	};

	FAnimalMover Car(const FVector2D& At, const FVector2D& Velocity, FName Kind = FName(TEXT("golf")))
	{
		FAnimalMover Mover;
		Mover.Id = 7;
		Mover.At = At;
		Mover.Velocity = Velocity;
		Mover.Length = 1.9f;
		Mover.Width = 0.82f;
		Mover.Kind = Kind;
		Mover.bVehicle = Mover.bPlayer = true;
		return Mover;
	}

	FAnimalMover Person(const FVector2D& At)
	{
		FAnimalMover Mover;
		Mover.Id = 5;
		Mover.At = At;
		Mover.bPlayer = true;
		return Mover;
	}

	/** Is the vehicle inside the animal? The shorter side counts, noses and tails may touch. */
	bool Overlaps(const FAnimalMover& Mover, const FAnimal& Animal, const FAnimalSpecies& Species)
	{
		const double Speed = Mover.Velocity.Size();
		const FVector2D Ahead = Speed > 0.1 ? Mover.Velocity * (1 / Speed) : Mover.Front;
		const FVector2D Off = Animal.At - Mover.At;
		const double Along = Off.X * Ahead.X + Off.Y * Ahead.Y, Side = Off.Y * Ahead.X - Off.X * Ahead.Y;
		return Animal.Lift < 0.3f && FMath::Max(Along, -Along) < Mover.Length + Species.Width / 2 && FMath::Max(Side, -Side) < Mover.Width + Species.Width / 2;
	}
}

void FAnimalScenes::Check(bool bOk, const FString& What)
{
	++Checks;
	if (!bOk)
	{
		Failed.Add(What);
	}
}

void FAnimalScenes::RunAll()
{
	Vehicles();
	Cows();
	Room();
	Fence();
	Goats();
	Dogs();
	Bees();
	DayAndYear();
	SaveAndLoad();
	Everywhere();
}

/** Straight through every kind at every speed: nobody stays in the way, everybody gets up and runs */
void FAnimalScenes::Vehicles()
{
	for (const TCHAR* Name : { TEXT("cow"), TEXT("calf"), TEXT("haflinger"), TEXT("donkey"), TEXT("sheep"), TEXT("goat"), TEXT("hen"), TEXT("farm_dog"), TEXT("dachshund"), TEXT("stray_dog"), TEXT("cat"), TEXT("roe_deer"), TEXT("fox") })
	{
		const FAnimalSpecies& Species = Data.Species[Data.Find(FName(Name))];
		int32 Bumped = 0, Met = 0;
		float Longest = 0;
		bool bAllUp = true, bLow = true;
		for (const float Speed : { 10.f, 20.f, 35.f, 50.f, 80.f, 130.f })
		{
			if (Speed < Species.WallBelow)
			{
				continue; // stands there like a wall, the vehicle has to stop
			}
			for (int32 Seed = 1; Seed <= 4; ++Seed)
			{
				FStage Stage(Data, FName(Name), 8, 7, uint32(Seed * 17));
				Stage.Run(2);
				Stage.Movers.Add(Car(FVector2D(-60, Seed - 2), FVector2D(Speed / 3.6f, 0)));
				TArray<float> Under;
				Under.SetNumZeroed(100);
				for (int32 i = 0; i < int32(140 / (Speed / 3.6f) * 60); ++i)
				{
					// swerves a little, so that jumping aside is not always enough
					Stage.Movers[0].Velocity.Y = FMath::Sin(float(i) * 0.05f) * Speed / 3.6f * 0.12f;
					Stage.Step();
					for (int32 a = 0; a < Stage.Animals().Num(); ++a)
					{
						const FAnimal& Animal = Stage.Animals()[a];
						Under[a] = Overlaps(Stage.Movers[0], Animal, Species) ? Under[a] + 1 / 60.f : 0;
						Longest = FMath::Max(Longest, Under[a]);
						bLow = bLow && Animal.Lift < 3;
					}
				}
				Bumped += Stage.Heard(EAnimalNews::Bumped);
				Met += 8;
				Stage.Movers.Reset();
				Stage.Run(5);
				for (const FAnimal& Animal : Stage.Animals())
				{
					bAllUp = bAllUp && Animal.Pose != EAnimalPose::Tumble && Animal.Pose != EAnimalPose::GetUp && Animal.Pose != EAnimalPose::Jump && Animal.Lift < 0.5f;
				}
			}
		}
		Notes.Add(FString(Name) + TEXT(": thrown clear ") + FString::FromInt(Bumped) + TEXT(" of ") + FString::FromInt(Met) + TEXT(", longest contact ") + Text(Longest, 2) + TEXT(" s"));
		Check(Longest < 0.15f, FString(Name) + TEXT(" stays under the vehicle for ") + Text(Longest, 2) + TEXT(" s"));
		Check(bAllUp, FString(Name) + TEXT(" does not get up again"));
		Check(bLow, FString(Name) + TEXT(" flies too high"));
		Check(Bumped * 3 < Met, FString(Name) + TEXT(" is hit too often instead of jumping aside"));
	}
}

/** Nobody stands or lies inside another one */
void FAnimalScenes::Room()
{
	int32 Seen = 0, Inside = 0;
	for (uint32 Seed = 1; Seed <= 6; ++Seed)
	{
		FStage Stage(Data, FName(TEXT("cow")), 18, 40, Seed * 5);
		for (int32 i = 0; i < 300; ++i)
		{
			Stage.Run(2);
			const TArray<FAnimal>& Animals = Stage.Animals();
			for (int32 a = 0; a < Animals.Num(); ++a)
			{
				bool bInside = false;
				for (int32 b = 0; b < Animals.Num(); ++b)
				{
					bInside = bInside || (a != b && Animals[a].Velocity.Size() < 0.1 && Animals[b].Velocity.Size() < 0.1 && FVector2D::Distance(Animals[a].At, Animals[b].At) < 1.5);
				}
				++Seen;
				Inside += bInside;
			}
		}
	}
	Notes.Add(FString(TEXT("cows inside another one: ")) + FString::FromInt(Inside) + TEXT(" of ") + FString::FromInt(Seen));
	Check(Inside * 200 < Seen, TEXT("cows stand inside each other too often"));
}

/** Cows on the road: only hooting helps */
void FAnimalScenes::Cows()
{
	FStage Stage(Data, FName(TEXT("cow")), 6, 40, 3, true);
	Stage.Core.Data.Groups[0].bRoad = true;
	Stage.Core.Data.Groups[0].Road = FVector2D(0, 48);
	for (uint32 Seed = 1; Seed < 30 && Stage.Heard(EAnimalNews::OnRoad) == 0; ++Seed)
	{
		Stage.Core.Start(Seed);
		Stage.Step();
	}
	Check(Stage.Heard(EAnimalNews::OnRoad) == 1, TEXT("cows never stand on the road"));
	Stage.Movers.Add(Car(FVector2D(-7, 48), FVector2D(0.4, 0)));
	const auto OnRoad = [&]
	{
		int32 Number = 0;
		for (const FAnimal& Animal : Stage.Animals())
		{
			Number += Animal.At.Y > 44;
		}
		return Number;
	};
	Stage.Run(8);
	Stage.Movers[0].Velocity = FVector2D(0, 0);
	Stage.Run(20);
	Check(OnRoad() == 3, TEXT("cows leave the road without hooting"));
	Check(Stage.Core.IsWall(Stage.Animals()[0], 10) && !Stage.Core.IsWall(Stage.Animals()[0], 60), TEXT("a cow is a wall for slow vehicles only"));
	// they still stand there after driving away and loading
	const TArray<FAnimalHerdSave> Saved = Stage.Core.Save();
	Check(Saved.Num() == 1 && Saved[0].bOnRoad, TEXT("cows on the road are not saved"));
	for (uint32 Seed = 1; Seed < 12; ++Seed)
	{
		FStage Again(Data, FName(TEXT("cow")), 6, 40, Seed, true);
		Again.Core.Data.Groups[0] = Stage.Core.Data.Groups[0];
		Again.Core.Start(Seed);
		Again.Core.Load(Saved);
		Again.Step();
		Check(Again.Heard(EAnimalNews::OnRoad) == 1, TEXT("cows left the road while nobody was there"));
	}
	int32 Hoots = 0;
	while (Hoots < 12 && Stage.Heard(EAnimalNews::OffRoad) == 0)
	{
		Stage.Core.Hoot(Stage.Movers[0].At);
		++Hoots;
		Stage.Run(1);
	}
	Stage.Run(25);
	Notes.Add(FString(TEXT("cows leave the road after ")) + FString::FromInt(Hoots) + TEXT(" hoots"));
	Check(Hoots >= 3 && Hoots <= 7, TEXT("the number of hoots is wrong: ") + FString::FromInt(Hoots));
	Check(Stage.Heard(EAnimalNews::OffRoad) == 1 && Stage.Core.Save().Num() == 0, TEXT("the cows left the road, but it is not told once"));
	Check(OnRoad() == 0, TEXT("cows are still on the road after hooting"));
	Check(Stage.Heard(EAnimalNews::Escaped) == 0, TEXT("cows from the road count as escaped"));
}

/** A fence breaks, they get out; a person drives them back */
void FAnimalScenes::Fence()
{
	for (const TCHAR* Name : { TEXT("goat"), TEXT("sheep"), TEXT("cow") })
	{
		FStage Stage(Data, FName(Name), 7, 22, 5, true);
		Stage.Run(20);
		Stage.Core.Bang(FVector2D(-30, 0), 1, true);
		Stage.Run(15);
		bool bIn = true;
		for (const FAnimal& Animal : Stage.Animals())
		{
			bIn = bIn && Stage.Core.Data.Groups[0].IsInside(Animal.At, -0.5f);
		}
		Check(bIn && Stage.Heard(EAnimalNews::Escaped) == 0, FString(Name) + TEXT(" goes through a whole fence"));
		Check(Stage.Core.OpenFence(FVector2D(24, 0)), TEXT("no pasture at the fence"));
		float Waited = 0;
		while (Waited < 1500 && Stage.Heard(EAnimalNews::Escaped) == 0)
		{
			Stage.Run(10);
			Waited += 10;
		}
		Check(Stage.Heard(EAnimalNews::Escaped) == 1, FString(Name) + TEXT(" never gets out of the open gate"));
		// walks behind the one furthest away and drives it to the hole, always
		Stage.Movers.Add(Person(FVector2D(60, 0)));
		float Minutes = 0;
		for (int32 i = 0; i < 60 * 60 * 25 && Stage.Heard(EAnimalNews::Returned) == 0; ++i)
		{
			const FAnimal* Last = nullptr;
			double Far = -1;
			for (const FAnimal& Animal : Stage.Animals())
			{
				const double Off = FVector2D::Distance(Animal.At, FVector2D(22, 0));
				if (!Stage.Core.Data.Groups[0].IsInside(Animal.At, 0.5f) && Off > Far)
				{
					Far = Off;
					Last = &Animal;
				}
			}
			FAnimalMover& Man = Stage.Movers[0];
			Man.Velocity = FVector2D(0, 0);
			if (Last)
			{
				const FVector2D Way = Last->At - FVector2D(20, 0);
				const FVector2D Place = Last->At + Way * (1.2 / FMath::Max(Way.Size(), 0.1));
				const FVector2D Off = Place - Man.At;
				if (Off.Size() > 0.2)
				{
					Man.Velocity = Off * (FMath::Min(2.2, Off.Size() * 3) / Off.Size());
				}
			}
			Stage.Step();
			Minutes += 1 / 3600.f;
		}
		Notes.Add(FString(Name) + TEXT(": out after ") + Text(Waited / 60) + TEXT(" min, driven back in ") + Text(Minutes) + TEXT(" min"));
		Check(Stage.Heard(EAnimalNews::Returned) == 1 && Stage.News.Last().bByPlayer, FString(Name) + TEXT(" cannot be driven back"));
	}
	// on a rope
	FStage Stage(Data, FName(TEXT("haflinger")), 1, 20, 5, true);
	Stage.Run(1);
	Stage.Movers.Add(Person(Stage.Animals()[0].At + FVector2D(3, 0)));
	Check(Stage.Core.Lead(Stage.Animals()[0].Id, 5), TEXT("a horse cannot be led"));
	Stage.Movers[0].Velocity = FVector2D(0, 1.4);
	Stage.Run(5);
	Check(FVector2D::Distance(Stage.Animals()[0].At, Stage.Movers[0].At) < 5, TEXT("the led horse does not follow"));
	FStage Fox(Data, FName(TEXT("fox")), 1, 20, 5);
	Fox.Step();
	Check(!Fox.Core.Lead(Fox.Animals()[0].Id, 5), TEXT("a fox lets itself be led"));
}

void FAnimalScenes::Goats()
{
	FStage Stage(Data, FName(TEXT("goat")), 8, 12, 9);
	Stage.Movers.Add(Person(FVector2D(5, 0)));
	Stage.Run(180);
	const int32 Rams = Stage.Heard(EAnimalNews::Rammed);
	Notes.Add(FString(TEXT("goats ram a standing player ")) + FString::FromInt(Rams) + TEXT(" times in 3 min"));
	Check(Rams >= 1 && Rams <= 20, TEXT("goats ram ") + FString::FromInt(Rams) + TEXT(" times in 3 min"));
	for (const FAnimalNews& Item : Stage.News)
	{
		Check(Item.What != EAnimalNews::Rammed || (Item.Push.Size() > 3 && Item.Push.Size() < 6 && Item.Mover == 5), TEXT("the push of a goat is wrong"));
	}
	FStage Child(Data, FName(TEXT("goat")), 8, 12, 9);
	Child.Movers.Add(Person(FVector2D(5, 0)));
	Child.Movers[0].bProtected = true;
	Child.Movers.Add(Person(FVector2D(-5, 0)));
	Child.Movers[1].Id = 6;
	Child.Movers[1].bPlayer = false;
	Child.Run(600);
	Check(Child.Heard(EAnimalNews::Rammed) == 0, TEXT("a goat rams a child or somebody else"));
}

void FAnimalScenes::Dogs()
{
	int32 Chases = 0, Barks = 0;
	for (uint32 Seed = 1; Seed <= 5; ++Seed)
	{
		FStage Stage(Data, FName(TEXT("farm_dog")), 1, 10, Seed);
		Stage.Run(1);
		Stage.Movers.Add(Car(FVector2D(-40, 8), FVector2D(6, 0), FName(TEXT("ape"))));
		Stage.Run(30);
		Chases += Stage.Heard(EAnimalNews::Chase) > 0 && Stage.Heard(EAnimalNews::ChaseEnd) > 0;
		Barks += Stage.Sounds;
		Check(Stage.Heard(EAnimalNews::Bumped) == 0, TEXT("the dog runs under the Ape"));
		Stage.Movers.Reset();
		Stage.Run(60);
		Check(FVector2D::Distance(Stage.Animals()[0].At, FVector2D(0, 0)) < 25, TEXT("the dog does not come home"));
	}
	Check(Chases == 5, TEXT("dogs do not run after every Ape"));
	Check(Barks > 20, TEXT("dogs do not bark"));
	Notes.Add(FString(TEXT("dogs bark ")) + FString::FromInt(Barks / 5) + TEXT(" times behind one Ape"));
}

void FAnimalScenes::Bees()
{
	FStage Stage(Data, FName(TEXT("bees")), 5, 4, 2);
	Stage.Movers.Add(Person(FVector2D(3, 0)));
	Stage.Run(5);
	Check(Stage.Heard(EAnimalNews::BeesAngry) == 0, TEXT("bees are angry without a reason"));
	Check(Stage.Core.DisturbBees(FVector2D(1, 0), 2, 5), TEXT("the hive is not found"));
	Stage.Movers[0].Velocity = FVector2D(4, 0);
	Stage.Run(8);
	Check(FVector2D::Distance(Stage.Animals()[0].At, Stage.Movers[0].At) < 4, TEXT("bees do not follow"));
	Stage.Run(30);
	Check(Stage.Heard(EAnimalNews::BeesAngry) == 1 && Stage.Heard(EAnimalNews::BeesCalm) == 1, TEXT("bees do not calm down"));
	Stage.Run(60);
	Check(FVector2D::Distance(Stage.Animals()[0].At, FVector2D(0, 0)) < 6, TEXT("bees do not go home"));
}

void FAnimalScenes::DayAndYear()
{
	const auto There = [this](const TCHAR* Name, float Hour, int32 Month, float Celsius, float Rain)
	{
		FStage Stage(Data, FName(Name), 3, 8, 4);
		Stage.Core.Conditions.Hour = Hour;
		Stage.Core.Conditions.Month = Month;
		Stage.Core.Conditions.Celsius = Celsius;
		Stage.Core.Conditions.Rain = Rain;
		if (FName(Name) == FName(TEXT("swallow")))
		{
			Stage.Core.Data.Groups[0].MonthFrom = 4;
			Stage.Core.Data.Groups[0].MonthTo = 9;
		}
		Stage.Run(1);
		return Stage.Animals().Num() > 0;
	};
	Check(There(TEXT("roe_deer"), 22, 6, 15, 0) && !There(TEXT("roe_deer"), 12, 6, 24, 0), TEXT("roe deer have the wrong hours"));
	Check(There(TEXT("fox"), 2, 1, -3, 0) && !There(TEXT("fox"), 12, 1, 3, 0), TEXT("foxes have the wrong hours"));
	Check(There(TEXT("lizard"), 13, 6, 26, 0) && !There(TEXT("lizard"), 13, 6, 26, 1) && !There(TEXT("lizard"), 13, 1, 4, 0), TEXT("lizards have the wrong weather"));
	Check(There(TEXT("swallow"), 12, 6, 20, 0) && !There(TEXT("swallow"), 12, 12, 12, 0), TEXT("swallows do not leave in autumn"));
	Check(!There(TEXT("hen"), 23, 6, 15, 0), TEXT("hens are out at night"));
	// nobody vanishes in front of the player
	FStage Stage(Data, FName(TEXT("hen")), 6, 8, 4);
	Stage.Core.Data.Groups[0].bHome = true;
	Stage.Core.Data.Groups[0].Home = FVector2D(12, 0);
	Stage.Run(5);
	Stage.Core.Conditions.Hour = 21;
	Stage.Run(2);
	Check(Stage.Animals().Num() == 6, TEXT("hens vanish before the eyes of the player"));
	Stage.Run(120);
	Check(Stage.Animals().Num() == 0, TEXT("hens do not go to bed"));
}

void FAnimalScenes::SaveAndLoad()
{
	FStage Stage(Data, FName(TEXT("goat")), 7, 18, 11, true);
	Stage.Run(1);
	Check(Stage.Core.Save().Num() == 0, TEXT("herds without anything special are saved"));
	Stage.Core.OpenFence(FVector2D(18, 0));
	for (int32 i = 0; i < 200 && Stage.Heard(EAnimalNews::Escaped) == 0; ++i)
	{
		Stage.Run(10);
	}
	const TArray<FAnimalHerdSave> Saved = Stage.Core.Save();
	Check(Saved.Num() == 1 && Saved[0].bEscaped, TEXT("an escaped herd is not saved"));
	const TArray<FAnimal> Before = Stage.Animals();
	FStage Again(Data, FName(TEXT("goat")), 7, 18, 77, true);
	Again.Core.Load(Saved);
	Again.Core.Conditions = Stage.Core.Conditions;
	Again.Step();
	bool bSame = Again.Animals().Num() == Before.Num();
	int32 Outside = 0;
	for (int32 i = 0; bSame && i < Before.Num(); ++i)
	{
		if (Saved[0].Outside[i].Size() > 0)
		{
			++Outside;
			bSame = FVector2D::Distance(Again.Animals()[i].At, Before[i].At) < 0.5;
		}
	}
	Check(bSame && Outside > 0, TEXT("escaped goats are elsewhere after loading"));
	// far away and back
	Again.Viewer = FVector2D(5000, 0);
	Again.Run(2);
	Check(Again.Animals().Num() == 0, TEXT("herds far away stay in memory"));
	Again.Viewer = FVector2D(0, 0);
	Again.Run(2);
	Check(Again.Animals().Num() == 7 && Again.Core.GetHerds()[0].bEscaped, TEXT("escaped goats are back after a walk of the player"));
	Again.Core.BringHome(0);
	Again.Step();
	Check(Again.Core.Save().Num() == 0, TEXT("the herd is home but still saved as escaped"));
}

/** All real places: an hour through the area at every time of the day */
void FAnimalScenes::Everywhere()
{
	if (Data.Groups.Num() == 0)
	{
		return;
	}
	FSlope Ground;
	FAnimalCore Core;
	Core.Data = Data;
	Core.Start(1);
	TArray<FAnimalMover> Movers;
	Movers.Add(Car(FVector2D(0, 0), FVector2D(16, 0)));
	int32 Most = 0, Bad = 0, Outside = 0, Steps = 0;
	for (int32 g = 0; g < Data.Groups.Num(); g += 9)
	{
		const FVector2D Place = Data.Groups[g].At;
		Core.Conditions.Hour = float((g * 7) % 24);
		Core.Conditions.Month = 1 + g % 12;
		Core.Conditions.Celsius = Core.Conditions.Month > 4 && Core.Conditions.Month < 10 ? 22.f : 6.f;
		Movers[0].At = Place - FVector2D(60, 0);
		for (int32 i = 0; i < 300; ++i)
		{
			Movers[0].At = Movers[0].At + Movers[0].Velocity * (1 / 30.0);
			Ground.Height(Movers[0].At, 0, Movers[0].Up);
			if (i % 60 == 0)
			{
				Core.Hoot(Movers[0].At);
			}
			Core.Tick(1 / 30.f, Movers[0].At, Movers, Ground);
			++Steps;
			Core.News.Reset();
			Core.Sounds.Reset();
		}
		Most = FMath::Max(Most, Core.Count());
		for (const FAnimalHerd& Herd : Core.GetHerds())
		{
			const FAnimalGroupData& Group = Core.Data.Groups[Herd.Group];
			for (const FAnimal& Animal : Herd.Animals)
			{
				const double Off = FVector2D::Distance(Animal.At, Group.At);
				Bad += !(Off < 1500) || !(Animal.Up > -1000 && Animal.Up < 3000) || !(Animal.Lift >= 0 && Animal.Lift < 200);
				Outside += Group.Area.Num() > 2 && !Group.bRoad && !Group.IsInside(Animal.At, -1) && Animal.Lift == 0;
			}
		}
	}
	Notes.Add(FString::FromInt(Steps) + TEXT(" steps through the area, at most ") + FString::FromInt(Most) + TEXT(" animals at once, ") + FString::FromInt(Outside) + TEXT(" outside their fence"));
	Check(Bad == 0, FString::FromInt(Bad) + TEXT(" animals are at impossible places"));
	Check(Most > 60 && Most <= Data.Rules.Most, TEXT("the number of animals is wrong: ") + FString::FromInt(Most));
	Check(Outside < 12, FString::FromInt(Outside) + TEXT(" animals are outside a whole fence"));
}
