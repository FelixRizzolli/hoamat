#include "HoamatMoney.h"

#include "TaskJson.h"

using namespace TaskJson;

namespace
{
	constexpr int32 BookLength = 60;
	const FName RepairId = TEXT("vehicle_repair");

	int32 CentsOf(const FJsonObject& From, const TCHAR* Field, float Default = 0)
	{
		return FMath::RoundToInt32(Number(From, Field, Default) * 100);
	}
}

bool FHoamatMoney::Read(const FString& Json, TArray<FString>& Problems)
{
	const FObject Root = Parse(Json);
	if (!Root.IsValid())
	{
		Problems.Add(TEXT("economy: not readable as JSON"));
		return false;
	}
	Prices.Reset();
	Perks.Reset();
	Repairs.Reset();
	StartCents = CentsOf(*Root, TEXT("start_euro"));
	DebtShare = FMath::Clamp(Number(*Root, TEXT("debt_share"), 0.5f), 0.f, 0.9f);
	if (const FObject Found = Object(*Root, TEXT("prices")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FPrice Price;
			Price.Id = FName(*Entry.Key);
			Price.Kind = Name(From, TEXT("kind"));
			Price.Name = Text(From);
			Price.Cents = CentsOf(From, TEXT("euro"));
			if (Price.Cents < 0)
			{
				Problems.Add(TEXT("economy: price below zero: ") + Price.Id.ToString());
			}
			Prices.Add(Price.Id, Price);
		}
	}
	if (const FObject Found = Object(*Root, TEXT("perks")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FPerk Perk;
			Perk.Id = FName(*Entry.Key);
			Perk.Name = Text(From);
			Perk.Frees = Name(From, TEXT("frees"));
			Perk.Times = Int(From, TEXT("times"));
			Perk.Days = Number(From, TEXT("days"));
			Perk.Vehicle = Name(From, TEXT("vehicle"));
			Perks.Add(Perk.Id, Perk);
		}
	}
	if (const FObject Found = Object(*Root, TEXT("repairs")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FRepairPrice Price;
			Price.Full = CentsOf(From, TEXT("full"), 2000);
			Price.Pane = CentsOf(From, TEXT("pane"), 120);
			Price.Tyre = CentsOf(From, TEXT("tyre"), 90);
			Price.Part = CentsOf(From, TEXT("part"), 250);
			if (Entry.Key == TEXT("any"))
			{
				AnyRepair = Price;
			}
			else
			{
				Repairs.Add(FName(*Entry.Key), Price);
			}
		}
	}
	Reset();
	return true;
}

void FHoamatMoney::Reset()
{
	Cents = StartCents;
	Owed = 0;
	Owned.Reset();
	Book.Reset();
}

void FHoamatMoney::Note(FName Why, int32 Amount)
{
	Cents += Amount;
	if (Book.Num() >= BookLength)
	{
		Book.RemoveAt(0);
	}
	FMoneyEntry Entry;
	Entry.Why = Why;
	Entry.Cents = Amount;
	Entry.Minute = Minute;
	Book.Add(Entry);
	if (OnChanged)
	{
		OnChanged(Why, Amount);
	}
}

void FHoamatMoney::Earn(FName Why, int32 Amount)
{
	if (Amount <= 0)
	{
		return;
	}
	Note(Why, Amount);
	const int32 Part = int32(FMath::Min(Owed, int64(float(Amount) * DebtShare)));
	if (Part > 0)
	{
		Owed -= Part;
		Note(TEXT("debt"), -Part);
	}
}

bool FHoamatMoney::Spend(FName Why, int32 Amount)
{
	if (Amount < 0 || int64(Amount) > Cents)
	{
		return false;
	}
	if (Amount > 0)
	{
		Note(Why, -Amount);
	}
	return true;
}

void FHoamatMoney::Charge(FName Why, int32 Amount)
{
	const int32 Now = int32(FMath::Min(int64(FMath::Max(0, Amount)), Cents));
	Owed += FMath::Max(0, Amount) - Now;
	if (Now > 0)
	{
		Note(Why, -Now);
	}
}

void FHoamatMoney::PayDebt()
{
	const int32 Now = int32(FMath::Min(Owed, Cents));
	if (Now > 0)
	{
		Owed -= Now;
		Note(TEXT("debt"), -Now);
	}
}

const FHoamatMoney::FOwned* FHoamatMoney::FindPerk(FName Id) const
{
	for (const FOwned& One : Owned)
	{
		if (One.Id == Id && (One.Until < 0 || One.Until > Minute))
		{
			return &One;
		}
	}
	return nullptr;
}

const FHoamatMoney::FOwned* FHoamatMoney::Freeing(const FPrice& Price) const
{
	for (const FOwned& One : Owned)
	{
		const FPerk* Perk = Perks.Find(One.Id);
		if (Perk && !Perk->Frees.IsNone() && (Perk->Frees == Price.Id || Perk->Frees == Price.Kind) && (One.Until < 0 || One.Until > Minute))
		{
			return &One;
		}
	}
	return nullptr;
}

