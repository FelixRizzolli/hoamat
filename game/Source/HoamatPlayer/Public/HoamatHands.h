#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HoamatHands.generated.h"

class AHoamatPerson;
class UAnimSequence;
class UPrimitiveComponent;
struct FHoamatBodyInput;

/**
 * Fists, shoving, and carrying and throwing light things. What is hit gets the engine's point damage, so
 * that other modules can break, dent or topple their things without knowing this one.
 */
UCLASS()
class HOAMATPLAYER_API UHoamatHands : public UActorComponent
{
	GENERATED_BODY()

public:
	/** One blow; more of them in a row alternate the hands */
	UFUNCTION(BlueprintCallable, Category = "Hands")
	bool Punch();

	/** Pushes away what is in front, with both hands */
	UFUNCTION(BlueprintCallable, Category = "Hands")
	bool Shove();

	/** Reaches forward without hitting anything */
	void Reach() { ShoveTime = 0; bShoveDone = true; }

	/** A loose thing in front that is light and small enough to carry */
	UPrimitiveComponent* FindLoose() const;

	UFUNCTION(BlueprintCallable, Category = "Hands")
	bool PickUp(UPrimitiveComponent* Thing);

	/** Puts the thing down in front. False if there is no room for it. */
	UFUNCTION(BlueprintCallable, Category = "Hands")
	bool PutDown();

	/** Throws where the person looks. Strength 0 to 1. */
	UFUNCTION(BlueprintCallable, Category = "Hands")
	bool Throw(float Strength);

	/** Lets the thing fall, for example when the person falls */
	void Drop();

	UPrimitiveComponent* GetCarried() const { return Carried.Get(); }
	bool IsBusy() const { return Clip != nullptr; }

	/** Loads and measures the clips */
	void Load(TArray<TObjectPtr<UObject>>& Keep);
	void Update(float DeltaSeconds);
	/** Adds arms and blows to the pose of this frame */
	void Pose(FHoamatBodyInput& Out) const;

private:
	struct FBlow
	{
		const UAnimSequence* Clip = nullptr;
		/** When the hand is furthest in front */
		float HitTime = 0.3f;
	};
	TArray<FBlow> Blows;
	const UAnimSequence* Clip = nullptr;
	float ClipTime = 0;
	float HitTime = 0;
	bool bHitDone = false;
	int32 Next = 0;
	float SinceBlow = 10;
	bool bAgain = false;

	/** Seconds since the shove started, negative without one */
	float ShoveTime = -1;
	bool bShoveDone = false;

	TWeakObjectPtr<UPrimitiveComponent> Carried;
	TWeakObjectPtr<AActor> CarriedActor;
	FVector HalfSize = FVector::ZeroVector;
	float CarriedMass = 0;
	float Raised = 0;
	FName OldProfile;
	/** From the middle of the thing to its origin, in the turn it is carried in */
	FVector Origin = FVector::ZeroVector;

	AHoamatPerson* Person() const;
	bool IsFree() const;
	FVector CarryPlace() const;
	void Strike(bool bShove);
	UPrimitiveComponent* LetLoose();
};
