#pragma once

#include "CoreMinimal.h"

/**
 * What the player can change, read from game/Content/Hoamat/Characters/Catalog/*.json. The interface is
 * built from this list alone, and every value is stored in FHoamatLook under the id of its entry:
 *   slider  Look.Sliders[id]
 *   choice  Look.Choices[id] = id of the option
 *   colour  Look.Colours[id]
 * An id that is missing in the look has its default.
 */
enum class EHoamatEntry : uint8 { Slider, Choice, Colour };

struct HOAMATCHARACTER_API FHoamatOption
{
	FName Id;
	/** Language code to text */
	TMap<FString, FString> Label;
	/** Person ids this option exists for, empty for all */
	TArray<FName> People;
	/** Colour of a swatch in the interface, if it has one */
	TOptional<FLinearColor> Swatch;
};

struct HOAMATCHARACTER_API FHoamatEntry
{
	FName Id;
	EHoamatEntry Kind = EHoamatEntry::Slider;
	/** Page and heading in the interface */
	FName Page;
	FName Group;
	/** What the camera should show while this is changed: full, torso, face, eyes, mouth, hair, side, back, hands, feet */
	FName View;
	TMap<FString, FString> Label;
	TArray<FName> People;
	/** The two sides of the person can have different values, the right one under RightOf(Id) */
	bool bSides = false;

	float Min = -1;
	float Max = 1;
	float Default = 0;
	TArray<FHoamatOption> Options;
	FName DefaultOption;
	FLinearColor DefaultColour = FLinearColor::White;
};

class HOAMATCHARACTER_API FHoamatCatalog
{
public:
	/** Read once, on first use */
	static const FHoamatCatalog& Get();

	const TArray<FHoamatEntry>& GetEntries() const { return Entries; }
	/** Also finds the entry of a right side value */
	const FHoamatEntry* Find(FName Id) const;
	/** Where the look keeps the value of the right side, when it is not that of the left one */
	static FName RightOf(FName Id) { return FName(*(Id.ToString() + TEXT(".r"))); }

	/** The text in the wanted language, else English, else any */
	static FString Text(const TMap<FString, FString>& Label, const FString& Language);

private:
	TArray<FHoamatEntry> Entries;

	void Read(const FString& File);
};
