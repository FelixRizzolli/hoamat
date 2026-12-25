#include "HoamatAnimalCore.h"

namespace
{
	constexpr float Gravity = 9.81f;

	double Dot(const FVector2D& A, const FVector2D& B) { return A.X * B.X + A.Y * B.Y; }
	FVector2D Unit(const FVector2D& In, const FVector2D& Else = FVector2D(1, 0))
	{
		const double Size = In.Size();
		return Size > 1e-4 ? In * (1 / Size) : Else;
	}
	FVector2D Left90(const FVector2D& In) { return FVector2D(-In.Y, In.X); }
	FVector2D Direction(float Degrees) { return FVector2D(FMath::Cos(Degrees * UE_PI / 180), FMath::Sin(Degrees * UE_PI / 180)); }
	float Degrees(const FVector2D& In) { return float(FMath::Atan2(In.Y, In.X)) * 180 / UE_PI; }
	float TurnTo(float From, float To, float Most)
	{
		float Off = To - From;
		while (Off > 180) { Off -= 360; }
		while (Off < -180) { Off += 360; }
		return From + FMath::Clamp(Off, -Most, Most);
	}
	/** Half the space an animal needs, whatever way it looks */
	float HalfOf(const FAnimalSpecies& Species) { return FMath::Max(Species.Width, Species.Length * 0.6f) / 2; }
	bool CanBeLed(const FAnimalSpecies& Species) { return Species.Kind == EAnimalKind::Walker && Species.Kilograms > 40 && Species.FearPerson < 3; }
}

// --- basics

float FAnimalCore::Rand()
{
	Random ^= Random << 13;
	Random ^= Random >> 17;
	Random ^= Random << 5;
	return float(Random % 1000003u) / 1000003.f;
}

void FAnimalCore::Start(uint32 Seed)
{
	Random = Seed ? Seed : 1;
	Herds.Reset();
	Kept.Reset();
	News.Reset();
	Sounds.Reset();
	ScanLeft = 0;
	Time = 0;
}

int32 FAnimalCore::Count() const
{
	int32 Number = 0;
	for (const FAnimalHerd& Herd : Herds)
	{
		Number += Herd.Animals.Num();
	}
	return Number;
}

const FAnimalMover* FAnimalCore::FindMover(int64 Id) const
{
	for (const FAnimalMover& Mover : *Movers)
	{
		if (Mover.Id == Id)
		{
			return &Mover;
		}
	}
	return nullptr;
}

const FAnimal* FAnimalCore::Find(int32 Id, const FAnimalHerd** Out) const
{
	for (const FAnimalHerd& Herd : Herds)
	{
		if (Herd.Group == Id / 100)
		{
			const int32 Index = Id % 100;
			if (Out)
			{
				*Out = &Herd;
			}
			return Index < Herd.Animals.Num() ? &Herd.Animals[Index] : nullptr;
		}
	}
	return nullptr;
}

FVector2D FAnimalCore::Shown(const FAnimalHerd& Herd, const FAnimal& Animal) const
{
	return Animal.At + Animal.Velocity * double(Herd.Waiting);
}

bool FAnimalCore::IsWall(const FAnimal& Animal, float InKmh) const
{
	return Animal.Pose != EAnimalPose::Tumble && Animal.Pose != EAnimalPose::Jump && InKmh < SpeciesOf(Animal).WallBelow;
}

void FAnimalCore::Set(FAnimal& Animal, EAnimalPose Pose)
{
	if (Animal.Pose != Pose)
	{
		Animal.Pose = Pose;
		Animal.PoseTime = 0;
	}
}

void FAnimalCore::Tell(EAnimalNews What, const FAnimalHerd& Herd, const FAnimal& Animal, int64 Mover, bool bByPlayer, int32 Number, const FVector2D& Push)
{
	FAnimalNews& Item = News.AddDefaulted_GetRef();
	Item.What = What;
	Item.Group = Herd.Group;
	Item.Animal = Animal.Id;
	Item.At = Animal.At;
	Item.Up = Animal.Up;
	Item.Mover = Mover;
	Item.bByPlayer = bByPlayer;
	Item.Count = Number;
	Item.Push = Push;
}

void FAnimalCore::Say(FName Name, const FAnimal& Animal, float Strength)
{
	if (!Name.IsNone())
	{
		FAnimalSound& Sound = Sounds.AddDefaulted_GetRef();
		Sound.Name = Name;
		Sound.At = Animal.At;
		Sound.Up = Animal.Up + Animal.Lift;
		Sound.Strength = Strength;
	}
}

void FAnimalCore::FindGround(FAnimal& Animal)
{
	// where the ground is not loaded yet, it looks again from high up next time
	float Up = Animal.Up;
	if (Ground->Height(Animal.At, Animal.bGrounded ? Animal.Up : 1e9f, Up))
	{
		Animal.Up = Up;
		Animal.bGrounded = true;
	}
}

// --- which herds exist

bool FAnimalCore::IsTime(const FAnimalGroupData& Group, const FAnimalSpecies& Species) const
{
	return Group.IsMonth(Conditions.Month) && Species.IsOut(Conditions.Hour) && Conditions.Celsius >= Species.WarmFrom && !(Species.bNeedsDry && Conditions.Rain > 0.15f);
}

void FAnimalCore::Scan()
{
	// far ones go first, so that there is room for new ones
	for (int32 i = Herds.Num() - 1; i >= 0; --i)
	{
		FAnimalHerd& Herd = Herds[i];
		const FAnimalGroupData& Group = Data.Groups[Herd.Group];
		const FAnimalSpecies& Species = Data.Species[Group.Species];
		Herd.Distance = 1e9f;
		for (const FAnimal& Animal : Herd.Animals)
		{
			Herd.Distance = FMath::Min(Herd.Distance, float(FVector2D::Distance(Animal.At, Viewer)));
		}
		Herd.bAway = !IsTime(Group, Species) && !Herd.bEscaped;
		bool bGone = Herd.Distance > Species.View * 1.2f;
		if (Herd.bAway && !bGone)
		{
			// nobody may see them vanish, unless they have walked home, sit in a hole or are high up
			bGone = Herd.Distance > FMath::Max(Species.Detail * 1.5f, Species.View * 0.5f);
			if (!bGone)
			{
				bGone = true;
				for (const FAnimal& Animal : Herd.Animals)
				{
					bGone = bGone && Animal.Pose == EAnimalPose::Hidden;
				}
			}
		}
		if (bGone)
		{
			Keep(Herd);
			Herds.RemoveAt(i);
		}
	}
	int32 Total = Count();
	for (int32 i = 0; i < Data.Groups.Num(); ++i)
	{
		const FAnimalGroupData& Group = Data.Groups[i];
		const FAnimalSpecies& Species = Data.Species[Group.Species];
		const double Distance = FVector2D::Distance(Group.At, Viewer) - Group.Radius;
		const FAnimalHerdSave* Old = Kept.Find(i);
		const bool bEscaped = Old && Old->bEscaped;
		if (Distance > Species.View || (!IsTime(Group, Species) && !bEscaped) || Total + Group.Count + Group.YoungCount > Data.Rules.Most)
		{
			continue;
		}
		bool bThere = false;
		for (const FAnimalHerd& Herd : Herds)
		{
			bThere = bThere || Herd.Group == i;
		}
		if (!bThere)
		{
			Make(i);
			Total += Group.Count + Group.YoungCount;
		}
	}
}

