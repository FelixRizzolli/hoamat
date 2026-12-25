#include "HoamatPeopleData.h"
#include "HoamatPeopleMind.h"

namespace
{
	/** Both ends count; a range whose end is before its start goes over the end of the year or the day */
	bool InRange(int32 Value, int32 From, int32 To)
	{
		return From <= To ? Value >= From && Value <= To : Value >= From || Value <= To;
	}

	bool Bit(uint8 Bits, int32 Index)
	{
		return Bits == 0 || (Bits & (1 << Index)) != 0;
	}

	bool Inside(const TOptional<FFloatInterval>& Range, float Value)
	{
		return !Range || (Value >= Range->Min && Value <= Range->Max);
	}
}

bool FPeopleCondition::Test(const FPeopleContext& C) const
{
	if (bAlways)
	{
		return true;
	}

	// the day
	if (!Bit(Weekdays, C.Weekday) || !Bit(Seasons, C.Season) || !Bit(Weathers, int32(C.Weather.Kind))
		|| (DateFrom >= 0 && !InRange(C.MonthDay, DateFrom, DateTo))
		|| (Holiday >= 0 && (Holiday == 1) != C.bPublicHoliday)
		|| !Inside(Temperature, C.Weather.Temperature)
		|| (TimeFrom >= 0 && !InRange(C.Minute, TimeFrom, TimeTo)))
	{
		return false;
	}
	if (Holidays.Num() > 0 && !Holidays.ContainsByPredicate([&C](FName Id) { return C.Holidays.Contains(Id); }))
	{
		return false;
	}

	// the person
	if (const FPeoplePerson* P = C.Person)
	{
		if ((Persons.Num() > 0 && !Persons.Contains(P->Id))
			|| (Jobs.Num() > 0 && !(P->Job >= 0 && Jobs.Contains(C.Data->Jobs[P->Job].Id)))
			|| (Towns.Num() > 0 && !(P->Town >= 0 && Towns.Contains(C.Data->Towns[P->Town])))
			|| (Native.Num() > 0 && !Native.Contains(P->MotherTongue))
			|| (Age && !Inside(Age, P->AgeOn(C.Date))))
		{
			return false;
		}
		for (const TPair<int32, FFloatInterval>& Trait : Traits)
		{
			if (P->Traits[Trait.Key] < Trait.Value.Min || P->Traits[Trait.Key] > Trait.Value.Max)
			{
				return false;
			}
		}
		if (Speaks.Num() > 0 && !Speaks.ContainsByPredicate([P](EPeopleLanguage L) { return P->Languages[int32(L)] >= 2; }))
		{
			return false;
		}
	}
	else if (Persons.Num() > 0 || Jobs.Num() > 0 || Towns.Num() > 0 || Native.Num() > 0 || Age || Traits.Num() > 0)
	{
		return false;
	}

	// what goes on
	if (Places.Num() > 0 && !(C.Place >= 0 && (Places.Contains(C.Data->Places[C.Place].Id) || Places.Contains(C.Data->Places[C.Place].Kind))))
	{
		return false;
	}
	if (Doing.Num() > 0)
	{
		const FPeopleActivity* Activity = C.Activity >= 0 ? &C.Data->Activities[C.Activity] : nullptr;
		if (!Activity || !Doing.ContainsByPredicate([Activity](FName Id) { return Activity->Id == Id || Activity->Tags.Contains(Id); }))
		{
			return false;
		}
	}
	if (Partner.Num() > 0 && !Partner.Contains(C.Partner))
	{
		return false;
	}

	// what the person and the game remember
	const bool bAsksMind = Met >= 0 || Opinion || TownOpinion || !Remembers.IsNone() || Flags.Num() > 0 || Hooks.Num() > 0;
	if (bAsksMind)
	{
		const FPeopleMind* Mind = C.Mind;
		if (!Mind || C.PersonIndex < 0
			|| (Met >= 0 && Mind->HasMet(C.PersonIndex) != (Met == 1))
			|| !Inside(Opinion, Mind->OpinionOf(C.PersonIndex))
			|| (TownOpinion && !Inside(TownOpinion, Mind->TownOpinion(C.Person->Town)))
			|| (!Remembers.IsNone() && Mind->Remembers(C.PersonIndex, Remembers, (C.Day - RememberDays) * PeopleCalendar::MinutesPerDay + C.Minute) < RememberMin))
		{
			return false;
		}
		for (const TPair<FName, FString>& Flag : Flags)
		{
			const FString* Value = Mind->Flags.Find(Flag.Key);
			// an empty value only asks whether the flag is set at all
			if (!Value || (Flag.Value.IsEmpty() ? *Value == TEXT("false") : *Value != Flag.Value))
			{
				return false;
			}
		}
		for (const TPair<FName, TArray<FName>>& Hook : Hooks)
		{
			if (!Hook.Value.Contains(Mind->HookState(Hook.Key)))
			{
				return false;
			}
		}
	}

	if (Any.Num() > 0 && !Any.ContainsByPredicate([&C](const FPeopleCondition& Other) { return Other.Test(C); }))
	{
		return false;
	}
	return !Not.ContainsByPredicate([&C](const FPeopleCondition& Other) { return Other.Test(C); });
}
