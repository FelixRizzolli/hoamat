#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "HoamatInteractable.generated.h"

class AHoamatPerson;
class UHoamatInteractable;

/** What using a thing does */
UENUM(BlueprintType)
enum class EHoamatUse : uint8
{
	/** Only tells OnUsed; for talking and everything that other modules do */
	Event,
	/** Turns or slides what is attached to the component */
	Door,
	/** Sits down at the component, looking along its X axis */
	Sit,
	/** Shows the text */
	Read,
	/** Puts it into the pocket and removes the actor */
	Take,
};

/** One kind of thing, from Content/Hoamat/Player/interactions.json */
USTRUCT(BlueprintType)
struct HOAMATPLAYER_API FHoamatUseKind
{
	GENERATED_BODY()

	UPROPERTY() EHoamatUse Use = EHoamatUse::Event;
	/** Keys of texts.csv: what the key does, and the opposite for something open or in use */
	UPROPERTY() FString Verb;
	UPROPERTY() FString VerbBack;
	/** Seconds to hold the key, 0 for a press */
	UPROPERTY() float HoldSeconds = 0;
	/** Greatest distance from the person's chest, cm */
	UPROPERTY() float Reach = 170;
	/** Doors: degrees around the Z axis, or way along the X axis of the component in cm */
	UPROPERTY() float OpenTurn = 0;
	UPROPERTY() float OpenSlide = 0;
	UPROPERTY() float Seconds = 0.9f;
	/** Doors that swing both ways open away from the person */
	UPROPERTY() bool bBothWays = false;
	/** Closes itself after this time, 0 never */
	UPROPERTY() float CloseAfter = 0;
	/** Pose while sitting, from player.json */
	UPROPERTY() FName Stance = TEXT("sitBench");
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FHoamatUsed, UHoamatInteractable& /*Thing*/, AHoamatPerson& /*By*/);

/**
 * Makes something usable. Put it where the hand or the look goes: at a door it is the hinge and carries
 * the door leaf, at a bench it is the middle of the seat, pointing to where one looks.
 */
UCLASS(ClassGroup = Hoamat, meta = (BlueprintSpawnableComponent))
class HOAMATPLAYER_API UHoamatInteractable : public USceneComponent
{
	GENERATED_BODY()

public:
	UHoamatInteractable();

	/** Entry of interactions.json, for example door, benchSeat, sign */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	FName Kind;

	/** Name of the thing, shown behind the verb. Empty shows the verb alone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	FText Subject;

	/** What the key does, instead of the word of the kind */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	FText Verb;

	/** Seconds to hold the key, instead of those of the kind; below 0 the kind says it */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	float HoldSeconds = -1;

	/** Text of a sign */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	FText Reading;

	/** Things to take: which one, and how many */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	FName Item;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	int32 Count = 1;

	/** Place to point at, seen from the component; a door handle, for example */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	FVector Point = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	bool bEnabled = true;

	/** Set before it starts for things that move around, such as people */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Use")
	bool bMoves = false;

	FHoamatUsed OnUsed;

	const FHoamatUseKind& GetKind() const;
	FVector GetPoint() const { return GetComponentTransform().TransformPosition(Point); }
	FText GetVerb() const;
	float GetHoldSeconds() const { return HoldSeconds >= 0 ? HoldSeconds : GetKind().HoldSeconds; }

	/** Does what the kind says and tells OnUsed */
	void Use(AHoamatPerson& By);

	// Doors. The state is worth saving; see SetOpen.
	UFUNCTION(BlueprintPure, Category = "Use")
	bool IsOpen() const { return Target != 0; }
	/** -1 to 1, 0 is closed. At once skips the movement, for loading. */
	void SetOpen(float Wanted, bool bAtOnce);
	float GetOpen() const { return Open; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function) override;

	/** Set by UHoamatPlayerWorld */
	FIntPoint Cell = FIntPoint::ZeroValue;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	FTransform Closed;
	float Open = 0;
	float Target = 0;
	float OpenTime = 0;
	TWeakObjectPtr<AHoamatPerson> User;

	void MoveDoor(float To);
};