void FAnimalCore::Make(int32 GroupIndex)
{
	const FAnimalGroupData& Group = Data.Groups[GroupIndex];
	Herds.AddDefaulted();
	FAnimalHerd& Herd = Herds.Last();
	Herd.Group = GroupIndex;
	Herd.Centre = Herd.FlyTo = Group.At;
	const FAnimalHerdSave* Old = Kept.Find(GroupIndex);
	if (Old)
	{
		Herd.bGap = Old->bGap;
		Herd.Gap = Old->Gap;
		Herd.bEscaped = Old->bEscaped;
	}
	// the herd stands together somewhere, not all over the pasture
	const FVector2D Middle = Group.PullInside(Group.At + Direction(Rand(0, 360)) * double(Group.Radius * 0.5f * Rand()), 1);
	const int32 Number = FMath::Min(Group.Count + Group.YoungCount, 100);
	for (int32 i = 0; i < Number; ++i)
	{
		FAnimal& Animal = Herd.Animals.AddDefaulted_GetRef();
		Animal.Id = GroupIndex * 100 + i;
		Animal.Species = i < Group.Count || Group.Young == INDEX_NONE ? Group.Species : Group.Young;
		const FAnimalSpecies& Species = Data.Species[Animal.Species];
		const float Wide = FMath::Min(Species.Spread * 0.7f * FMath::Sqrt(float(Number)), Group.Radius * 0.8f);
		for (int32 Try = 0; Try < 12 && (Try == 0 || !IsFree(Herd, Animal, Animal.At)); ++Try)
		{
			Animal.At = Group.PullInside(Middle + Direction(Rand(0, 360)) * double(Wide * FMath::Sqrt(Rand())), FMath::Min(1.f, Group.Radius * 0.2f));
		}
		if (Old && Old->Outside.IsValidIndex(i) && Old->Outside[i].Size() > 0)
		{
			Animal.At = Old->Outside[i];
			Animal.bOut = true;
		}
		Animal.Yaw = Rand(0, 360);
		Animal.Size = Rand(0.92f, 1.08f);
		Animal.Tint = Rand();
		Animal.Phase = Rand(0, 100);
		Animal.CallLeft = Rand(0.1f, 1) * Species.CallEvery;
		Animal.Left = Rand(0, 8);
		Animal.Pose = Species.Kind == EAnimalKind::Glider || Species.Kind == EAnimalKind::Bees ? EAnimalPose::Fly : Species.Kind == EAnimalKind::Fish ? EAnimalPose::Swim : EAnimalPose::Stand;
		Animal.Hoots = Species.HootsFrom + int32(Rand() * float(Species.HootsTo - Species.HootsFrom + 1));
		FindGround(Animal);
	}
	// two or three of them like the warm asphalt
	if (Group.bRoad && !Herd.bEscaped && ((Old && Old->bOnRoad) || Rand() < 0.7f))
	{
		Herd.bOnRoad = true;
		const float Turn = Rand(0, 360);
		for (int32 i = 0; i < FMath::Min(3, Group.Count); ++i)
		{
			FAnimal& Animal = Herd.Animals[i];
			Animal.At = Group.Road + Direction(Turn + i * 120 + Rand(-15, 15)) * double(Rand(1.4f, 2.2f));
			Animal.bOut = Animal.bOnRoad = true;
			Animal.Left = 1e6f;
			Animal.bGrounded = false;
			FindGround(Animal);
		}
		Tell(EAnimalNews::OnRoad, Herd, Herd.Animals[0], 0, false, FMath::Min(3, Group.Count));
	}
}

void FAnimalCore::Keep(const FAnimalHerd& Herd)
{
	if (!Herd.bGap && !Herd.bEscaped && !Herd.bOnRoad)
	{
		Kept.Remove(Herd.Group);
		return;
	}
	FAnimalHerdSave Out;
	Out.Group = Data.Groups[Herd.Group].Id;
	Out.bGap = Herd.bGap;
	Out.Gap = Herd.Gap;
	Out.bEscaped = Herd.bEscaped;
	Out.bOnRoad = Herd.bOnRoad;
	for (const FAnimal& Animal : Herd.Animals)
	{
		Out.Outside.Add(Animal.bOut && !Animal.bOnRoad ? Animal.At : FVector2D::ZeroVector);
	}
	Kept.Add(Herd.Group, Out);
}

TArray<FAnimalHerdSave> FAnimalCore::Save() const
{
	FAnimalCore* Self = const_cast<FAnimalCore*>(this);
	for (const FAnimalHerd& Herd : Herds)
	{
		Self->Keep(Herd);
	}
	TArray<FAnimalHerdSave> Out;
	for (const auto& Pair : Kept)
	{
		Out.Add(Pair.Value);
	}
	return Out;
}

void FAnimalCore::Load(const TArray<FAnimalHerdSave>& From)
{
	Herds.Reset();
	Kept.Reset();
	for (const FAnimalHerdSave& Item : From)
	{
		for (int32 i = 0; i < Data.Groups.Num(); ++i)
		{
			if (Data.Groups[i].Id == Item.Group)
			{
				Kept.Add(i, Item);
			}
		}
	}
	ScanLeft = 0;
}

// --- time

void FAnimalCore::Tick(float Seconds, const FVector2D& InViewer, const TArray<FAnimalMover>& InMovers, const IAnimalGround& InGround)
{
	Viewer = InViewer;
	Movers = &InMovers;
	Ground = &InGround;
	Time += Seconds;
	ScanLeft -= Seconds;
	if (ScanLeft <= 0)
	{
		ScanLeft = 0.5f;
		Scan();
	}
	for (FAnimalHerd& Herd : Herds)
	{
		// vehicles close by need every frame, wherever the viewer is
		bool bNear = Herd.Distance < Data.Rules.NearMetres;
		for (int32 i = 0; i < InMovers.Num() && !bNear; ++i)
		{
			bNear = InMovers[i].bVehicle && Herd.Distance < Data.Rules.MidMetres * 2 && InMovers[i].Velocity.Size() > 3
				&& FVector2D::Distance(InMovers[i].At, Herd.Centre) < Data.Groups[Herd.Group].Radius + 45;
		}
		Herd.Waiting += Seconds;
		const float Step = bNear ? 0 : Herd.Distance < Data.Rules.MidMetres ? Data.Rules.MidStep : Data.Rules.FarStep;
		if (Herd.Waiting >= Step)
		{
			const float Passed = FMath::Min(Herd.Waiting, 1.f);
			Herd.Waiting = 0;
			TickHerd(Herd, Passed);
		}
	}
	Movers = nullptr;
	Ground = nullptr;
}

void FAnimalCore::TickHerd(FAnimalHerd& Herd, float Seconds)
{
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	const FAnimalSpecies& Species = Data.Species[Group.Species];
	Herd.FrightPause -= Seconds;
	Herd.LastPlayer += Seconds;
	Herd.RamPause -= Seconds;
	// only what is near enough to matter
	Around.Reset();
	const float Reach = FMath::Max(60.f, Species.ChaseFrom + 20);
	FVector2D Middle = FVector2D::ZeroVector;
	float Wide = 0;
	for (const FAnimal& Animal : Herd.Animals)
	{
		Middle = Middle + Animal.At * (1.0 / Herd.Animals.Num());
	}
	for (const FAnimal& Animal : Herd.Animals)
	{
		Wide = FMath::Max(Wide, float(FVector2D::Distance(Animal.At, Middle)));
	}
	Herd.Centre = Middle;
	for (const FAnimalMover& Mover : *Movers)
	{
		if (FVector2D::Distance(Mover.At, Middle) < Wide + Reach)
		{
			Around.Add(Mover);
		}
	}
	for (FAnimal& Animal : Herd.Animals)
	{
		Animal.PoseTime += Seconds;
		if (!Animal.bGrounded)
		{
			FindGround(Animal);
		}
	}
	switch (Species.Kind)
	{
	case EAnimalKind::Flock: TickFlock(Herd, Seconds); break;
	case EAnimalKind::Glider: TickGliders(Herd, Seconds); break;
	case EAnimalKind::Bees: TickBees(Herd, Seconds); break;
	case EAnimalKind::Lizard:
	case EAnimalKind::Fish: TickSmall(Herd, Seconds); break;
	default:
		for (int32 i = 0; i < Herd.Animals.Num(); ++i)
		{
			TickWalker(Herd, i, Seconds);
		}
		Escapes(Herd, Seconds);
		if (Group.bBell && Herd.Animals.Num() > 0)
		{
			Bell(Herd, Herd.Animals[0], Seconds);
		}
	}
	if (Species.Kind != EAnimalKind::Dog && !Species.Call.IsNone())
	{
		for (FAnimal& Animal : Herd.Animals)
		{
			Animal.CallLeft -= Seconds;
			if (Animal.CallLeft <= 0 && Animal.Pose != EAnimalPose::Hidden)
			{
				const FAnimalSpecies& Own = SpeciesOf(Animal);
				// cockerels are loudest before the day
				const bool bDawn = Conditions.Hour < 7.5f;
				Animal.CallLeft = Own.CallEvery * Rand(0.5f, 1.6f) * (bDawn && Own.HourFrom < 5 ? 0.35f : 1);
				if (Own.Kind != EAnimalKind::Bees || Animal.Id % 100 == 0)
				{
					Say(Own.Call, Animal, Rand(0.4f, 0.7f));
				}
			}
		}
	}
}

// --- vehicles

