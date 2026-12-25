#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HoamatRescueCore.h"
#include "HoamatRescueStage.generated.h"

class UInstancedStaticMeshComponent;

/** Drives boxes instead of the vehicles of HoamatTraffic, straight on */
class FRescueStandIn : public IRescueWorld
{
public:
	virtual int32 Drive(const FRescueOrder& Order) override;
	virtual void Redirect(int32 Vehicle, const FRescueOrder& Order) override;
	virtual FRescueVehicle Vehicle(int32 Vehicle) const override;
	virtual void Leave(int32 Vehicle) override;
	virtual void CallVolunteers(const FVector& Station) override { Sirens += 1; }
	virtual float Hour() const override { return 18; }
	virtual bool Patient(const FVector& At, float Radius, FVector& Out) const override;
	virtual void Carried(const FVector& At, bool bGone) override { bLies = false; Gone += bGone ? 1 : 0; }
	virtual FVector Player() const override { return PlayerAt; }
	void Move(float Seconds);

	struct FCar
	{
		int32 Id = 0;
		FName Kind;
		FVector At, Goal, Home;
		bool bLeaves = false;
	};
	TArray<FCar> Cars;
	FVector PatientAt = FVector::ZeroVector, PlayerAt = FVector::ZeroVector;
	bool bLies = false;
	int32 Sirens = 0, Gone = 0, Left = 0, Last = 0;
};

/** With -HoamatRescueStage=<folder> on the command line of a game: a fence burns, the engine comes; then the ambulance. Takes pictures. */
UCLASS(NotPlaceable, Transient)
class AHoamatRescueStage : public AActor
{
	GENERATED_BODY()

public:
	AHoamatRescueStage();
	void Play(const FString& Folder);
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	/** Ground and what can burn, also for the test */
	void Build();

private:
	void Block(const FVector& At, const FVector& Size, const FLinearColor& Colour);
	void DrawCars();
	void Shoot(const TCHAR* Name);

	FRescueStandIn Game;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Blocks;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> CarBlocks;
	UPROPERTY()
	TObjectPtr<AActor> Camera;
	FString Out;
	bool bPlaying = false;
	float Clock = 0, SinceShot = 0;
	int32 Part = 0, Unit = 0;
	TArray<float> Costs;
};
