#pragma once

#include "CoreMinimal.h"
#include "HoamatDeeds.generated.h"

/**
 * Something the player did, with time and place. The ids are the same ones that the texts ask for with "remembers",
 * for example ape_stolen, vines_broken, fire, chase, robbed, reckless_driving, helped. New ids need no code.
 */
USTRUCT(BlueprintType)
struct HOAMATPEOPLE_API FHoamatDeed
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	FName What;

	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	FVector Location = FVector::ZeroVector;

	/** Nearest place and town of the people data */
	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	FName Place;

	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	FName Town;

	/** Whom it was done to or for, if known */
	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	FName Person;

	/** Clock of the game, minutes since 1 January 2000, of the first and the last time */
	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	int32 FirstMinute = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	int32 Minute = 0;

	/** The same thing again within a few minutes and metres is counted here and not listed again */
	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	int32 Count = 1;

	/** Somebody saw it. The police should not know of the others. */
	UPROPERTY(BlueprintReadOnly, Category = "Deeds")
	bool bSeen = false;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FHoamatDeedDone, const FHoamatDeed&);

/** What the player has done, for radio, tasks and police. Kept for some weeks and saved with the people. */
class HOAMATPEOPLE_API IHoamatDeeds
{
public:
	virtual ~IHoamatDeeds() = default;

	/** Null in worlds without people */
	static IHoamatDeeds* Get(const UWorld* World);

	/**
	 * Something happened that is no crime in the sense of ReportCrime, or that only needs to be known.
	 * Person remembers it, and so does everybody who sees it. It does not change what they think of the player.
	 */
	virtual void ReportDeed(FName What, const FVector& Location, FName Person = NAME_None) = 0;

	/** Oldest first */
	virtual const TArray<FHoamatDeed>& GetDeeds() const = 0;

	/** The last one of this kind within a number of days of the game, or null. Valid until the next deed. */
	virtual const FHoamatDeed* FindDeed(FName What, float WithinDays, bool bOnlySeen = false) const = 0;

	/** Minutes of the game since a deed, for example for a radio that hears of it later */
	virtual int32 MinutesSince(const FHoamatDeed& Deed) const = 0;

	/** Called when a deed is new, not when it only counts up */
	virtual FHoamatDeedDone& OnDeedDone() = 0;
};