bool FAnimalCore::Traffic(FAnimalHerd& Herd, FAnimal& Animal, float Seconds)
{
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	const float Half = HalfOf(Species);
	for (const FAnimalMover& Mover : Around)
	{
		if (!Mover.bVehicle || Mover.Up > Animal.Up + 4 || Mover.Up < Animal.Up - 4)
		{
			continue;
		}
		const double Speed = Mover.Velocity.Size();
		const FVector2D Ahead = Speed > 0.5 ? Unit(Mover.Velocity) : Unit(Mover.Front);
		const FVector2D Off = Animal.At - Mover.At;
		const double Along = Dot(Off, Ahead), Side = Dot(Off, Left90(Ahead));
		const double Need = Mover.Width + Half;
		const double Lateral = Side < 0 ? -Side : Side;
		const bool bTouch = Lateral < Need && Along < Mover.Length + Half + Speed * Seconds && Along > -(Mover.Length + Half);
		if (bTouch)
		{
			if (IsWall(Animal, float(Speed) * 3.6f))
			{
				continue;
			}
			if (Speed < 2.5)
			{
				// slowly pushed out of the way, nothing happens
				const double Out = FMath::Min(Need - Lateral + 0.05, 3.0 * Seconds);
				Animal.At = Animal.At + Left90(Ahead) * (Side < 0 ? -Out : Out);
				return false;
			}
			if (Animal.Doing != FAnimal::EDoing::Tumble)
			{
				Throw(Herd, Animal, Mover, Side < 0 ? -1.f : 1.f);
				return true;
			}
			continue;
		}
		// is it coming here? Dogs that run along know how to keep away
		if (Animal.Doing == FAnimal::EDoing::Tumble || Speed * 3.6 < FMath::Max(Species.WallBelow, 8.f) || Along < 0)
		{
			continue;
		}
		const double Arrives = (Along - Mover.Length - Half) / Speed;
		const double Room = Need + Data.Rules.DodgeRoom;
		if (Arrives < Data.Rules.DodgeAhead && Lateral < Room)
		{
			if (Animal.Doing != FAnimal::EDoing::Jump)
			{
				// to the side with less way to go, but not into a wall
				double Way = Side < 0 ? -1 : 1;
				if (Ground->IsBlocked(Animal.At, Animal.At + Left90(Ahead) * (Way * (Room - Lateral + 0.3)), Animal.Up))
				{
					Way = -Way;
				}
				const double Distance = Way * Side > 0 ? Room - Lateral : Room + Lateral;
				// fast enough to be away in time, as far as it can
				const double Fast = FMath::Clamp(Distance / FMath::Max(Arrives * 0.7, 0.12), 2.0, double(Species.Dodge));
				Animal.bChasing = Animal.Doing == FAnimal::EDoing::Chase;
				Animal.Doing = FAnimal::EDoing::Jump;
				Animal.Velocity = Left90(Ahead) * (Way * Fast);
				Animal.Left = float(Distance / Fast) + 0.05f;
				Animal.Rise = FMath::Min(Gravity * Animal.Left / 2, 2.4f);
				Animal.Mover = Mover.Id;
				Animal.Leader = 0;
				Set(Animal, EAnimalPose::Jump);
				Say(Species.Alarm, Animal, 0.8f);
				if (Animal.bOnRoad)
				{
					Animal.bOnRoad = false;
					Animal.Hoots = 0;
				}
				Animal.bPlayers = Mover.bPlayer;
				Fright(Herd, Animal, Mover.At, Mover.bPlayer, Mover.Id, 0);
			}
			return true;
		}
	}
	return false;
}

void FAnimalCore::Throw(FAnimalHerd& Herd, FAnimal& Animal, const FAnimalMover& Mover, float Side)
{
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	const FAnimalRules& Rules = Data.Rules;
	const FVector2D Ahead = Unit(Mover.Velocity, Mover.Front);
	const float Speed = float(Mover.Velocity.Size());
	// heavy ones fly less far; all of them land beside the way of the vehicle
	const float Light = FMath::Clamp(1.4f - Species.Kilograms / 500, 0.45f, 1.2f);
	const float Forward = FMath::Min(Speed * Rules.ThrowShare * Light, Rules.ThrowMost);
	Animal.Rise = Rules.ThrowUp * FMath::Clamp(Light, 0.6f, 1.1f);
	const float Air = 2 * Animal.Rise / Gravity;
	const float Across = (Mover.Width + HalfOf(Species) * 2 + 0.8f) / Air;
	Animal.Velocity = Ahead * double(Forward) + Left90(Ahead) * double(Side * Across);
	Animal.Lift = FMath::Max(Animal.Lift, 0.05f);
	Animal.Doing = FAnimal::EDoing::Tumble;
	Animal.Left = 10;
	Animal.Mover = Mover.Id;
	Animal.Leader = 0;
	Animal.bOnRoad = false;
	Animal.bPlayers = Mover.bPlayer;
	Set(Animal, EAnimalPose::Tumble);
	Say(Species.Bump, Animal, 1);
	Tell(EAnimalNews::Bumped, Herd, Animal, Mover.Id, Mover.bPlayer);
}

void FAnimalCore::Falling(FAnimalHerd& Herd, FAnimal& Animal, float Seconds)
{
	const bool bTumble = Animal.Doing == FAnimal::EDoing::Tumble;
	Animal.Rise -= Gravity * Seconds;
	Animal.Lift += Animal.Rise * Seconds;
	Animal.Spin = bTumble ? Animal.PoseTime * 540 : 0;
	const FVector2D To = Animal.At + Animal.Velocity * double(Seconds);
	if (!Ground->IsBlocked(Animal.At, To, Animal.Up))
	{
		Animal.At = To;
	}
	FindGround(Animal);
	Animal.Left -= Seconds;
	if (Animal.Lift > 0)
	{
		return;
	}
	Animal.Lift = Animal.Rise = 0;
	if (bTumble)
	{
		Animal.Spin = 0;
		Animal.Velocity = FVector2D::ZeroVector;
		Animal.Doing = FAnimal::EDoing::GetUp;
		Animal.Left = Data.Rules.GetUp * Rand(0.8f, 1.3f);
		Set(Animal, EAnimalPose::GetUp);
	}
	else if (Animal.Left <= 0 && Animal.bChasing)
	{
		// that does not stop a dog
		Animal.bChasing = false;
		Animal.Doing = FAnimal::EDoing::Chase;
		Animal.Left = 25;
	}
	else if (Animal.Left <= 0)
	{
		Animal.Doing = FAnimal::EDoing::Flee;
		Animal.Left = SpeciesOf(Animal).Panic * Rand(0.4f, 0.8f);
	}
}

// --- fear

void FAnimalCore::Fright(FAnimalHerd& Herd, FAnimal& Animal, const FVector2D& From, bool bByPlayer, int64 Mover, float Seconds)
{
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	if (Seconds > 0 && (Animal.Doing == FAnimal::EDoing::Tumble || Animal.Doing == FAnimal::EDoing::GetUp || Animal.Doing == FAnimal::EDoing::Jump))
	{
		return;
	}
	if (Seconds > 0)
	{
		const bool bNew = Animal.Doing != FAnimal::EDoing::Flee;
		Animal.Doing = FAnimal::EDoing::Flee;
		Animal.Leader = 0;
		Animal.Left = Seconds * Rand(0.8f, 1.2f);
		Animal.Mover = Mover;
		Animal.bPlayers = bByPlayer;
		if (bNew)
		{
			// not all in the same direction: hens above all
			const float Wild = Species.Kilograms < 5 ? 75.f : 25.f;
			Animal.Goal = Direction(Degrees(Animal.At - From) + Rand(-Wild, Wild));
			Animal.bOnRoad = false;
			if (Rand() < 0.35f)
			{
				Say(Species.Alarm, Animal, 0.8f);
			}
		}
	}
	if (bByPlayer)
	{
		Herd.LastPlayer = 0;
	}
	if (Herd.FrightPause <= 0)
	{
		Tell(EAnimalNews::Frightened, Herd, Animal, Mover, bByPlayer, Herd.Animals.Num());
		Herd.FrightPause = 20;
	}
}

void FAnimalCore::Bang(const FVector2D& At, float Loud, bool bByPlayer)
{
	for (FAnimalHerd& Herd : Herds)
	{
		if (Data.Species[Data.Groups[Herd.Group].Species].Kind == EAnimalKind::Flock)
		{
			const FAnimalSpecies& Species = Data.Species[Data.Groups[Herd.Group].Species];
			if (Herd.Flight <= 0 && FVector2D::Distance(At, Herd.Centre) < Species.FearBang * Loud)
			{
				Herd.Flight = -1;
				Herd.LastPlayer = bByPlayer ? 0 : Herd.LastPlayer;
			}
			continue;
		}
		for (FAnimal& Animal : Herd.Animals)
		{
			const FAnimalSpecies& Species = SpeciesOf(Animal);
			const double Distance = FVector2D::Distance(At, Animal.At);
			if (Species.FearBang > 0 && Distance < Species.FearBang * Loud && Species.Kind != EAnimalKind::Glider && Species.Kind != EAnimalKind::Bees)
			{
				Fright(Herd, Animal, At, bByPlayer, 0, Species.Panic * (Distance < Species.FearBang * Loud * 0.4f ? 1.3f : 0.8f));
			}
		}
	}
}

