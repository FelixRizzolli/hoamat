#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatRescueView.generated.h"

class UHoamatRescueSubsystem;
class UInstancedStaticMeshComponent;
struct FRescuePerson;

/** Simple figures of the crews until HoamatPeople has bodies for them, hoses, stretcher and water. Ticks the module. */
UCLASS(NotPlaceable, Transient)
class AHoamatRescueView : public AActor
{
	GENERATED_BODY()

public:
	AHoamatRescueView();
	void Init(UHoamatRescueSubsystem& InRescue);
	virtual void Tick(float DeltaSeconds) override;
	/** Off, as soon as somebody else shows the people */
	bool bFigures = true;

private:
	enum { Box, Tube, Ball, Drops, NumLayers };
	struct FDrop
	{
		/** cm */
		FVector At = FVector::ZeroVector, Speed = FVector::ZeroVector;
		float Age = 0, Life = 0;
	};

	void Draw(int32 Layer, const FTransform& Transform, const FLinearColor& Colour);
	/** From one point to another, cm */
	void Limb(const FVector& From, const FVector& To, float Thick, const FLinearColor& Colour);
	void DrawPerson(const FRescuePerson& Person, int32 Seed);
	/** Throws water so that it comes down at To */
	void Spray(const FVector& From, const FVector& To, float PerSecond, float DeltaSeconds);

	UPROPERTY()
	TObjectPtr<UHoamatRescueSubsystem> Rescue;
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Meshes;
	TArray<FTransform> Places[NumLayers];
	TArray<FLinearColor> Colours[NumLayers];
	int32 Shown[NumLayers] = {};
	TArray<FDrop> Water;
	int32 NextDrop = 0;
	FRandomStream Dice;
	float Time = 0, Owed = 0;
};
