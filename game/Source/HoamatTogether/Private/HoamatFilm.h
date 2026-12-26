#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatFilm.generated.h"

class ACameraActor;
class AHoamatVehicle;
class FJsonObject;

/**
 * Films moving shots in the running game, one picture per frame: -HoamatFilm=<plan.json>. The plan and all its fields are
 * described in docs/film.md. Only there when the command line asks for it.
 */
UCLASS()
class UHoamatFilm : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return Phase != EPhase::Over; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual TStatId GetStatId() const override;

private:
	enum class EPhase : uint8 { Begin, Ground, Settle, LeadIn, Film, Written, Over };

	/** The plan as it was read */
	TSharedPtr<FJsonObject> Plan, Shot;
	FString Out;
	EPhase Phase = EPhase::Begin;
	int32 Index = -1;
	int32 Frame = 0;
	/** Seconds of the world in this phase, and when it began on the clock of the wall */
	float Clock = 0;
	double Since = 0;
	/** On the wheels of the car of the player: how the camera has followed so far */
	FVector Followed = FVector::ZeroVector;
	float FollowedYaw = 0;
	float Steered = 0;
	int32 Animal = INDEX_NONE;
	TWeakObjectPtr<ACameraActor> Camera;
	TArray<FString> Times;

	void Go(EPhase To);
	void Next();
	void Enter();
	bool PlaceCar();
	void Drive(float DeltaSeconds);
	void Aim(float Part, float DeltaSeconds, bool bCut);
	FVector FindAnimal(FName Species, const TArray<FVector>& Eyes);
	void HidePeople() const;
	AHoamatVehicle* Car() const;
	bool Ground(const FVector& Metres, FVector& To) const;
	double Number(const TCHAR* Name, double Otherwise) const;
	bool Flag(const TCHAR* Name) const;
	TArray<FVector> Points(const TCHAR* Name) const;
};