int32 FHoamatMoney::PriceNow(FName Id) const
{
	const FPrice* Price = Prices.Find(Id);
	return !Price || Freeing(*Price) ? 0 : Price->Cents;
}

bool FHoamatMoney::Buy(FName Id, float Count)
{
	const FPrice* Price = Prices.Find(Id);
	if (!Price || Count <= 0)
	{
		return false;
	}
	if (const FOwned* Free = Freeing(*Price))
	{
		return UsePerk(FName(Free->Id));
	}
	return Spend(Id, FMath::RoundToInt32(float(Price->Cents) * Count));
}

int32 FHoamatMoney::RepairCost(FName Vehicle, float DamagePercent, int32 Panes, int32 Tyres, int32 LostParts) const
{
	const FRepairPrice* Found = Repairs.Find(Vehicle);
	const FRepairPrice& Price = Found ? *Found : AnyRepair;
	return FMath::RoundToInt32(float(Price.Full) * FMath::Clamp(DamagePercent, 0.f, 100.f) / 100) + Panes * Price.Pane + Tyres * Price.Tyre + LostParts * Price.Part;
}

bool FHoamatMoney::PayRepair(FName Vehicle, float DamagePercent, int32 Panes, int32 Tyres, int32 LostParts)
{
	const int32 Cost = RepairCost(Vehicle, DamagePercent, Panes, Tyres, LostParts);
	if (Cost <= 0)
	{
		return true;
	}
	FPrice Price;
	Price.Id = RepairId;
	if (const FOwned* Free = Freeing(Price))
	{
		return UsePerk(FName(Free->Id));
	}
	return Spend(RepairId, Cost);
}

void FHoamatMoney::AddPerk(FName Id)
{
	const FPerk* Perk = Perks.Find(Id);
	if (!Perk)
	{
		return;
	}
	for (FOwned& One : Owned)
	{
		if (One.Id == Id)
		{
			One.Left += Perk->Times;
			One.Until = Perk->Days > 0 ? FMath::Max(One.Until, Minute) + int64(Perk->Days * 1440) : -1;
			return;
		}
	}
	FOwned One;
	One.Id = Id;
	One.Left = Perk->Times;
	One.Until = Perk->Days > 0 ? Minute + int64(Perk->Days * 1440) : -1;
	Owned.Add(One);
}

bool FHoamatMoney::UsePerk(FName Id)
{
	if (!FindPerk(Id))
	{
		return false;
	}
	for (int32 i = 0; i < Owned.Num(); ++i)
	{
		if (Owned[i].Id == Id)
		{
			if (Perks.Find(Id)->Times > 0 && --Owned[i].Left <= 0)
			{
				Owned.RemoveAt(i);
			}
			return true;
		}
	}
	return false;
}

bool FHoamatMoney::Lose(FName Perk)
{
	for (int32 i = 0; i < Owned.Num(); ++i)
	{
		if (Owned[i].Id == Perk)
		{
			Owned.RemoveAt(i);
			return true;
		}
	}
	return false;
}

TArray<FName> FHoamatMoney::OwnedPerks() const
{
	TArray<FName> Out;
	for (const FOwned& One : Owned)
	{
		if (One.Until < 0 || One.Until > Minute)
		{
			Out.Add(One.Id);
		}
	}
	return Out;
}

void FHoamatMoney::Save(FJsonObject& Out) const
{
	Out.SetNumberField(TEXT("cents"), double(Cents));
	Out.SetNumberField(TEXT("owed"), double(Owed));
	FValues Have, Lines;
	for (const FOwned& One : Owned)
	{
		const FObject To = MakeShared<FJsonObject>();
		SetName(*To, TEXT("id"), One.Id);
		To->SetNumberField(TEXT("left"), One.Left);
		To->SetNumberField(TEXT("until"), double(One.Until));
		Have.Add(Value(To));
	}
	for (const FMoneyEntry& Entry : Book)
	{
		const FObject To = MakeShared<FJsonObject>();
		SetName(*To, TEXT("why"), Entry.Why);
		To->SetNumberField(TEXT("cents"), Entry.Cents);
		To->SetNumberField(TEXT("minute"), double(Entry.Minute));
		Lines.Add(Value(To));
	}
	Out.SetArrayField(TEXT("perks"), Have);
	Out.SetArrayField(TEXT("book"), Lines);
}

void FHoamatMoney::Load(const FJsonObject* In)
{
	Reset();
	if (!In)
	{
		return;
	}
	Cents = int64(Double(*In, TEXT("cents"), double(StartCents)));
	Owed = int64(Double(*In, TEXT("owed")));
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("perks")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FOwned One;
		One.Id = Name(From, TEXT("id"));
		One.Left = Int(From, TEXT("left"));
		One.Until = int64(Double(From, TEXT("until"), -1));
		if (Perks.Contains(One.Id))
		{
			Owned.Add(One);
		}
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("book")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FMoneyEntry One;
		One.Why = Name(From, TEXT("why"));
		One.Cents = Int(From, TEXT("cents"));
		One.Minute = int64(Double(From, TEXT("minute")));
		Book.Add(One);
	}
}
