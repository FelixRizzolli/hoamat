#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "HoamatBreakStage.generated.h"

class UBoxComponent;
class UHoamatDestructionSubsystem;
class UInstancedStaticMeshComponent;

/** A box that drives straight on with the force of its tyres: a tractor or a car for the tests, without the physics of vehicles */
UCLASS(NotPlaceable, Transient)
class AHoamatBreakDummy : public APawn
{
	GENERATED_BODY()

public:
	AHoamatBreakDummy();
	void Init(const FVector& Size, float Mass, const FLinearColor& Colour);
	virtual void Tick(float DeltaSeconds) override;
	float Kmh() const;

	/** Wanted speed in km/h, 0: rolls out */
	float Speed = 0;
	/** 0: no engine, only the speed it has */
	float Kilonewtons = 0;
	/** Degrees, the direction it was started in */
	float Course = 0;
	/** Of its middle on its springs, cm */
	float Height = 0;

	UPROPERTY()
	TObjectPtr<UBoxComponent> Body;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Look;
};

/**
 * A piece of a village from stand-ins, built in code, for tests and pictures: vineyard, net orchard, street, house, walls.
 * With -HoamatBreakStage on the command line of a game it plays the scenes, takes pictures and measures.
 */
UCLASS(NotPlaceable, Transient)
class AHoamatBreakStage : public AActor
{
	GENERATED_BODY()

public:
	AHoamatBreakStage();

	void BuildGround();
	/** Rows of vines along x, the first one at y = 0. Returns the number of things. */
	int32 BuildVines(int32 Rows, double Length, const FVector& At, FName Kind, FName EndKind, double Between);
	void BuildVillage(const FVector& At);
	void BuildHouse(const FVector& At);
	AHoamatBreakDummy* Drive(const FVector& From, float Yaw, float Kmh, bool bTractor);

	void PlayScenes(const FString& Folder);
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FPicture
	{
		float At = 0;
		FString Name;
		FVector Eye, Look;
		TFunction<void()> Before;
	};
	UHoamatDestructionSubsystem* Break() const;
	void Block(const FVector& At, const FVector& Size, const FLinearColor& Colour, bool bSolid = true, float Yaw = 0, int32 Shape = 0);

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Blocks;
	UPROPERTY()
	TObjectPtr<AActor> Camera;

	TArray<FPicture> Pictures;
	FString Out;
	float Clock = 0, Shot = 0;
	int32 Next = 0;
	bool bPlaying = false;
	/** Frames of the current scene */
	TArray<float> Costs, Frames;
	int32 MostActive = 0;
};