void FAnimalCore::Hoot(const FVector2D& At, bool bByPlayer)
{
	for (FAnimalHerd& Herd : Herds)
	{
		for (FAnimal& Animal : Herd.Animals)
		{
			const FAnimalSpecies& Species = SpeciesOf(Animal);
			const double Distance = FVector2D::Distance(At, Animal.At);
			if (Animal.bOnRoad && Distance < 40)
			{
				if (bByPlayer)
				{
					Herd.LastPlayer = 0;
				}
				Set(Animal, EAnimalPose::Alert);
				Animal.Yaw = Degrees(At - Animal.At);
				if (--Animal.Hoots <= 0)
				{
					Animal.bOnRoad = false;
					Animal.Doing = FAnimal::EDoing::Go;
					Animal.Goal = Data.Groups[Herd.Group].PullInside(Animal.At, 4);
					Animal.Left = 90;
					Say(Species.Call, Animal, 0.8f);
				}
			}
			else if (!Animal.bOnRoad && Species.Kind == EAnimalKind::Walker && Distance < Species.FearVehicle * 1.5f)
			{
				Fright(Herd, Animal, At, bByPlayer, 0, Species.Panic * 0.5f);
			}
		}
	}
}

// --- walking animals, dogs and cats

FVector2D FAnimalCore::Somewhere(const FAnimalHerd& Herd, const FAnimal& Animal)
{
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	const FAnimal& First = Herd.Animals[0];
	if (Animal.bOut)
	{
		// outside there is always something better a little further on, but not too far from home
		FVector2D Fence;
		const float Away = Group.ToFence(Animal.At, &Fence);
		const FVector2D Off = Animal.At - Fence;
		return Animal.At + Direction(Degrees(Off) + Rand(-100, 100) + (Away > Data.Rules.RoamFar ? 180 : 0)) * double(Rand(4, 16));
	}
	if (Herd.bGap && Rand() < 0.3f && FVector2D::Distance(Animal.At, Herd.Gap) < Group.Radius * 1.5f)
	{
		const FVector2D Out = Unit(Herd.Gap - Group.PullInside(Herd.Gap, 3));
		return Herd.Gap + Out * double(Rand(4, 12));
	}
	// the first one leads, the others stay around it
	if (Animal.Id == First.Id || Species.Kind == EAnimalKind::Cat || First.bOut != Animal.bOut)
	{
		return Group.PullInside(Group.At + Direction(Rand(0, 360)) * double(Group.Radius * FMath::Sqrt(Rand())), 1);
	}
	const float Wide = Species.Spread * 0.8f * FMath::Sqrt(float(Herd.Animals.Num()));
	const FVector2D Middle = First.Doing == FAnimal::EDoing::Go ? First.Goal : First.At;
	return Group.PullInside(Middle + Direction(Rand(0, 360)) * double(Wide * FMath::Sqrt(Rand())), 1);
}

bool FAnimalCore::IsFree(const FAnimalHerd& Herd, const FAnimal& Animal, const FVector2D& At) const
{
	const float Length = SpeciesOf(Animal).Length;
	for (const FAnimal& Other : Herd.Animals)
	{
		const double Room = (Length + SpeciesOf(Other).Length) * 0.45;
		if (Other.Id != Animal.Id && (FVector2D::Distance(Other.At, At) < Room || (Other.Doing == FAnimal::EDoing::Go && FVector2D::Distance(Other.Goal, At) < Room)))
		{
			return false;
		}
	}
	return true;
}

FVector2D FAnimalCore::SomewhereFree(const FAnimalHerd& Herd, const FAnimal& Animal)
{
	FVector2D At = Somewhere(Herd, Animal);
	for (int32 i = 0; i < 8 && !IsFree(Herd, Animal, At); ++i)
	{
		At = Somewhere(Herd, Animal);
	}
	return At;
}

void FAnimalCore::Next(FAnimalHerd& Herd, int32 Index)
{
	FAnimal& Animal = Herd.Animals[Index];
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	Animal.Velocity = FVector2D::ZeroVector;
	Animal.Mover = 0;
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	if (Group.Area.Num() < 3 && FVector2D::Distance(Animal.At, Group.At) > Group.Radius * 1.3f + 4)
	{
		Animal.Doing = FAnimal::EDoing::HomeWards;
		Animal.Left = 90;
		return;
	}
	if (Animal.bOut && !Herd.bGap && !Herd.bEscaped && Group.Area.Num() >= 3)
	{
		// was on the road, a second hoot frightened it on the way home
		Animal.Doing = FAnimal::EDoing::Go;
		Animal.Goal = Group.PullInside(Animal.At, 4);
		Animal.Left = 90;
		return;
	}
	if (Species.Kind != EAnimalKind::Cat && !IsFree(Herd, Animal, Animal.At))
	{
		// not on top of another one; in a pen that is too full it stays
		const FVector2D Goal = SomewhereFree(Herd, Animal);
		if (IsFree(Herd, Animal, Goal))
		{
			Animal.Doing = FAnimal::EDoing::Go;
			Animal.Goal = Goal;
			Animal.Left = 40;
			return;
		}
	}
	const float Dice = Rand();
	const bool bTogether = Index == 0 || Animal.bOut || FVector2D::Distance(Animal.At, Herd.Animals[0].At) < Species.Spread * FMath::Sqrt(float(Herd.Animals.Num())) * 1.4f + 3;
	if (bTogether && Dice < Species.Graze)
	{
		Animal.Doing = FAnimal::EDoing::Idle;
		Animal.Left = Rand(5, 16);
		Set(Animal, Species.Kind == EAnimalKind::Dog || Species.Kind == EAnimalKind::Cat ? EAnimalPose::Stand : EAnimalPose::Graze);
	}
	else if (bTogether && Dice < Species.Graze + Species.Rest)
	{
		Animal.Doing = FAnimal::EDoing::Idle;
		Animal.Left = Rand(20, 70);
		Set(Animal, EAnimalPose::Lie);
	}
	else
	{
		Animal.Doing = FAnimal::EDoing::Go;
		Animal.Goal = SomewhereFree(Herd, Animal);
		Animal.Left = 40;
	}
}

void FAnimalCore::Move(FAnimalHerd& Herd, FAnimal& Animal, float Seconds)
{
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	FVector2D To = Animal.At + Animal.Velocity * double(Seconds);
	if (Group.Area.Num() >= 3)
	{
		const bool bIn = Group.IsInside(To);
		if (!Animal.bOut && !bIn)
		{
			// the fence holds, except at the hole
			if (Herd.bGap && FVector2D::Distance(To, Herd.Gap) < Data.Rules.GapWidth)
			{
				Animal.bOut = true;
			}
			else
			{
				To = Group.PullInside(To, 0.4f);
				Animal.StuckFor += Seconds;
			}
		}
		else if (Animal.bOut && bIn && Group.IsInside(To, 0.5f))
		{
			// back in: somebody holds the gate open for them
			Animal.bOut = false;
		}
	}
	if (Ground->IsBlocked(Animal.At, To, Animal.Up))
	{
		// along the wall
		const FVector2D Slide = Animal.At + Left90(Animal.Velocity) * double(Animal.Id % 2 ? Seconds : -Seconds);
		To = Ground->IsBlocked(Animal.At, Slide, Animal.Up) ? Animal.At : Slide;
		Animal.StuckFor += Seconds;
	}
	Animal.At = To;
	FindGround(Animal);
}

void FAnimalCore::Walk(FAnimalHerd& Herd, FAnimal& Animal, const FVector2D& To, float Speed, float Seconds, float Stop)
{
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	const FVector2D Off = To - Animal.At;
	const double Distance = Off.Size();
	if (Distance < Stop)
	{
		Animal.Velocity = FVector2D::ZeroVector;
		Set(Animal, EAnimalPose::Stand);
		return;
	}
	const bool bRun = Speed > Species.Walk * 1.8f;
	Animal.Yaw = TurnTo(Animal.Yaw, Degrees(Off), (bRun ? 420.f : 150.f) * Seconds);
	FVector2D Way = Direction(Animal.Yaw);
	// room for the others
	for (const FAnimal& Other : Herd.Animals)
	{
		if (Other.Id != Animal.Id)
		{
			const FVector2D From = Animal.At - Other.At;
			const double Near = From.Size(), Room = Species.Length * 0.9;
			if (Near < Room && Near > 0.001)
			{
				Way = Way + From * ((Room - Near) / Room / Near);
			}
		}
	}
	Animal.Velocity = Unit(Way) * FMath::Min(double(Speed), Distance / FMath::Max(Seconds, 0.001f));
	Move(Herd, Animal, Seconds);
	Set(Animal, bRun ? EAnimalPose::Run : EAnimalPose::Walk);
}

