#include "HoamatDestructionGame.h"

int64 IHoamatDestructionGame::MakeId(FName Kind, const FVector& BuiltAt) const
{
	// to 10 cm, like the damage list of HoamatSave
	const FString Text = Kind.ToString().ToLower();
	const uint32 Place = HashCombine(HashCombine(GetTypeHash(FMath::RoundToInt64(BuiltAt.X / 10)), GetTypeHash(FMath::RoundToInt64(BuiltAt.Y / 10))), GetTypeHash(FMath::RoundToInt64(BuiltAt.Z / 10)));
	return int64((uint64(FCrc::StrCrc32(*Text)) << 32) | Place);
}

void IHoamatDestructionGame::Remember(int64 Id, const FVector& Place, uint8 Stage, float Yaw, bool bCrew)
{
	FKnown& One = Known.FindOrAdd(Id);
	One.Stage = Stage;
	One.Yaw = Yaw;
}

bool IHoamatDestructionGame::Recall(int64 Id, uint8& Stage, float& Yaw) const
{
	const FKnown* One = Known.Find(Id);
	if (One)
	{
		Stage = One->Stage;
		Yaw = One->Yaw;
	}
	return One != nullptr;
}

void IHoamatDestructionGame::Forget(int64 Id)
{
	Known.Remove(Id);
}
