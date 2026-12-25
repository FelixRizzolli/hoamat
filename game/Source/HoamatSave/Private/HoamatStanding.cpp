#include "HoamatStanding.h"

#include "Engine/GameInstance.h"
#include "HoamatSaveSubsystem.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const FName StandingBlock = TEXT("standing");
}

UHoamatStandingSubsystem* UHoamatStandingSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* Instance = UGameplayStatics::GetGameInstance(WorldContext);
	return Instance ? Instance->GetSubsystem<UHoamatStandingSubsystem>() : nullptr;
}

void UHoamatStandingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHoamatSaveSubsystem>();
	GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->RegisterStruct<FHoamatStandingState>(StandingBlock, 1,
		[this] { return State; },
		[this](const FHoamatStandingState* In, int32)
		{
			const int32 Old = GetAttentionStep();
			State = In ? *In : FHoamatStandingState();
			State.Attention = FMath::Clamp(State.Attention, 0.f, float(MaxAttention));
			if (GetAttentionStep() != Old)
			{
				OnAttentionChanged.Broadcast(GetAttentionStep(), Old);
			}
		});
}

void UHoamatStandingSubsystem::Deinitialize()
{
	if (UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>())
	{
		Save->UnregisterBlock(StandingBlock);
	}
	Super::Deinitialize();
}

void UHoamatStandingSubsystem::SetAttention(float Value)
{
	const int32 Old = GetAttentionStep();
	State.Attention = FMath::Clamp(Value, 0.f, float(MaxAttention));
	if (State.Attention == 0)
	{
		State.WantedVehicles.Reset();
	}
	if (GetAttentionStep() != Old)
	{
		OnAttentionChanged.Broadcast(GetAttentionStep(), Old);
	}
}

void UHoamatStandingSubsystem::SetSeen(FVector Location, float HiddenFor)
{
	if (HiddenFor <= 0)
	{
		State.LastSeen = Location;
	}
	State.HiddenFor = FMath::Max(HiddenFor, 0.f);
}

void UHoamatStandingSubsystem::SetVehicleWanted(FName Vehicle, bool bWanted)
{
	if (bWanted)
	{
		State.WantedVehicles.AddUnique(Vehicle);
	}
	else
	{
		State.WantedVehicles.Remove(Vehicle);
	}
}

void UHoamatStandingSubsystem::AddReputation(FName Group, float Change)
{
	float& Value = State.Reputation.FindOrAdd(Group);
	Value = FMath::Clamp(Value + Change, -1.f, 1.f);
	OnReputationChanged.Broadcast(Group, Value);
}

void UHoamatStandingSubsystem::CountOffence(FName Offence)
{
	++State.Offences.FindOrAdd(Offence);
}