void FAnimalCore::TickWalker(FAnimalHerd& Herd, int32 Index, float Seconds)
{
	using EDoing = FAnimal::EDoing;
	FAnimal& Animal = Herd.Animals[Index];
	const FAnimalSpecies& Species = SpeciesOf(Animal);
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	Animal.Pause -= Seconds;
	if (Animal.Pose == EAnimalPose::Hidden)
	{
		if (Herd.bAway)
		{
			return;
		}
		Set(Animal, EAnimalPose::Stand);
	}
	if (Animal.Doing == EDoing::Tumble)
	{
		Falling(Herd, Animal, Seconds);
		return;
	}
	const bool bVehicle = Traffic(Herd, Animal, Seconds);
	if (Animal.Doing == EDoing::Jump || Animal.Doing == EDoing::Tumble)
	{
		Falling(Herd, Animal, Seconds);
		return;
	}
	if (bVehicle)
	{
		return;
	}
	if (Animal.Doing == EDoing::GetUp)
	{
		Animal.Left -= Seconds;
		if (Animal.Left <= 0)
		{
			// away from whoever did it
			const FAnimalMover* Who = FindMover(Animal.Mover);
			Fright(Herd, Animal, Who ? Who->At : Animal.At - Direction(Animal.Yaw), Animal.bPlayers, Animal.Mover, 0);
			Animal.Doing = EDoing::Flee;
			Animal.Goal = Who ? Unit(Animal.At - Who->At) : Direction(Animal.Yaw);
			Animal.Left = Species.Panic * 1.2f;
			Say(Species.Alarm, Animal, 0.9f);
		}
		return;
	}

	// who is near?
	const FAnimalMover* Close = nullptr;
	double CloseBy = 1e9;
	for (const FAnimalMover& Mover : Around)
	{
		const double Distance = FVector2D::Distance(Mover.At, Animal.At);
		const double Speed = Mover.Velocity.Size();
		if (Mover.Id == Animal.Leader || (Animal.bOnRoad && Mover.bVehicle))
		{
			continue;
		}
		float Fear = 0;
		if (Mover.bVehicle)
		{
			// standing cars are part of the landscape, fast ones are worse
			Fear = Speed < 1 ? 0 : Species.FearVehicle * FMath::Clamp(float(Speed) / 9, 0.3f, 1.4f);
			if (Animal.Doing == EDoing::Chase && Mover.Id == Animal.Mover)
			{
				Fear = 0;
			}
		}
		else
		{
			Fear = Speed > 3 ? Species.FearRunner : Species.FearPerson * (Mover.bQuiet ? 0.5f : 1);
		}
		if (Distance < Fear)
		{
			// a person who walks behind them drives them: they go, but do not panic
			const bool bPanic = Speed > 3 || Species.FearPerson > 12;
			if (bPanic)
			{
				Fright(Herd, Animal, Mover.At, Mover.bPlayer, Mover.Id, Species.Panic);
			}
			else if (Animal.Doing != EDoing::Flee && Animal.Doing != EDoing::Charge && Animal.Doing != EDoing::Aim && Distance < CloseBy)
			{
				Close = &Mover;
				CloseBy = Distance;
			}
			if (Mover.bPlayer)
			{
				Herd.LastPlayer = 0;
			}
		}
	}

	if (Animal.Doing == EDoing::Flee)
	{
		Animal.Left -= Seconds;
		const FAnimalMover* From = Animal.Mover ? FindMover(Animal.Mover) : nullptr;
		FVector2D Way = From ? Unit(Unit(Animal.At - From->At) + Animal.Goal * 0.8) : Unit(Animal.Goal);
		// the herd holds together
		if (Herd.Animals.Num() > 1 && Species.Kilograms > 5)
		{
			Way = Unit(Way + Unit(Herd.Centre - Animal.At, FVector2D::ZeroVector) * 0.35);
		}
		if (Herd.bGap && !Animal.bOut && FVector2D::Distance(Animal.At, Herd.Gap) < 25)
		{
			Way = Unit(Way + Unit(Herd.Gap - Animal.At, FVector2D::ZeroVector) * 0.8);
		}
		const float Before = Animal.StuckFor;
		Walk(Herd, Animal, Animal.At + Way * 10, Species.Run * Animal.Size, Seconds);
		if (Animal.StuckFor > Before + Seconds * 0.5f)
		{
			// a fence or wall: along it
			Animal.Goal = Left90(Way) * (Animal.Id % 2 ? 1.0 : -1.0);
		}
		if (Species.Kilograms < 5 && Species.Kind == EAnimalKind::Walker)
		{
			// hens flutter
			Animal.Lift = FMath::Max(0.f, FMath::Sin(Animal.PoseTime * 7 + Animal.Phase)) * 0.35f;
		}
		if (Animal.Left <= 0)
		{
			Animal.Lift = Animal.StuckFor = 0;
			Animal.Velocity = FVector2D::ZeroVector;
			Animal.Doing = EDoing::Idle;
			Animal.Left = Rand(2, 5);
			Set(Animal, EAnimalPose::Alert);
		}
		return;
	}

	// a goat has seen the back of somebody
	if (Species.RamFrom > 0 && Herd.RamPause <= 0 && Animal.Doing != EDoing::Aim && Animal.Doing != EDoing::Charge && Animal.Pause <= 0 && Animal.Leader == 0)
	{
		for (const FAnimalMover& Mover : Around)
		{
			const FVector2D Off = Animal.At - Mover.At;
			const double Distance = Off.Size();
			// only the player, never anybody protected, and only one goat at a time
			if (Mover.bVehicle || !Mover.bPlayer || Mover.bProtected || Distance > Species.RamFrom || Distance < 1.5 || Animal.bOut != !Group.IsInside(Mover.At))
			{
				continue;
			}
			const bool bBack = Dot(Unit(Mover.Front), Off * (1 / Distance)) < -0.2;
			if (Rand() < (bBack ? 0.35f : 0.04f) * Seconds)
			{
				bool bBusy = false;
				for (const FAnimal& Other : Herd.Animals)
				{
					bBusy = bBusy || Other.Doing == EDoing::Aim || Other.Doing == EDoing::Charge;
				}
				if (!bBusy)
				{
					Animal.Doing = EDoing::Aim;
					Animal.Mover = Mover.Id;
					Animal.Left = 1.3f;
					Animal.Velocity = FVector2D::ZeroVector;
					Set(Animal, EAnimalPose::Charge);
					Say(Species.Call, Animal, 0.9f);
				}
			}
		}
	}
	if (Animal.Doing == EDoing::Aim || Animal.Doing == EDoing::Charge)
	{
		const FAnimalMover* Who = FindMover(Animal.Mover);
		Animal.Left -= Seconds;
		if (!Who || Who->bProtected || FVector2D::Distance(Who->At, Animal.At) > Species.RamFrom * 1.8f)
		{
			Animal.Pause = 5;
			Next(Herd, Index);
			return;
		}
		if (Animal.Doing == EDoing::Aim)
		{
			Animal.Yaw = TurnTo(Animal.Yaw, Degrees(Who->At - Animal.At), 300 * Seconds);
			if (Animal.Left <= 0)
			{
				Animal.Doing = EDoing::Charge;
				Animal.Left = 3;
			}
			return;
		}
		Walk(Herd, Animal, Who->At, Species.RamSpeed, Seconds, 0.1f);
		Set(Animal, EAnimalPose::Charge);
		if (FVector2D::Distance(Who->At, Animal.At) < Who->Width + Species.Length / 2 + 0.15f)
		{
			Tell(EAnimalNews::Rammed, Herd, Animal, Who->Id, Who->bPlayer, 1, Unit(Who->At - Animal.At, Direction(Animal.Yaw)) * double(Data.Rules.RamPush));
			Say(Species.Bump, Animal, 1);
			Herd.RamPause = Data.Rules.RamPause * Rand(0.7f, 1.5f);
			Animal.Doing = EDoing::Idle;
			Animal.Left = 3;
			Animal.Velocity = FVector2D::ZeroVector;
			Set(Animal, EAnimalPose::Alert);
		}
		else if (Animal.Left <= 0)
		{
			Animal.Pause = 8;
			Next(Herd, Index);
		}
		return;
	}

	// dogs
	if (Species.ChaseFrom > 0 && Animal.Leader == 0)
	{
		if (Animal.Doing != EDoing::Chase && Animal.Pause <= 0)
		{
			for (const FAnimalMover& Mover : Around)
			{
				const double Speed = Mover.Velocity.Size();
				if (!Mover.bVehicle || Speed < 1.5 || Speed > Species.Run * 1.5f || FVector2D::Distance(Mover.At, Animal.At) > Species.ChaseFrom)
				{
					continue;
				}
				int32 Wants = Species.Chases.Find(Mover.Kind);
				const bool bLoves = !Mover.Kind.IsNone() && Wants != INDEX_NONE;
				if (bLoves || (Species.Chases.Contains(FName(TEXT("any"))) && Rand() < 0.25f))
				{
					Animal.Doing = EDoing::Chase;
					Animal.Mover = Mover.Id;
					Animal.Left = 40;
					Animal.CallLeft = 0;
					Tell(EAnimalNews::Chase, Herd, Animal, Mover.Id, Mover.bPlayer);
					break;
				}
				// not interested in this one, asks again later
				Animal.Pause = 6;
			}
		}
		if (Animal.Doing == EDoing::Chase)
		{
			const FAnimalMover* Prey = FindMover(Animal.Mover);
			Animal.Left -= Seconds;
			Animal.CallLeft -= Seconds;
			const bool bEnd = !Prey || Animal.Left <= 0 || FVector2D::Distance(Animal.At, Group.At) > Species.ChaseFar || Prey->Velocity.Size() < 0.7
				|| FVector2D::Distance(Prey->At, Animal.At) > Species.ChaseFrom * 1.8f;
			if (bEnd)
			{
				Tell(EAnimalNews::ChaseEnd, Herd, Animal, Animal.Mover, Prey && Prey->bPlayer);
				Animal.Doing = EDoing::HomeWards;
				Animal.Left = 60;
				Animal.Pause = Rand(15, 40);
			}
			else
			{
				// beside the rear wheel, never in front of it
				const FVector2D Ahead = Unit(Prey->Velocity, Prey->Front);
				const double Side = Dot(Animal.At - Prey->At, Left90(Ahead)) < 0 ? -1 : 1;
				// as long as it is ahead of it, a dog that wants to live keeps more to the side
				const double Along = Dot(Animal.At - Prey->At, Ahead);
				const double Room = Prey->Width + HalfOf(Species) + Data.Rules.DodgeRoom + (Along > 0 ? 2.2 : 0.7);
				const FVector2D Place = Prey->At - Ahead * double(Prey->Length * 0.6f) + Left90(Ahead) * (Side * Room);
				Walk(Herd, Animal, Place + Prey->Velocity * 0.3, Species.Run, Seconds, 0.3f);
				if (Animal.CallLeft <= 0)
				{
					Animal.CallLeft = Species.CallEvery * Rand(0.6f, 1.5f);
					Say(Species.Call, Animal, 0.9f);
				}
				return;
			}
		}
		// barks at strangers who come near the farm
		if (Close == nullptr && Species.FearPerson <= 0 && Animal.Doing != EDoing::HomeWards)
		{
			for (const FAnimalMover& Mover : Around)
			{
				if (!Mover.bVehicle && Mover.bPlayer && FVector2D::Distance(Mover.At, Group.At) < Group.Radius && Animal.Pause < 0)
				{
					Animal.Yaw = TurnTo(Animal.Yaw, Degrees(Mover.At - Animal.At), 360 * Seconds);
					Animal.Velocity = FVector2D::ZeroVector;
					Set(Animal, EAnimalPose::Bark);
					Animal.Doing = EDoing::Idle;
					Animal.Left = 1.5f;
					Animal.CallLeft -= Seconds;
					Animal.Offence += Seconds;
					if (Animal.CallLeft <= 0)
					{
						Animal.CallLeft = Species.CallEvery * Rand(0.5f, 1.8f);
						Say(Species.Call, Animal, 0.8f);
					}
					if (Animal.Offence > 9)
					{
						// knows him now
						Animal.Offence = 0;
						Animal.Pause = 60;
					}
					return;
				}
			}
		}
	}

	if (Animal.Leader != 0)
	{
		const FAnimalMover* Who = FindMover(Animal.Leader);
		if (!Who || Who->bVehicle || FVector2D::Distance(Who->At, Animal.At) > 12)
		{
			Animal.Leader = 0;
		}
		else
		{
			Herd.LastPlayer = Who->bPlayer ? 0 : Herd.LastPlayer;
			const double Distance = FVector2D::Distance(Who->At, Animal.At);
			Walk(Herd, Animal, Who->At, Distance > 4 ? Species.Walk * 2.4f : Species.Walk * 1.3f, Seconds, 1.4f + Species.Length / 2);
			return;
		}
	}
	if (Animal.bOnRoad)
	{
		Animal.Velocity = FVector2D::ZeroVector;
		if (Animal.Pose != EAnimalPose::Alert || Animal.PoseTime > 4)
		{
			Set(Animal, Animal.Id % 3 == 1 ? EAnimalPose::Lie : EAnimalPose::Stand);
		}
		return;
	}
	if (Close)
	{
		// out of the way, calmly. This is how one drives a herd.
		const FVector2D Away = Unit(Animal.At - Close->At);
		Animal.Doing = EDoing::Go;
		Animal.Left = 3;
		Animal.Goal = Animal.At + Away * double(Species.FearPerson + 1.5f);
		Walk(Herd, Animal, Animal.Goal, Species.Walk * 1.7f, Seconds);
		return;
	}
	if (Herd.bAway)
	{
		// evening: to the stable or the wood, or simply lie down where there is none
		const FVector2D To = Group.bHome ? Group.Home : Animal.At;
		if (!Group.bHome)
		{
			Animal.Velocity = FVector2D::ZeroVector;
			Set(Animal, EAnimalPose::Lie);
			return;
		}
		Walk(Herd, Animal, To, Species.Walk * 1.5f, Seconds, 1.5f);
		if (FVector2D::Distance(Animal.At, To) < 2)
		{
			Animal.Velocity = FVector2D::ZeroVector;
			Set(Animal, EAnimalPose::Hidden);
		}
		return;
	}
	if (Animal.Doing == EDoing::HomeWards)
	{
		Walk(Herd, Animal, Group.At, Species.Walk * 2.5f, Seconds, 2);
		Animal.Left -= Seconds;
		if (Animal.Left <= 0 || FVector2D::Distance(Animal.At, Group.At) < 3)
		{
			Next(Herd, Index);
		}
		return;
	}

	Animal.Left -= Seconds;
	if (Animal.Doing == EDoing::Go)
	{
		Walk(Herd, Animal, Animal.Goal, Species.Walk * Animal.Size, Seconds);
		if (FVector2D::Distance(Animal.At, Animal.Goal) < 0.5 || Animal.StuckFor > 2)
		{
			Animal.Left = 0;
		}
	}
	if (Animal.Left <= 0)
	{
		Animal.StuckFor = 0;
		Next(Herd, Index);
	}
}

