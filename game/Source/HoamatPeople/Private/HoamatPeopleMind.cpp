#include "HoamatPeopleMind.h"

#include "HoamatPeopleData.h"

namespace
{
	constexpr int32 MaxMemories = 24;
	/** Share of a personal opinion that goes round in the town */
	constexpr float TownShare = 0.1f;
	/** Share of an opinion that close relatives and friends take over per day */
	constexpr float GossipShare = 0.15f;
	constexpr int32 MostDeeds = 256;
	constexpr int32 DeedDays = 60;
	/** The same deed within these minutes and cm is one */
	constexpr int32 SameDeedMinutes = 10;
	constexpr float SameDeedDistance = 10000;
	constexpr float Angry = -30;
	constexpr float Calm = -10;

	float Clamped(float Opinion)
	{
		return FMath::Clamp(Opinion, -100.f, 100.f);
	}
}

void FPeopleMind::Reset(const FPeopleData& InData)
{
	Data = &InData;
	Flags.Reset();
	Hooks.Reset();
	Talks.Reset();
	Done.Reset();
	Persons.Reset();
	Persons.SetNum(Data->Persons.Num());
	for (int32 i = 0; i < Persons.Num(); ++i)
	{
		Persons[i].Person = Data->Persons[i].Id;
	}
	Towns.Init(0, Data->Towns.Num());
}

int32 FPeopleMind::Remembers(int32 Person, FName What, int32 Since) const
{
	const FHoamatPersonMemory* Memory = Persons[Person].Memories.FindByPredicate([What](const FHoamatPersonMemory& M) { return M.What == What; });
	return Memory && Memory->Minute >= Since ? Memory->Count : 0;
}

void FPeopleMind::Remember(int32 Person, FName What, int32 Minute)
{
	TArray<FHoamatPersonMemory>& Memories = Persons[Person].Memories;
	FHoamatPersonMemory* Memory = Memories.FindByPredicate([What](const FHoamatPersonMemory& M) { return M.What == What; });
	if (!Memory)
	{
		if (Memories.Num() >= MaxMemories)
		{
			int32 Oldest = 0;
			for (int32 i = 1; i < Memories.Num(); ++i)
			{
				Oldest = Memories[i].Minute < Memories[Oldest].Minute ? i : Oldest;
			}
			Memories.RemoveAt(Oldest);
		}
		Memory = &Memories.AddDefaulted_GetRef();
		Memory->What = What;
	}
	Memory->Minute = Minute;
	++Memory->Count;
}

void FPeopleMind::Judge(int32 Person, float Change)
{
	FHoamatPersonState& State = Persons[Person];
	State.Opinion = Clamped(State.Opinion + Change);
	State.Worst = FMath::Min(State.Worst, State.Opinion);
	JudgeTown(Data->Persons[Person].Town, Change * TownShare);
}

void FPeopleMind::JudgeTown(int32 Town, float Change)
{
	if (Towns.IsValidIndex(Town))
	{
		Towns[Town] = Clamped(Towns[Town] + Change);
	}
}

void FPeopleMind::NextDay(int32 Minute)
{
	// everybody hears the opinions of the evening, so the order of the persons does not matter
	TArray<float> Heard;
	Heard.Init(0, Persons.Num());
	for (int32 i = 0; i < Persons.Num(); ++i)
	{
		if (FMath::Abs(Persons[i].Opinion) < 5)
		{
			continue;
		}
		for (const FPeopleRelation& Relation : Data->Persons[i].Relations)
		{
			if (Relation.Closeness > 0.4f && FMath::Abs(Persons[Relation.Other].Opinion) < FMath::Abs(Persons[i].Opinion))
			{
				Heard[Relation.Other] += (Persons[i].Opinion - Persons[Relation.Other].Opinion) * GossipShare * Relation.Closeness;
			}
		}
	}
	for (int32 i = 0; i < Persons.Num(); ++i)
	{
		FHoamatPersonState& State = Persons[i];
		State.Opinion = Clamped(State.Opinion + FMath::Clamp(Heard[i], -15.f, 15.f));
		State.Worst = FMath::Min(State.Worst, State.Opinion);
		const float Forgiving = Data->Persons[i].Traits[PeopleWords::Forgiving];
		State.Opinion = State.Opinion < 0 ? FMath::Min(0.f, State.Opinion + 1 + 6 * Forgiving) : FMath::Max(0.f, State.Opinion - 0.3f);
	}
	for (float& Town : Towns)
	{
		Town *= 0.95f;
	}
}

bool FPeopleMind::TakeForgiveness(int32 Person)
{
	FHoamatPersonState& State = Persons[Person];
	if (State.Worst > Angry || State.Opinion < Calm)
	{
		return false;
	}
	State.Worst = State.Opinion;
	return true;
}

