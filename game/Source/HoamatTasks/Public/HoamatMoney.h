#pragma once

#include "CoreMinimal.h"
#include "HoamatTaskData.h"

struct HOAMATTASKS_API FPrice
{
	FName Id;
	/** food fuel service vehicle clothes tool */
	FName Kind;
	FTaskText Name;
	int32 Cents = 0;
};

/** What a job brings besides money */
struct HOAMATTASKS_API FPerk
{
	FName Id;
	FTaskText Name;
	/** This price or kind of price is free. None: only a thing to own. */
	FName Frees;
	/** So often. 0: as long as Days last. */
	int32 Times = 0;
	float Days = 0;
	/** The player owns this vehicle from now on */
	FName Vehicle;
};

/** What a repair costs, by vehicle */
struct HOAMATTASKS_API FRepairPrice
{
	/** For the whole vehicle at 100 percent damage */
	int32 Full = 200000;
	int32 Pane = 12000, Tyre = 9000, Part = 25000;
};

struct HOAMATTASKS_API FMoneyEntry
{
	FName Why;
	int32 Cents = 0;
	int64 Minute = 0;
};

/** The purse of the player. Cents, so that nothing is lost by rounding. */
class HOAMATTASKS_API FHoamatMoney
{
public:
	/** Reads economy.json and starts with the balance of a new game */
	bool Read(const FString& Json, TArray<FString>& Problems);
	void Reset();

	int64 Balance() const { return Cents; }
	/** What is still owed from fines and bills. A part of everything earned goes there first. */
	int64 Debt() const { return Owed; }

	void Earn(FName Why, int32 Amount);
	/** False and nothing happens if there is not enough */
	bool Spend(FName Why, int32 Amount);
	/** Has to be paid in any case; what is missing becomes debt */
	void Charge(FName Why, int32 Amount);
	void PayDebt();

	const FPrice* Price(FName Id) const { return Prices.Find(Id); }
	/** With perks: 0 if it is free now */
	int32 PriceNow(FName Id) const;
	/** Count for litres and the like */
	bool Buy(FName Id, float Count = 1);

	int32 RepairCost(FName Vehicle, float DamagePercent, int32 Panes = 0, int32 Tyres = 0, int32 LostParts = 0) const;
	bool PayRepair(FName Vehicle, float DamagePercent, int32 Panes = 0, int32 Tyres = 0, int32 LostParts = 0);

	void AddPerk(FName Id);
	bool HasPerk(FName Id) const { return FindPerk(Id) != nullptr; }
	/** Uses it once; false if there is none */
	bool UsePerk(FName Id);
	const FPerk* PerkInfo(FName Id) const { return Perks.Find(Id); }
	TArray<FName> OwnedPerks() const;
	/** The police take these away */
	bool Lose(FName Perk);

	const TArray<FMoneyEntry>& Entries() const { return Book; }

	void SetTime(int64 InMinute) { Minute = InMinute; }

	/** Called after every change: why and how much */
	TFunction<void(FName, int32)> OnChanged;

	void Save(FJsonObject& Out) const;
	/** Null starts from the beginning */
	void Load(const FJsonObject* In);

	const TMap<FName, FPrice>& AllPrices() const { return Prices; }

private:
	struct FOwned
	{
		FName Id;
		int32 Left = 0;
		/** Below zero: for ever */
		int64 Until = -1;
	};

	int64 Cents = 0, Owed = 0, Minute = 0;
	int32 StartCents = 0;
	float DebtShare = 0.5f;
	TMap<FName, FPrice> Prices;
	TMap<FName, FPerk> Perks;
	TMap<FName, FRepairPrice> Repairs;
	FRepairPrice AnyRepair;
	TArray<FOwned> Owned;
	TArray<FMoneyEntry> Book;

	void Note(FName Why, int32 Amount);
	const FOwned* FindPerk(FName Id) const;
	/** Perk that makes this price free now */
	const FOwned* Freeing(const FPrice& Price) const;
};
