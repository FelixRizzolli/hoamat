#pragma once

#include "CoreMinimal.h"
#include "HoamatCharacterPart.h"
#include "HoamatHairData.h"
#include "HoamatHairPart.generated.h"

class UGroomComponent;
class UMaterialInstanceDynamic;
struct FStreamableHandle;

/** Head hair, beard, brows, lashes and fuzz of a character */
UCLASS()
class HOAMATCHARACTER_API UHoamatHairPart : public UHoamatCharacterPart
{
	GENERATED_BODY()

public:
	/** The hair of a character, null before BeginPlay */
	static UHoamatHairPart* Of(const AHoamatCharacter& Character);

	/**
	 * Hides hair under a hat: none, cap or brim. Call it when the hat changes, for example from the clothes.
	 * The same can be stored in the look as the choice "hair_hat".
	 */
	void SetHat(AHoamatCharacter& Character, FName Hat);

	/** True while a chosen groom is still being loaded in the background */
	bool IsLoading() const;

	virtual void Build(AHoamatCharacter& Character) override;
	virtual void Apply(AHoamatCharacter& Character, const FHoamatLook& Look) override;
	virtual void Tick(AHoamatCharacter& Character, float DeltaSeconds) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UHoamatHairData> Data;

	/** One per slot, in the order of the slot names */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UGroomComponent>> Grooms;

	struct FSlot
	{
		/** What is wanted, none for nothing */
		FName Wanted;
		/** What the component shows */
		FName Shown;
		TSharedPtr<FStreamableHandle> Loading;
		TSharedPtr<FStreamableHandle> Loaded;
	};
	TArray<FSlot> Slots;

	FName Hat;
	FName HatOverride;
	bool bHatOn = false;
	int32 ResetFrames = 0;
	/** Nothing has been shown on this face yet, so the first hair is waited for */
	bool bFirst = true;
	TMap<FName, float> Shape;

	void Choose(int32 Slot, FName Id);
	void Show(AHoamatCharacter& Character, int32 Slot);
	void Colour(const AHoamatCharacter& Character, const FHoamatLook& Look, int32 Slot);
	void WearHat(AHoamatCharacter& Character);
	bool IsReady(int32 Slot) const;
	void Finish(int32 Slot);
	void TakeOffHat();
	void PlaceHat(AHoamatCharacter& Character);
};
