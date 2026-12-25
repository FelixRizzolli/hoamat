#pragma once

#include "CoreMinimal.h"
#include "HoamatCharacterPart.h"
#include "HoamatClothesData.h"
#include "HoamatClothesPart.generated.h"

class USkeletalMeshComponent;

/** Dresses a character: one mesh per slot, following body pose and shape */
UCLASS()
class HOAMATCHARACTER_API UHoamatClothesPart : public UHoamatCharacterPart
{
	GENERATED_BODY()

public:
	/** After the parts that shape the body */
	virtual int32 GetOrder() const override { return 100; }

	virtual void Build(AHoamatCharacter& Character) override;
	virtual void Apply(AHoamatCharacter& Character, const FHoamatLook& Look) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UHoamatClothesData> Data;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USkeletalMeshComponent>> Slots;

	/** Slot to what it shows */
	UPROPERTY(Transient)
	TMap<FName, FName> Worn;

	FName HatShown;

	const FHoamatGarment* Wanted(const AHoamatCharacter& Character, const FHoamatLook& Look, FName Slot) const;
	bool Tucked(const AHoamatCharacter& Character) const;
	void Colour(const AHoamatCharacter& Character, const FHoamatLook& Look, FName Slot, USkeletalMeshComponent* Mesh) const;
};
