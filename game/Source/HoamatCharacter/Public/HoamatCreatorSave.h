#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "HoamatCharacterData.h"
#include "HoamatCreatorSave.generated.h"

USTRUCT()
struct FHoamatSavedCharacter
{
	GENERATED_BODY()

	UPROPERTY()
	FString Name;

	/** Id of the base body. Look.Person is only the index at the time of saving. */
	UPROPERTY()
	FName Person;

	UPROPERTY()
	FDateTime Saved;

	UPROPERTY()
	FHoamatLook Look;
};

/** All characters the player has saved, and the settings of the creator */
UCLASS()
class HOAMATCHARACTER_API UHoamatCreatorSave : public USaveGame
{
	GENERATED_BODY()

public:
	/** Raise when the meaning of a stored value changes, and convert older files when loading */
	static constexpr int32 CurrentVersion = 1;

	UPROPERTY()
	int32 Version = CurrentVersion;

	UPROPERTY()
	TArray<FHoamatSavedCharacter> Characters;

	UPROPERTY()
	FString Language;

	UPROPERTY()
	float UiScale = 1;
};
