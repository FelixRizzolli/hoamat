#pragma once

#include "CoreMinimal.h"
#include "HoamatInteractable.h"
#include "HoamatUseBook.generated.h"

/** Everything of interactions.json */
USTRUCT()
struct HOAMATPLAYER_API FHoamatUseBook
{
	GENERATED_BODY()

	UPROPERTY() TMap<FName, FHoamatUseKind> Kinds;

	static const FHoamatUseBook& Get();
};
