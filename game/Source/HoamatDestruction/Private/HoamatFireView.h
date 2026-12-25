#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatFireView.generated.h"

class UHoamatFireSubsystem;
class UInstancedStaticMeshComponent;
class UPointLightComponent;

/** Flames, smoke and embers as a fixed number of planes, and a few lights. Ticks the fire. */
UCLASS(NotPlaceable, Transient)
class AHoamatFireView : public AActor
{
	GENERATED_BODY()

public:
	AHoamatFireView();
	void Init(UHoamatFireSubsystem& InFire);
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FPuff
	{
		/** cm */
		FVector At = FVector::ZeroVector, Speed = FVector::ZeroVector;
		float Age = 0, Life = 0, Size = 1, Turn = 0, Strength = 1;
	};
	/** One kind of planes in one component */
	struct FLayer
	{
		TArray<FPuff> Puffs;
		int32 Next = 0;
		int32 Alive = 0;
	};
	enum { Flame, Smoke, Ember, NumLayers };

	void Throw(int32 Layer, const FVector& At, const FVector& Speed, float Life, float Size, float Strength);
	void Feed(float DeltaSeconds);
	void Move(float DeltaSeconds);
	void Shine();

	UPROPERTY()
	TObjectPtr<UHoamatFireSubsystem> Fire;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Planes;
	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> Lights;
	FLayer Layers[NumLayers];
	/** Parts of a puff that are still owed, by layer */
	float Owed[NumLayers] = {};
	FVector Wind = FVector::ZeroVector;
	FRandomStream Dice;
	float Time = 0;
};