void FAnimalCore::Bell(FAnimalHerd& Herd, const FAnimal& Animal, float Seconds)
{
	// swings with the steps, now and then while eating
	const float Speed = float(Animal.Velocity.Size());
	const float Often = Speed > 3 ? 4.f : Speed > 0.3f ? 1.4f : Animal.Pose == EAnimalPose::Graze ? 0.35f : 0.03f;
	if (Rand() < Often * Seconds)
	{
		Say(FName(TEXT("CowBell")), Animal, FMath::Clamp(0.25f + Speed * 0.12f, 0.2f, 1.f));
	}
}

void FAnimalCore::Escapes(FAnimalHerd& Herd, float Seconds)
{
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	if (Herd.bOnRoad)
	{
		// hooted away, led away or frightened, it does not matter how
		bool bAny = false;
		for (const FAnimal& Animal : Herd.Animals)
		{
			bAny = bAny || Animal.bOnRoad;
		}
		if (!bAny)
		{
			Herd.bOnRoad = false;
			Tell(EAnimalNews::OffRoad, Herd, Herd.Animals[0], 0, Herd.LastPlayer < 30);
		}
	}
	if (Group.Area.Num() < 3)
	{
		return;
	}
	int32 Out = 0, Far = 0, First = 0;
	for (int32 i = 0; i < Herd.Animals.Num(); ++i)
	{
		FAnimal& Animal = Herd.Animals[i];
		if (Animal.bOut && !Animal.bOnRoad)
		{
			++Out;
			if (Group.ToFence(Animal.At) > Data.Rules.EscapeMetres)
			{
				First = i;
				++Far;
			}
		}
	}
	if (!Herd.bEscaped)
	{
		// those on the road belong to it and walk back by themselves
		Herd.OutFor = Far > 0 && Herd.bGap ? Herd.OutFor + Seconds : 0;
		if (Herd.OutFor > Data.Rules.EscapeSeconds)
		{
			Herd.bEscaped = true;
			Tell(EAnimalNews::Escaped, Herd, Herd.Animals[First], 0, Herd.LastPlayer < 60, Out);
		}
	}
	else if (Out == 0)
	{
		Herd.bEscaped = false;
		// whoever brings them back also closes the gate
		Herd.bGap = false;
		Herd.OutFor = 0;
		Kept.Remove(Herd.Group);
		Tell(EAnimalNews::Returned, Herd, Herd.Animals[0], 0, Herd.LastPlayer < 30, Herd.Animals.Num());
	}
}

