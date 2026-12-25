#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.generated.h"

/** How saving or loading ended. The screens show the text "save.result.<name>" for it. */
UENUM(BlueprintType)
enum class EHoamatSaveResult : uint8
{
	Ok,
	/** Loaded, but the newest file was damaged and an older backup was used */
	OkFromBackup,
	/** There is no such save */
	NotFound,
	/** The save and all its backups are damaged */
	Damaged,
	/** The save was made by a newer version of the game */
	TooNew,
	/** The save is from an old version and could not be converted */
	CannotConvert,
	/** The file could not be written, for example because the disk is full */
	WriteFailed,
	/** There is nothing to save here, for example in the main menu */
	NoWorld,
	/** The player has not been in a safe place yet (in the air or in a crash since the start) */
	NotSafe,
	/** The map of the save is not in this installation */
	MapMissing,
	/** Another load is running */
	Busy
};

UENUM(BlueprintType)
enum class EHoamatSlotKind : uint8
{
	/** Made and named by the player */
	Manual,
	/** The quick save of a game */
	Quick,
	/** One of the automatic saves, which replace each other in turn */
	Auto
};

/** Steps of loading, for the loading screen */
UENUM(BlueprintType)
enum class EHoamatLoadPhase : uint8
{
	None,
	/** Reading and checking the file */
	Reading,
	/** Opening the map */
	Travelling,
	/** Waiting until the surroundings of the saved place are there */
	Streaming,
	/** Putting the vehicles and the player in place */
	Restoring
};

/** The small header of a save. It can be read without the rest of the file. */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatSlotInfo
{
	GENERATED_BODY()

	/** Name of the slot in all calls: "quick-<game>", "auto-<game>-1", "slot-..." */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString Slot;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	EHoamatSlotKind Kind = EHoamatSlotKind::Manual;

	/** Name given by the player. Empty for quick and automatic saves. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString Name;

	/** Id of the nearest place in places.json, for the text "place.<id>" */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FName Place;

	/** Asset name of the vehicle in use, for example DA_Golf */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FName Vehicle;

	/** Name of the vehicle as shown to the player */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString VehicleName;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	double PlaytimeSeconds = 0;

	/** Total distance driven, in km */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	double DistanceKm = 0;

	/** Universal time. Use FText::AsDateTime to show it in local time. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FDateTime Saved = FDateTime(0);

	/** Version of the data, see FHoamatSaveFormat */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	int32 Version = 0;

	/** Version of the game that wrote it */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString GameVersion;

	/** Package name of the map */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString Map;

	/** The same for all saves that belong to one started game */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FGuid Game;

	/** Name of that game given by the player. Empty: show "game <GameNumber>". */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString GameName;

	/** Counts the started games from 1. 0 when the map was opened without a new game, or for old saves. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	int32 GameNumber = 0;

	/**
	 * What the header tells about the state: Ok, OkFromBackup (only a backup is readable), Damaged or
	 * TooNew. Found when listing, not stored. The content itself is checked when loading.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Save", Transient)
	EHoamatSaveResult State = EHoamatSaveResult::Ok;

	bool CanLoad() const { return State == EHoamatSaveResult::Ok || State == EHoamatSaveResult::OkFromBackup; }
};

/** State of one part of a vehicle, such as DoorFL, Bonnet, BumperF, WheelRR or Windscreen */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatPartState
{
	GENERATED_BODY()

	/** 0 is new, 1 is destroyed */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	float Damage = 0;

	/** How far a door or bonnet stands open, in degrees */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	float Opening = 0;

	/** Fallen off */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	bool bLost = false;
};

/** A dent in the body, in the space of the vehicle, in cm */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatDent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FVector Point = FVector::ZeroVector;

	/** Direction and depth */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FVector Push = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	float Radius = 0;
};

/** One vehicle standing or driving in the world */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatVehicleState
{
	GENERATED_BODY()

	/** Asset name of its data, for example DA_Golf. Not the index, that changes when vehicles are added. */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FName Vehicle;

	/** Name for the player at the time of saving */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FString DisplayName;

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FRotator Rotation = FRotator::ZeroRotator;

	/** In cm/s */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FVector Velocity = FVector::ZeroVector;

	/** In degrees per second */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FVector Spin = FVector::ZeroVector;

	/** Only parts that are not as new */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	TMap<FName, FHoamatPartState> Parts;

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	TArray<FHoamatDent> Dents;

	/** 1 is sound, 0 does not run any more */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	float Engine = 1;

	/** 0 is no fire, 1 is all in flames */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	float Fire = 0;

	/** The player sits in it */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	bool bDriven = false;
};

/** The block "world" of a save */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatWorldState
{
	GENERATED_BODY()

	/** Package name of the map. Filled by the save system. */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FString Map;

	/** Where the player is, in a vehicle or on foot */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FVector PlayerLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FRotator ViewRotation = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadWrite, Category = "Save")
	TArray<FHoamatVehicleState> Vehicles;

	/** Hours since midnight. Below zero as long as the game has no time of day. */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	float TimeOfDay = -1;

	/** None as long as the game has no weather */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	FName Weather;

	const FHoamatVehicleState* Driven() const
	{
		return Vehicles.FindByPredicate([](const FHoamatVehicleState& V) { return V.bDriven; });
	}
};
