#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatInteractor.generated.h"

class AHoamatPerson;
class UHoamatInteractable;
class UHoamatRide;

/** What the player can do right now, for the screen */
struct HOAMATPLAYER_API FHoamatPrompt
{
	/** Name of the input action: IA_Use or IA_Vehicle */
	FName Action;
	FText Verb;
	FText Subject;
	/** 0 to 1 while the key is held, -1 if a press is enough */
	float Held = -1;
	FVector Where = FVector::ZeroVector;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FHoamatRead, const FText& /*Title*/, const FText& /*Text*/);

/** Finds what a person looks at or stands next to, and uses it */
UCLASS()
class HOAMATPLAYER_API UHoamatInteractor : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Press and release of the key */
	void Press();
	void Release();

	/** Sits down on a seat, and stands up again */
	bool SitOn(UHoamatInteractable* Seat);
	void StandUp();
	bool IsSitting() const { return Seat.IsValid(); }
	UHoamatInteractable* GetSeat() const { return Seat.Get(); }

	UHoamatInteractable* GetTarget() const { return Target.Get(); }

	/** Prompts of this moment: the thing in view and the vehicle nearby */
	TArray<FHoamatPrompt> GetPrompts() const;

	/** What is in the pockets */
	UPROPERTY(BlueprintReadOnly, Category = "Interactor")
	TMap<FName, int32> Items;

	/** A sign was read */
	FHoamatRead OnRead;

	void Update(float DeltaSeconds);

private:
	TWeakObjectPtr<UHoamatInteractable> Target;
	TWeakObjectPtr<UHoamatRide> Ride;
	/** A loose thing to carry, if there is nothing to use */
	TWeakObjectPtr<class UPrimitiveComponent> Loose;
	TWeakObjectPtr<UHoamatInteractable> Seat;
	float SearchTime = 0;
	float HeldTime = -1;
	float SitAlpha = 0;
	bool bStanding = false;
	FTransform Before;

	AHoamatPerson* Person() const;
	void Search();
	void UpdateSitting(float DeltaSeconds);
};