bool FAnimalCore::OpenFence(const FVector2D& At, float Within)
{
	bool bAny = false;
	for (int32 i = 0; i < Data.Groups.Num(); ++i)
	{
		const FAnimalGroupData& Group = Data.Groups[i];
		FVector2D Fence;
		if (Group.Area.Num() < 3 || Group.ToFence(At, &Fence) > Within)
		{
			continue;
		}
		bAny = true;
		bool bThere = false;
		for (FAnimalHerd& Herd : Herds)
		{
			if (Herd.Group == i)
			{
				Herd.bGap = bThere = true;
				Herd.Gap = Fence;
			}
		}
		if (!bThere)
		{
			FAnimalHerdSave Item;
			if (const FAnimalHerdSave* Old = Kept.Find(i))
			{
				Item = *Old;
			}
			Item.Group = Group.Id;
			Item.bGap = true;
			Item.Gap = Fence;
			Kept.Add(i, Item);
		}
	}
	return bAny;
}

void FAnimalCore::CloseFence(const FVector2D& At, float Within)
{
	for (FAnimalHerd& Herd : Herds)
	{
		if (Herd.bGap && FVector2D::Distance(Herd.Gap, At) < Within)
		{
			Herd.bGap = false;
		}
	}
	TArray<int32> Done;
	for (auto& Pair : Kept)
	{
		if (Pair.Value.bGap && FVector2D::Distance(Pair.Value.Gap, At) < Within)
		{
			Pair.Value.bGap = false;
			if (!Pair.Value.bEscaped && !Pair.Value.bOnRoad)
			{
				Done.Add(Pair.Key);
			}
		}
	}
	for (int32 Group : Done)
	{
		Kept.Remove(Group);
	}
}

bool FAnimalCore::Lead(int32 Id, int64 Mover)
{
	FAnimal* Animal = const_cast<FAnimal*>(Find(Id));
	if (!Animal || !CanBeLed(SpeciesOf(*Animal)) || Animal->Doing == FAnimal::EDoing::Flee || Animal->Doing == FAnimal::EDoing::Tumble || Animal->Doing == FAnimal::EDoing::Jump)
	{
		return false;
	}
	Animal->Leader = Mover;
	Animal->bOnRoad = false;
	Animal->Doing = FAnimal::EDoing::Idle;
	return true;
}

void FAnimalCore::LetGo(int32 Id)
{
	if (FAnimal* Animal = const_cast<FAnimal*>(Find(Id)))
	{
		Animal->Leader = 0;
	}
}

void FAnimalCore::BringHome(int32 Group)
{
	Kept.Remove(Group);
	for (FAnimalHerd& Herd : Herds)
	{
		if (Herd.Group == Group)
		{
			for (FAnimal& Animal : Herd.Animals)
			{
				if (Animal.bOut)
				{
					Animal.At = Data.Groups[Group].PullInside(Animal.At, 2);
					Animal.bOut = Animal.bOnRoad = false;
					Animal.Doing = FAnimal::EDoing::Idle;
					Animal.Velocity = FVector2D::ZeroVector;
				}
			}
			Herd.bGap = false;
		}
	}
}

// --- flocks on the ground and in the air

void FAnimalCore::TickFlock(FAnimalHerd& Herd, float Seconds)
{
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	const FAnimalSpecies& Species = Data.Species[Group.Species];
	if (Herd.Flight == 0)
	{
		// everybody up as soon as one is frightened
		for (const FAnimalMover& Mover : Around)
		{
			const double Speed = Mover.Velocity.Size();
			const float Fear = Mover.bVehicle ? (Speed < 1 ? 0 : Species.FearVehicle * FMath::Clamp(float(Speed) / 6, 0.6f, 2.f)) : Speed > 3 ? Species.FearRunner : Species.FearPerson * (Mover.bQuiet ? 0.5f : 1);
			for (const FAnimal& Animal : Herd.Animals)
			{
				if (FVector2D::Distance(Mover.At, Animal.At) < Fear)
				{
					Herd.Flight = -1;
					Herd.LastPlayer = Mover.bPlayer ? 0 : Herd.LastPlayer;
					break;
				}
			}
		}
		if (Herd.bAway)
		{
			Herd.Flight = -1;
		}
	}
	if (Herd.Flight < 0)
	{
		Herd.Flight = Species.Panic * Rand(1, 1.6f);
		Herd.FlyTo = Group.PullInside(Group.At + Direction(Rand(0, 360)) * double(Group.Radius * Rand(0.3f, 1)), 0);
		for (FAnimal& Animal : Herd.Animals)
		{
			Animal.Doing = FAnimal::EDoing::Fly;
			Animal.Left = Rand(0, 0.5f);
			Set(Animal, EAnimalPose::Fly);
		}
		Say(Species.Alarm, Herd.Animals[0], 0.8f);
	}
	if (Herd.Flight > 0)
	{
		Herd.Flight = Herd.bAway ? 1.f : FMath::Max(Herd.Flight - Seconds, 0.001f);
		const bool bLand = Herd.Flight < 0.01f;
		int32 InAir = 0;
		const float Turn = float(Time) * 50;
		for (FAnimal& Animal : Herd.Animals)
		{
			if (Animal.Doing != FAnimal::EDoing::Fly)
			{
				continue;
			}
			++InAir;
			Animal.Left -= Seconds;
			if (Animal.Left > 0)
			{
				continue;
			}
			const float High = Species.FlyLow + (Species.FlyHigh - Species.FlyLow) * Animal.Tint;
			// circles round the place, or comes down at the new one
			const FVector2D Own = Direction(Animal.Phase * 36) * double(Species.Spread * FMath::Sqrt(float(Herd.Animals.Num())) * (0.3f + Animal.Tint));
			const FVector2D To = bLand ? Herd.FlyTo + Own : Group.At + Direction(Turn + Animal.Phase * 0.6f) * double(Group.Radius + High) + Own * 2;
			const FVector2D Off = To - Animal.At;
			const double Near = Off.Size();
			const float Speed = bLand ? FMath::Clamp(float(Near), 1.f, Species.Run * 0.7f) : Species.Run;
			const FVector2D Wish = Unit(Off) * FMath::Min(double(Speed), Near / FMath::Max(Seconds, 0.001f));
			Animal.Velocity = Animal.Velocity + (Wish - Animal.Velocity) * double(FMath::Min(1.f, Seconds * (bLand ? 5 : 2.5f)));
			Animal.At = Animal.At + Animal.Velocity * double(Seconds);
			Animal.Yaw = TurnTo(Animal.Yaw, Degrees(Animal.Velocity), 500 * Seconds);
			const float Wanted = bLand ? FMath::Min(float(Near) * 0.5f, High) : High;
			Animal.Lift += FMath::Clamp(Wanted - Animal.Lift, -5 * Seconds, 5 * Seconds);
			FindGround(Animal);
			Set(Animal, EAnimalPose::Fly);
			if (Herd.bAway && Animal.PoseTime > 12)
			{
				Set(Animal, EAnimalPose::Hidden);
			}
			else if (bLand && Near < 0.6 && Animal.Lift < 0.4f)
			{
				Animal.Lift = 0;
				Animal.Velocity = FVector2D::ZeroVector;
				Animal.Doing = FAnimal::EDoing::Idle;
				Animal.Left = Rand(0.5f, 4);
				Set(Animal, EAnimalPose::Stand);
			}
		}
		if (bLand && InAir == 0)
		{
			Herd.Flight = 0;
		}
		return;
	}
	// pecks and hops
	for (FAnimal& Animal : Herd.Animals)
	{
		Animal.Left -= Seconds;
		if (Animal.Doing == FAnimal::EDoing::Go)
		{
			Walk(Herd, Animal, Animal.Goal, Species.Walk, Seconds, 0.05f);
		}
		if (Animal.Left <= 0)
		{
			if (Rand() < Species.Graze)
			{
				Animal.Doing = FAnimal::EDoing::Idle;
				Animal.Velocity = FVector2D::ZeroVector;
				Animal.Left = Rand(1, 5);
				Set(Animal, EAnimalPose::Graze);
			}
			else
			{
				Animal.Doing = FAnimal::EDoing::Go;
				Animal.Goal = Group.PullInside(Animal.At + Direction(Rand(0, 360)) * double(Rand(0.3f, 2.5f)), 0);
				Animal.Left = Rand(1, 4);
			}
		}
	}
	// now and then for no reason
	if (Rand() < Seconds / 150)
	{
		Herd.Flight = -1;
	}
}