void FPeopleMind::NoteDeed(FName What, const FVector& Location, FName Person, int32 Minute, bool bSeen)
{
	if (What.IsNone())
	{
		return;
	}
	for (int32 i = Done.Num() - 1; i >= 0 && Done[i].Minute > Minute - SameDeedMinutes; --i)
	{
		FHoamatDeed& Old = Done[i];
		if (Old.What == What && Old.Person == Person && FVector::DistSquared2D(Old.Location, Location) < FMath::Square(SameDeedDistance))
		{
			Old.Minute = FMath::Max(Old.Minute, Minute);
			Old.bSeen |= bSeen;
			++Old.Count;
			return;
		}
	}
	Done.RemoveAll([Minute](const FHoamatDeed& Old) { return Old.Minute < Minute - DeedDays * PeopleCalendar::MinutesPerDay; });
	if (Done.Num() >= MostDeeds)
	{
		Done.RemoveAt(0);
	}
	FHoamatDeed New;
	New.What = What;
	New.Location = Location;
	New.Person = Person;
	New.FirstMinute = New.Minute = Minute;
	New.bSeen = bSeen;
	double Nearest = MAX_dbl;
	for (const FPeoplePlace& Place : Data->Places)
	{
		const double Distance = FVector2D::DistSquared(Place.Pos, FVector2D(Location));
		if (Distance < Nearest)
		{
			Nearest = Distance;
			New.Place = Place.Id;
			New.Town = Place.Town;
		}
	}
	Done.Add(New);
	OnDeed.Broadcast(New);
}

const FHoamatDeed* FPeopleMind::FindDeed(FName What, int32 Since, bool bOnlySeen) const
{
	const int32 Index = Done.FindLastByPredicate([&](const FHoamatDeed& D) { return D.What == What && D.Minute >= Since && (D.bSeen || !bOnlySeen); });
	return Index >= 0 ? &Done[Index] : nullptr;
}

FName FPeopleMind::HookState(FName Hook) const
{
	if (const FName* State = Hooks.Find(Hook))
	{
		return *State;
	}
	const int32 Index = Data->FindHook(Hook);
	return Index >= 0 ? Data->Hooks[Index].State : FName();
}

bool FPeopleMind::SetHook(FName Hook, FName State)
{
	const int32 Index = Data->FindHook(Hook);
	if (Index < 0 || !Data->Hooks[Index].States.Contains(State))
	{
		UE_LOG(LogHoamatPeople, Warning, TEXT("No hook %s with state %s"), *Hook.ToString(), *State.ToString());
		return false;
	}
	const FName Old = HookState(Hook);
	if (Old != State)
	{
		Hooks.Add(Hook, State);
		OnHookChanged.Broadcast(Hook, Old, State);
	}
	return true;
}

FName FPeopleMind::TalkKey(int32 Person, FName Dialogue) const
{
	return FName(*(Data->Persons[Person].Id.ToString() + TEXT("/") + Dialogue.ToString()));
}

int32 FPeopleMind::LastTalk(int32 Person, FName Dialogue) const
{
	const int32* Day = Talks.Find(TalkKey(Person, Dialogue));
	return Day ? *Day : INDEX_NONE;
}

void FPeopleMind::NoteTalk(int32 Person, FName Dialogue, int32 Day)
{
	Talks.Add(TalkKey(Person, Dialogue), Day);
}

void FPeopleMind::Save(FHoamatPeopleState& Out) const
{
	Out.Persons.Reset();
	for (const FHoamatPersonState& State : Persons)
	{
		if (State.bMet || State.Memories.Num() > 0 || State.Opinion != 0)
		{
			Out.Persons.Add(State);
		}
	}
	Out.Towns.Reset();
	for (int32 i = 0; i < Towns.Num(); ++i)
	{
		Out.Towns.Add(Data->Towns[i], Towns[i]);
	}
	Out.Flags = Flags;
	Out.Hooks = Hooks;
	Out.Talks = Talks;
	Out.Deeds = Done;
}

void FPeopleMind::Load(const FHoamatPeopleState& In)
{
	Reset(*Data);
	for (const FHoamatPersonState& State : In.Persons)
	{
		const int32 Person = Data->FindPerson(State.Person);
		if (Person >= 0)
		{
			Persons[Person] = State;
		}
	}
	for (int32 i = 0; i < Towns.Num(); ++i)
	{
		const float* Opinion = In.Towns.Find(Data->Towns[i]);
		Towns[i] = Opinion ? *Opinion : 0;
	}
	Flags = In.Flags;
	Talks = In.Talks;
	Done = In.Deeds;
	for (const TPair<FName, FName>& Hook : In.Hooks)
	{
		const int32 Index = Data->FindHook(Hook.Key);
		if (Index >= 0 && Data->Hooks[Index].States.Contains(Hook.Value))
		{
			Hooks.Add(Hook);
		}
	}
}
