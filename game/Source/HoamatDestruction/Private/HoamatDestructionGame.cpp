#include "HoamatDestructionGame.h"

#include "Hash/xxhash.h"

int64 IHoamatDestructionGame::MakeId(FName Kind, const FVector& BuiltAt) const
{
	// the same number as UHoamatDamageSubsystem::MakeId: things may be added before the saved game is connected
	const FTCHARToUTF8 Name(*Kind.ToString().ToLower());
	const int64 Place[] = { FMath::RoundToInt64(BuiltAt.X / 10), FMath::RoundToInt64(BuiltAt.Y / 10), FMath::RoundToInt64(BuiltAt.Z / 10) };
	FXxHash64Builder Hash;
	Hash.Update(Name.Get(), Name.Length());
	Hash.Update(Place, sizeof(Place));
	return int64(Hash.Finalize().Hash);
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