void FAnimalCore::TickGliders(FAnimalHerd& Herd, float Seconds)
{
	// a path for each one that needs no memory: circles in circles. Swallows sharp and low, buzzards wide and high.
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	const FAnimalSpecies& Species = Data.Species[Group.Species];
	const bool bLarge = Species.Kilograms > 0.3f;
	for (FAnimal& Animal : Herd.Animals)
	{
		const float Radius = Group.Radius * (0.35f + 0.6f * Animal.Tint);
		const float Turn = Species.Walk / Radius;
		const float T = float(Time) * Turn + Animal.Phase;
		const auto Place = [&](float At)
		{
			const FVector2D Big(FMath::Cos(At) * Radius, FMath::Sin(At * (bLarge ? 1.f : 1.3f)) * Radius);
			const FVector2D Small(FMath::Cos(At * 3.1f + Animal.Phase) * Radius, FMath::Sin(At * 2.3f) * Radius);
			return Group.At + Big + Small * (bLarge ? 0.08 : 0.35);
		};
		const FVector2D Old = Animal.At;
		Animal.At = Place(T);
		const FVector2D Ahead = Place(T + Turn * 0.2f) - Animal.At;
		Animal.Velocity = Ahead * 5;
		Animal.Yaw = Degrees(Ahead);
		// leans into the curve
		Animal.Spin = FMath::Clamp(TurnTo(0, Degrees(Ahead) - Degrees(Animal.At - Old), 60), -40.f, 40.f);
		Animal.Lift = Species.FlyLow + (Species.FlyHigh - Species.FlyLow) * (0.5f + 0.5f * FMath::Sin(T * 0.7f + Animal.Phase * 2));
		if (!bLarge || !Animal.bGrounded || Rand() < Seconds)
		{
			const float Before = Animal.Up;
			const bool bKnown = Animal.bGrounded;
			FindGround(Animal);
			// not over every roof up and down
			Animal.Up = bKnown ? Before + (Animal.Up - Before) * FMath::Min(1.f, Seconds * 1.5f) : Animal.Up;
		}
		Set(Animal, bLarge || FMath::Sin(T * 5) > 0.3f ? EAnimalPose::Glide : EAnimalPose::Fly);
		if (Herd.bAway && Animal.PoseTime > 0 && Herd.Distance > 40)
		{
			Set(Animal, EAnimalPose::Hidden);
		}
	}
}

// --- bees

bool FAnimalCore::DisturbBees(const FVector2D& At, float Within, int64 Mover)
{
	bool bAny = false;
	for (FAnimalHerd& Herd : Herds)
	{
		const FAnimalGroupData& Group = Data.Groups[Herd.Group];
		if (Data.Species[Group.Species].Kind == EAnimalKind::Bees && FVector2D::Distance(Group.At, At) < Within + Group.Radius)
		{
			bAny = true;
			if (Herd.Angry <= 0)
			{
				Tell(EAnimalNews::BeesAngry, Herd, Herd.Animals[0], Mover, true);
				Say(Data.Species[Group.Species].Alarm, Herd.Animals[0], 1);
			}
			Herd.Angry = Data.Rules.BeesAngry;
			Herd.LastPlayer = 0;
			Herd.Animals[0].Mover = Mover;
		}
	}
	return bAny;
}

void FAnimalCore::TickBees(FAnimalHerd& Herd, float Seconds)
{
	// every "animal" is one hive with its cloud; only the cloud moves
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	const FAnimalSpecies& Species = Data.Species[Group.Species];
	const FAnimalMover* Who = Herd.Angry > 0 ? FindMover(Herd.Animals[0].Mover) : nullptr;
	if (Herd.Angry > 0)
	{
		Herd.Angry -= Seconds;
		// shut in a car, they give up; children are left alone
		if (!Who || Who->bVehicle || Who->bProtected || Herd.Angry <= 0)
		{
			Tell(EAnimalNews::BeesCalm, Herd, Herd.Animals[0], Herd.Animals[0].Mover, false);
			Herd.Angry = 0;
			Who = nullptr;
		}
	}
	for (int32 i = 0; i < Herd.Animals.Num(); ++i)
	{
		FAnimal& Animal = Herd.Animals[i];
		const FVector2D Own = Group.At + Direction(Group.Flow) * ((i - (Herd.Animals.Num() - 1) * 0.5) * 0.8);
		const FVector2D To = Who && i < 3 ? Who->At + Direction(float(Time) * 90 + i * 120) * 0.6 : Own;
		const FVector2D Off = To - Animal.At;
		const double Distance = Off.Size();
		const double Speed = FMath::Min(double(Who ? Species.Run : Species.Walk), Distance / FMath::Max(Seconds, 0.001f));
		Animal.Velocity = Unit(Off) * Speed;
		Animal.At = Animal.At + Animal.Velocity * double(Seconds);
		Animal.Lift = Who && i < 3 ? 1.5f : 0.6f;
		FindGround(Animal);
		Set(Animal, Who && i < 3 ? EAnimalPose::Charge : EAnimalPose::Fly);
	}
}

// --- lizards and trout

void FAnimalCore::TickSmall(FAnimalHerd& Herd, float Seconds)
{
	const FAnimalGroupData& Group = Data.Groups[Herd.Group];
	const FAnimalSpecies& Species = Data.Species[Group.Species];
	const bool bFish = Species.Kind == EAnimalKind::Fish;
	for (FAnimal& Animal : Herd.Animals)
	{
		const FVector2D Own = Group.PullInside(Group.At + Direction(Animal.Phase * 77) * double(Group.Radius * Animal.Tint), 0);
		if (Animal.Doing != FAnimal::EDoing::Hide && Animal.Doing != FAnimal::EDoing::Flee)
		{
			for (const FAnimalMover& Mover : Around)
			{
				const double Speed = Mover.Velocity.Size();
				const float Fear = Mover.bVehicle ? (Speed < 1 ? 0 : Species.FearVehicle) : Speed > 3 ? Species.FearRunner : Species.FearPerson * (Mover.bQuiet ? 0.4f : 1);
				if (FVector2D::Distance(Mover.At, Animal.At) < Fear)
				{
					Animal.Doing = FAnimal::EDoing::Flee;
					Animal.Left = Rand(0.4f, 0.9f);
					Animal.Goal = Animal.At + Unit(Animal.At - Mover.At) * 1.5;
					Say(Species.Alarm, Animal, 0.3f);
					break;
				}
			}
		}
		if (Animal.Doing == FAnimal::EDoing::Flee)
		{
			// also after a bang: a dash, then gone
			Animal.Left = FMath::Min(Animal.Left, 1.f) - Seconds;
			const FVector2D Off = Animal.Goal - Animal.At;
			Animal.Velocity = Off.Size() < 3 ? Unit(Off) * double(Species.Run) : Direction(Animal.Yaw) * double(Species.Run);
			Animal.At = Group.PullInside(Animal.At + Animal.Velocity * double(Seconds), 0);
			Animal.Yaw = Degrees(Animal.Velocity);
			Set(Animal, bFish ? EAnimalPose::Swim : EAnimalPose::Run);
			if (Animal.Left <= 0)
			{
				Animal.Velocity = FVector2D::ZeroVector;
				Animal.Doing = FAnimal::EDoing::Hide;
				Animal.Left = Species.Panic * Rand(0.6f, 1.6f);
				Set(Animal, EAnimalPose::Hidden);
			}
			continue;
		}
		if (Animal.Doing == FAnimal::EDoing::Hide || Herd.bAway)
		{
			Animal.Left -= Seconds;
			Set(Animal, EAnimalPose::Hidden);
			if (Animal.Left <= 0 && !Herd.bAway)
			{
				Animal.Doing = FAnimal::EDoing::Idle;
				Animal.At = Own;
				FindGround(Animal);
				Set(Animal, bFish ? EAnimalPose::Swim : EAnimalPose::Stand);
			}
			continue;
		}
		if (bFish)
		{
			// stands in the current with its head upstream
			const float T = float(Time) * 0.5f + Animal.Phase;
			const FVector2D Down = Direction(Group.Flow);
			const FVector2D To = Own + Down * double(FMath::Sin(T) * 0.4f) + Left90(Down) * double(FMath::Sin(T * 1.7f) * 0.15f);
			Animal.Velocity = (To - Animal.At) * 0.8;
			Animal.At = Animal.At + Animal.Velocity * double(FMath::Min(Seconds, 1.f));
			Animal.Yaw = Group.Flow + 180 + FMath::Sin(T * 3) * 8;
			Set(Animal, EAnimalPose::Swim);
		}
		else
		{
			Animal.Velocity = FVector2D::ZeroVector;
			Set(Animal, EAnimalPose::Stand);
		}
	}
}
