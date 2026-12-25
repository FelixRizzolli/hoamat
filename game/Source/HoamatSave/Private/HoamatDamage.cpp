#include "HoamatDamage.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Hash/xxhash.h"
#include "HoamatProgress.h"
#include "HoamatSaveLog.h"
#include "HoamatSaveSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Base64.h"

namespace
{
	const FName DamageBlock = TEXT("damage");

	/** One entry in the packed text. Change the version of the block when changing this. */
	struct FPacked
	{
		int64 Id;
		/** In cm, the map is a few hundred km wide at most */
		int32 X;
		int32 Y;
		int32 Z;
		/** Seconds, -1 for never */
		int32 RepairAt;
		uint16 Yaw;
		uint8 Stage;
		uint8 Unused;
		uint32 Unused2;
	};
	static_assert(sizeof(FPacked) == 32, "Stored as it is in memory");
}

UHoamatDamageSubsystem* UHoamatDamageSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* Instance = UGameplayStatics::GetGameInstance(WorldContext);
	return Instance ? Instance->GetSubsystem<UHoamatDamageSubsystem>() : nullptr;
}

int64 UHoamatDamageSubsystem::MakeId(FName Kind, FVector BuiltAt)
{
	const FTCHARToUTF8 Name(*Kind.ToString().ToLower());
	const int64 Place[] = { FMath::RoundToInt64(BuiltAt.X / 10), FMath::RoundToInt64(BuiltAt.Y / 10), FMath::RoundToInt64(BuiltAt.Z / 10) };
	FXxHash64Builder Hash;
	Hash.Update(Name.Get(), Name.Length());
	Hash.Update(Place, sizeof(Place));
	return int64(Hash.Finalize().Hash);
}

FString UHoamatDamageSubsystem::Pack(const TMap<int64, FHoamatBroken>& Things)
{
	TArray<FPacked> Out;
	Out.Reserve(Things.Num());
	for (const TPair<int64, FHoamatBroken>& Pair : Things)
	{
		const FHoamatBroken& Thing = Pair.Value;
		FPacked& Packed = Out.AddZeroed_GetRef();
		Packed.Id = Thing.Id;
		Packed.X = FMath::RoundToInt32(Thing.Location.X);
		Packed.Y = FMath::RoundToInt32(Thing.Location.Y);
		Packed.Z = FMath::RoundToInt32(Thing.Location.Z);
		Packed.RepairAt = Thing.RepairAt < 0 ? -1 : FMath::CeilToInt32(Thing.RepairAt);
		Packed.Yaw = FRotator::CompressAxisToShort(Thing.Yaw);
		Packed.Stage = Thing.Stage;
	}
	return FBase64::Encode(reinterpret_cast<const uint8*>(Out.GetData()), Out.Num() * sizeof(FPacked));
}

bool UHoamatDamageSubsystem::Unpack(const FString& Text, TMap<int64, FHoamatBroken>& Out)
{
	TArray<uint8> Bytes;
	Out.Reset();
	if (!FBase64::Decode(Text, Bytes) || Bytes.Num() % sizeof(FPacked) != 0)
	{
		return false;
	}
	const int32 Count = Bytes.Num() / sizeof(FPacked);
	Out.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		FPacked Packed;
		FMemory::Memcpy(&Packed, Bytes.GetData() + i * sizeof(FPacked), sizeof(FPacked));
		FHoamatBroken& Thing = Out.Add(Packed.Id);
		Thing.Id = Packed.Id;
		Thing.Location = FVector(Packed.X, Packed.Y, Packed.Z);
		Thing.RepairAt = Packed.RepairAt;
		Thing.Yaw = FRotator::DecompressAxisFromShort(Packed.Yaw);
		Thing.Stage = Packed.Stage;
	}
	return true;
}

void UHoamatDamageSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHoamatProgressSubsystem>();

	const TSharedRef<FJsonObject> Json = HoamatData::Load(TEXT("save.json"));
	double Metres = 0;
	if (Json->TryGetNumberField(TEXT("repairDistanceMetres"), Metres))
	{
		RepairDistance = Metres * 100;
	}
	Json->TryGetNumberField(TEXT("maxBrokenThings"), MaxThings);
	MaxThings = FMath::Max(MaxThings, 1);

	FHoamatBlock Data;
	Data.Capture = [this](FJsonObject& Out)
	{
		Out.SetStringField(TEXT("things"), Pack(Things));
		return true;
	};
	Data.Restore = [this](const FJsonObject* In, int32)
	{
		FString Text;
		Things.Reset();
		if (In && In->TryGetStringField(TEXT("things"), Text) && !Unpack(Text, Things))
		{
			UE_LOG(LogHoamatSave, Error, TEXT("The list of broken things is unreadable"));
		}
		OnReloaded.Broadcast();
	};
	GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->RegisterBlock(DamageBlock, MoveTemp(Data));
}

void UHoamatDamageSubsystem::Deinitialize()
{
	if (UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>())
	{
		Save->UnregisterBlock(DamageBlock);
	}
	Super::Deinitialize();
}

TStatId UHoamatDamageSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatDamageSubsystem, STATGROUP_Tickables);
}

void UHoamatDamageSubsystem::Break(int64 Id, FVector Location, uint8 Stage, float Yaw, float RepairAfter)
{
	if (Stage == 0)
	{
		Repair(Id);
		return;
	}
	if (Things.Num() >= MaxThings && !Things.Contains(Id))
	{
		// the one that would be repaired next makes room
		const FHoamatBroken* First = nullptr;
		for (const TPair<int64, FHoamatBroken>& Pair : Things)
		{
			if (Pair.Value.RepairAt >= 0 && (!First || Pair.Value.RepairAt < First->RepairAt))
			{
				First = &Pair.Value;
			}
		}
		Repair(First ? First->Id : Things.CreateConstIterator().Key());
	}
	const double Now = GetGameInstance()->GetSubsystem<UHoamatProgressSubsystem>()->GetState().PlaytimeSeconds;
	FHoamatBroken Thing;
	Thing.Id = Id;
	Thing.Location = Location;
	Thing.Stage = Stage;
	Thing.Yaw = Yaw;
	Thing.RepairAt = RepairAfter < 0 ? -1 : Now + RepairAfter;
	Things.Add(Id, Thing);
	OnChanged.Broadcast(Thing);
}

void UHoamatDamageSubsystem::Repair(int64 Id)
{
	FHoamatBroken Thing;
	if (Things.RemoveAndCopyValue(Id, Thing))
	{
		Thing.Stage = 0;
		OnChanged.Broadcast(Thing);
	}
}

TArray<FHoamatBroken> UHoamatDamageSubsystem::FindNear(FVector Location, float Radius) const
{
	TArray<FHoamatBroken> Out;
	for (const TPair<int64, FHoamatBroken>& Pair : Things)
	{
		if (FVector::DistSquared2D(Pair.Value.Location, Location) <= FMath::Square(double(Radius)))
		{
			Out.Add(Pair.Value);
		}
	}
	return Out;
}

void UHoamatDamageSubsystem::Tick(float DeltaSeconds)
{
	Age += DeltaSeconds;
	if (Age < 1)
	{
		return;
	}
	Age = 0;
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController(GetWorld());
	if (!Player || GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->IsLoading())
	{
		return;
	}
	FVector Eye;
	FRotator View;
	Player->GetPlayerViewPoint(Eye, View);
	const double Now = GetGameInstance()->GetSubsystem<UHoamatProgressSubsystem>()->GetState().PlaytimeSeconds;
	TArray<int64> Due;
	for (const TPair<int64, FHoamatBroken>& Pair : Things)
	{
		if (Pair.Value.RepairAt >= 0 && Pair.Value.RepairAt <= Now && FVector::Dist2D(Pair.Value.Location, Eye) > RepairDistance)
		{
			Due.Add(Pair.Key);
		}
	}
	for (const int64 Id : Due)
	{
		Repair(Id);
	}
}
