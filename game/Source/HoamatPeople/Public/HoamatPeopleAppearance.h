#pragma once

#include "CoreMinimal.h"
#include "HoamatPeopleData.h"

/**
 * How a person should look, in the words of the character creator (Content/Hoamat/Characters/Catalog/*.json):
 * plain ids and values, which the glue copies into FHoamatLook. So this module needs nothing of HoamatCharacter,
 * and the characters are made in one place only.
 */
struct HOAMATPEOPLE_API FPeopleAppearance
{
	/** False if there is no base body for this person yet: the creator only has adults. Never shrink an adult into a child. */
	bool bHasBody = false;
	/** UHoamatCharacterData::Id, Man or Woman */
	FName Base;
	TMap<FName, float> Sliders;
	TMap<FName, FName> Choices;
	TMap<FName, FLinearColor> Colours;

	/** Always the same body, face and hair for the same person; age follows the date, warm clothes the weather */
	static FPeopleAppearance Of(const FPeoplePerson& Person, const FDateTime& Date, const FPeopleWeather& Weather);

	static constexpr int32 YoungestBody = 16;
};
