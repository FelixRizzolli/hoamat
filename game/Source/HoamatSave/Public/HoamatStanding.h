#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HoamatStanding.generated.h"

/** The block "standing" of a save */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatStandingState
{
	GENERATED_BODY()

	/** Attention of the police. Whole numbers are the steps, 0 is none. */
	UPROPERTY(BlueprintReadWrite, Category = "Standing")
	float Attention = 0;

	/** Where the police last saw the player */
	UPROPERTY(BlueprintReadWrite, Category = "Standing")
	FVector LastSeen = FVector::ZeroVector;

	/** Seconds since then */
	UPROPERTY(BlueprintReadWrite, Category = "Standing")
	float HiddenFor = 0;

	/** Vehicles the police look for, by asset name */
	UPROPERTY(BlueprintReadWrite, Category = "Standing")
	TArray<FName> WantedVehicles;

	/** -1 hated to 1 loved, by group: a village, the farmers, the police. A missing group is at 0. */
	UPROPERTY(BlueprintReadWrite, Category = "Standing")
	TMap<FName, float> Reputation;

	/** How often the player did what, by offence */
	UPROPERTY(BlueprintReadWrite, Category = "Standing")
	TMap<FName, int32> Offences;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatAttentionChanged, int32, Step, int32, OldStep);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatReputationChanged, FName, Group, float, Value);

/**
 * Police attention and reputation: keeps them, tells the others and saves them. When they rise and fall is
 * decided by the systems for police and people.
 */
UCLASS()
class HOAMATSAVE_API UHoamatStandingSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UHoamatStandingSubsystem* Get(const UObject* WorldContext);

	static constexpr int32 MaxAttention = 5;

	UFUNCTION(BlueprintPure, Category = "Standing")
	const FHoamatStandingState& GetState() const { return State; }

	/** Step to show, 0 to 5 */
	UFUNCTION(BlueprintPure, Category = "Standing")
	int32 GetAttentionStep() const { return FMath::FloorToInt32(State.Attention); }

	UFUNCTION(BlueprintCallable, Category = "Standing")
	void SetAttention(float Value);

	/** The police see the player now, or have not for some seconds */
	UFUNCTION(BlueprintCallable, Category = "Standing")
	void SetSeen(FVector Location, float HiddenFor);

	UFUNCTION(BlueprintCallable, Category = "Standing")
	void SetVehicleWanted(FName Vehicle, bool bWanted);

	UFUNCTION(BlueprintPure, Category = "Standing")
	float GetReputation(FName Group) const { return State.Reputation.FindRef(Group); }

	UFUNCTION(BlueprintCallable, Category = "Standing")
	void AddReputation(FName Group, float Change);

	UFUNCTION(BlueprintCallable, Category = "Standing")
	void CountOffence(FName Offence);

	UPROPERTY(BlueprintAssignable, Category = "Standing")
	FHoamatAttentionChanged OnAttentionChanged;

	UPROPERTY(BlueprintAssignable, Category = "Standing")
	FHoamatReputationChanged OnReputationChanged;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	FHoamatStandingState State;
};
