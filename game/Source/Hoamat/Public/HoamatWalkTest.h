#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatPersonBody.h"
#include "HoamatWalkTest.generated.h"

class AHoamatPerson;
class AHoamatPlayerController;
class AHoamatVehicle;
class UHoamatInteractable;
class UHoamatPlayerControls;
class UHoamatRide;

/** The smallest body for a person: a second mesh that takes over the pose and remembers what it was told */
UCLASS()
class HOAMAT_API AHoamatWalkTestBody : public AActor, public IHoamatPersonBody
{
	GENERATED_BODY()

public:
	AHoamatWalkTestBody();

	virtual void ShowPerson(const AHoamatPerson& Person, const FHoamatPersonMotion& Motion) override;

	UPROPERTY()
	TObjectPtr<class USkeletalMeshComponent> Mesh;

	FHoamatPersonMotion Last;
	int32 Calls = 0;
};

/**
 * Tests everything a person does on a course that is built in code. Started by tools\test-walking.ps1
 * as game mode of an empty level; presses keys like a player and writes the results to a file.
 */
UCLASS()
class HOAMAT_API AHoamatWalkTest : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHoamatWalkTest();

	virtual void BeginPlay() override;
	virtual void RestartPlayer(AController* Player) override;
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FCase
	{
		FString Name;
		TFunction<void()> Start;
		/** Called every frame with the seconds since the start; true when finished */
		TFunction<bool(float)> Step;
		float Limit = 20;
	};

	struct FShot
	{
		FString Name;
		FVector From;
		FVector To;
		int32 Frame = 0;
	};

	TArray<FCase> Cases;
	TArray<FShot> Shots;
	int32 Current = -1;
	float Time = 0;
	int32 Failures = 0;
	FString Report;
	FString Folder;
	FString Only;
	bool bLook = false;
	TSet<FName> Pressed;

	/** Values a case remembers between its frames */
	TMap<FName, double> Memo;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> Spawned;

	AHoamatPlayerController* Keys() const;
	UHoamatPlayerControls* Controls() const;
	AHoamatPerson* Me() const;

	void Key(FName Name, bool bDown);
	void Tap(FName Name);
	void ReleaseAll();
	void Look(float Yaw, float Pitch = -10);
	void Put(const FVector& Feet, float Yaw);

	void Log(const FString& Text);
	void Check(const FString& What, bool bGood, const FString& Value);
	/** Takes a picture from a place seen from the person */
	void Shot(const FString& Name, const FVector& From, const FVector& To = FVector(0, 0, 95));
	bool UpdateShots();

	/** A box with its middle at the given place. The name decides what kind of ground it is. */
	AActor* Box(const FString& Name, const FVector& Middle, const FVector& Size, const FRotator& Turn = FRotator::ZeroRotator, float Mass = 0, const FLinearColor& Colour = FLinearColor(0.35f, 0.35f, 0.36f));
	AHoamatVehicle* Vehicle(const TCHAR* Name, const FVector& Ground, float Yaw);
	AHoamatPerson* Other(const FVector& Feet, float Yaw);
	UHoamatInteractable* Thing(FName Kind, const FVector& Place, float Yaw);

	void BuildWorld();
	void AddGaitCases();
	void AddGroundCases();
	void AddClimbCases();
	void AddReactionCases();
	void AddRideCases();
	void AddUseCases();
	void AddFightCases();
	void AddOtherCases();
	/** On a real map: gets out of a car on the road, walks along it and into the meadow */
	void AddMapCases();
	void Finish();
};
