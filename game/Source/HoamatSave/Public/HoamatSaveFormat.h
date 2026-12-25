#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.h"

class FJsonObject;

/** Everything in one save file, in memory */
struct HOAMATSAVE_API FHoamatSaveData
{
	FHoamatSlotInfo Info;

	/** Picture as JPEG. May be empty. */
	TArray<uint8> Thumbnail;

	/** The named blocks: { "<name>": { "version": 1, "data": { ... } } } */
	TSharedPtr<FJsonObject> Blocks;
};

/**
 * The save file: header, picture and content, each with its own checksum, so that the header can be read alone
 * and damage is noticed. The content is compressed JSON made from the properties of structs. A new property
 * needs no new version: old files leave it at its default.
 */
class HOAMATSAVE_API FHoamatSaveFormat
{
public:
	/** Raise when the meaning of stored data changes, and add a step to Steps() */
	static constexpr int32 CurrentVersion = 1;

	/** Converts the blocks from the version it is stored under to the next one. False when that is impossible. */
	using FStep = TFunction<bool(FHoamatSlotInfo& Info, FJsonObject& Blocks)>;

	FHoamatSaveFormat();

	/** Other versions and steps, for tests */
	FHoamatSaveFormat(int32 InVersion, TMap<int32, FStep> InSteps) : Version(InVersion), Steps(MoveTemp(InSteps)) {}

	int32 GetVersion() const { return Version; }

	bool Write(const FHoamatSaveData& Data, TArray<uint8>& Out) const;

	/** Reads, checks and converts to the current version */
	EHoamatSaveResult Read(TConstArrayView<uint8> Bytes, FHoamatSaveData& Out) const;

	/** Reads a file, or when that is damaged or missing the newest good backup of it */
	EHoamatSaveResult ReadFile(const FString& File, int32 Backups, FHoamatSaveData& Out) const;

	/** Reads only the start of a file. Also notices a file that was cut off. */
	EHoamatSaveResult ReadInfo(const FString& File, FHoamatSlotInfo& Out, TArray<uint8>* Thumbnail = nullptr) const;

private:
	int32 Version;
	TMap<int32, FStep> Steps;
};

/** Safe files: written next to the old one, checked, then swapped in. The older files stay as backups. */
namespace HoamatFiles
{
	/** Names to try when reading, the best first. <file>.tmp is complete if the game stopped while swapping. */
	TArray<FString> Candidates(const FString& File, int32 Backups);

	/** <file>.bak1 is the newest backup */
	HOAMATSAVE_API FString BackupName(const FString& File, int32 Index);

	/**
	 * Any thread. bGood tells whether the bytes of a file are undamaged: only such files become backups, and the
	 * new file is read back and checked with it before it replaces the old one.
	 * With 0 backups the old file is replaced and existing backups stay as they are.
	 */
	HOAMATSAVE_API bool Write(const FString& File, const TArray<uint8>& Bytes, int32 Backups, TFunctionRef<bool(const TArray<uint8>&)> bGood);

	HOAMATSAVE_API void Delete(const FString& File, int32 Backups);
}
