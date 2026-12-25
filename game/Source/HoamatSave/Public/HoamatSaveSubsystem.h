#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveFormat.h"
#include "HoamatSaveTypes.h"
#include "Containers/Queue.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tasks/Pipe.h"
#include "Tickable.h"
#include "HoamatSaveSubsystem.generated.h"

class FHoamatThumbnail;
class IHoamatSaveWorld;
class UTexture2D;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHoamatSlotsChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatSaveStarted, const FString&, Slot, EHoamatSlotKind, Kind);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FHoamatSaveFinished, const FString&, Slot, EHoamatSlotKind, Kind, EHoamatSaveResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHoamatLoadFinished, const FString&, Slot, EHoamatSaveResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatLoadPhaseChanged, EHoamatLoadPhase, Phase);

/** How a system takes part in saving. All functions run on the game thread. */
struct FHoamatBlock
{
	/** Raise when the meaning of the data changes */
	int32 Version = 1;

	/** Fills in the data to save. False leaves the block out. */
	TFunction<bool(FJsonObject& Out)> Capture;

	/** Gets the stored data. In is null when a new game starts or the save has no such block. */
	TFunction<void(const FJsonObject* In, int32 Version)> Restore;
};

/**
 * Saved games. Writing and reading happen on another thread; the answers come through the events.
 *
 * Another system adds its own data without changing the format:
 *
 *   Save->RegisterStruct<FMoneyState>(TEXT("money"), 1,
 *       [this] { return State; },
 *       [this](const FMoneyState* In, int32 Version) { State = In ? *In : FMoneyState(); });
 *
 * Blocks of a loaded save that nobody has registered are kept and written again.
 */
UCLASS()
class HOAMATSAVE_API UHoamatSaveSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UHoamatSaveSubsystem* Get(const UObject* WorldContext);

	// --- slots

	/** All saves, the newest first. Also damaged ones; see FHoamatSlotInfo::State. */
	UFUNCTION(BlueprintPure, Category = "Save")
	TArray<FHoamatSlotInfo> GetSlots() const { return Slots; }

	UFUNCTION(BlueprintPure, Category = "Save")
	bool FindSlot(const FString& Slot, FHoamatSlotInfo& Out) const;

	/** The picture of a slot, or null. Kept until the slot changes. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	UTexture2D* GetThumbnail(const FString& Slot);

	/** Reads the folder again. OnSlotsChanged follows. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void RefreshSlots();

	UFUNCTION(BlueprintCallable, Category = "Save")
	void DeleteSlot(const FString& Slot);

	/** Changes only the name. The answer is OnSaveFinished. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void RenameSlot(const FString& Slot, const FString& Name);

	// --- saving. Every call is followed by OnSaveFinished, on success and on failure.

	/** False when there is nothing to save, for example in the main menu */
	UFUNCTION(BlueprintPure, Category = "Save")
	bool CanSave() const;

	/** Saves to a new slot and returns its name. An empty name is allowed; the screens then show place and date. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	FString SaveNew(const FString& Name);

	/** Replaces a slot. The old file becomes a backup. An empty name keeps the old one. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void SaveTo(const FString& Slot, const FString& Name);

	/** Every started game has its own quick save */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void QuickSave();

	/** Saves automatically as soon as it is safe. Every started game has its own automatic saves. Reason is only for the log. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void RequestAutoSave(FName Reason);

	/**
	 * Saves automatically at once, for leaving to the menu or quitting: in the air or in a crash with the last safe
	 * place. Follow it with Flush.
	 */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void AutoSaveNow();

	/** Files are being written; show the saving sign and do not switch off */
	UFUNCTION(BlueprintPure, Category = "Save")
	bool IsSaving() const { return Running > 0; }

	/** Waits until everything is written. Call before quitting; the game also does it when closing. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void Flush();

	/** For photo modes, cutscenes and races: no automatic saves while anybody blocks them */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void BlockAutoSave(FName Who, bool bBlock);

	// --- loading. Every call is followed by OnLoadFinished.

	UFUNCTION(BlueprintCallable, Category = "Save")
	void LoadSlot(const FString& Slot);

	/** Loads the quick save of the running game, never that of another one */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void QuickLoad();

	/** The newest save that can be loaded, whatever its kind. False when there is none. */
	UFUNCTION(BlueprintPure, Category = "Save")
	bool GetContinueSlot(FHoamatSlotInfo& Out) const;

	/** Loads the newest valid save. When its content is damaged, the next one. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void Continue();

	/**
	 * Starts from the beginning on the map given in save.json. Existing saves stay. Place is an id from places.json,
	 * Vehicle an asset name such as DA_Golf; None takes the usual ones. Name is shown with all saves of this game and
	 * may be empty.
	 */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void NewGame(FName Place = NAME_None, FName Vehicle = NAME_None, const FString& Name = TEXT(""));

	/** Name of the running game */
	UFUNCTION(BlueprintPure, Category = "Save")
	FString GetGameName() const { return GameName; }

	/** Counts for the saves from now on */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void SetGameName(const FString& Name) { GameName = Name; }

	/** See FHoamatSlotInfo::GameNumber */
	UFUNCTION(BlueprintPure, Category = "Save")
	int32 GetGameNumber() const { return GameNumber; }

	UFUNCTION(BlueprintPure, Category = "Save")
	EHoamatLoadPhase GetLoadPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Save")
	bool IsLoading() const { return Phase != EHoamatLoadPhase::None; }

	// --- events

	UPROPERTY(BlueprintAssignable, Category = "Save")
	FHoamatSlotsChanged OnSlotsChanged;

	UPROPERTY(BlueprintAssignable, Category = "Save")
	FHoamatSaveStarted OnSaveStarted;

	UPROPERTY(BlueprintAssignable, Category = "Save")
	FHoamatSaveFinished OnSaveFinished;

	UPROPERTY(BlueprintAssignable, Category = "Save")
	FHoamatLoadPhaseChanged OnLoadPhase;

	UPROPERTY(BlueprintAssignable, Category = "Save")
	FHoamatLoadFinished OnLoadFinished;

	// --- data of other systems

	/** Restore is called at once when the running game was loaded with such a block */
	void RegisterBlock(FName Name, FHoamatBlock Block);
	void UnregisterBlock(FName Name);

	template <typename T>
	void RegisterStruct(FName Name, int32 Version, TFunction<T()> Capture, TFunction<void(const T*, int32)> Restore)
	{
		FHoamatBlock Block;
		Block.Version = Version;
		Block.Capture = [Capture](FJsonObject& Out)
		{
			const T Value = Capture();
			return StructToJson(T::StaticStruct(), &Value, Out);
		};
		Block.Restore = [Restore](const FJsonObject* In, int32 InVersion)
		{
			T Value;
			const bool bRead = In && JsonToStruct(*In, T::StaticStruct(), &Value);
			Restore(bRead ? &Value : nullptr, InVersion);
		};
		RegisterBlock(Name, MoveTemp(Block));
	}

	static bool StructToJson(const UScriptStruct* Type, const void* Value, FJsonObject& Out);
	static bool JsonToStruct(const FJsonObject& In, const UScriptStruct* Type, void* Value);

	// --- UGameInstanceSubsystem, FTickableGameObject

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return bReady; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override { return GetWorld(); }
	virtual TStatId GetStatId() const override;

	// --- for tests

	/** Uses another folder and another version, so that a test does not touch the saves of the player */
	void UseForTest(const FString& InFolder, const FHoamatSaveFormat& InFormat);
	FString FileOf(const FString& Slot) const;
	FString GetFolder() const { return Folder; }
	const FHoamatSaveFormat& GetFormat() const { return Format; }
	bool IsSafe() const { return UnsafeFor <= 0; }

private:
	/** Numbers from save.json */
	struct FTuning
	{
		int32 Backups = 2;
		int32 AutoSlots = 3;
		float AutoGap = 60;
		float AutoRetry = 30;
		/** With more police attention than this, automatic saves wait */
		int32 AutoMaxAttention = 0;
		float SafeSeconds = 3;
		float CrashAcceleration = 30;
		float SnapshotSeconds = 1;
		float StreamingTimeout = 30;
		FIntPoint ThumbnailSize = FIntPoint(480, 270);
		int32 ThumbnailQuality = 80;
		float ThumbnailWait = 0.5f;
		bool bRestoreSpeed = true;
		FString StartMap;
	};

	struct FPending
	{
		FHoamatSaveData Data;
		/** Pixels of the picture, compressed on the other thread */
		TArray<FColor> Picture;
		double Deadline = 0;
	};

	FTuning Tuning;
	FHoamatSaveFormat Format;
	FString Folder;
	bool bReady = false;

	TArray<FHoamatSlotInfo> Slots;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Thumbnails;

	TMap<FName, FHoamatBlock> Blocks;
	/** Blocks of the loaded save, also those without an owner */
	TSharedPtr<FJsonObject> Loaded;
	/** The running game. Not valid when a map was opened without a new game. */
	FGuid Game;
	FString GameName;
	int32 GameNumber = 0;
	FString StartName;

	using FResults = TQueue<TFunction<void()>, EQueueMode::Mpsc>;
	TUniquePtr<UE::Tasks::FPipe> Pipe;
	/** What the game thread still has to do for finished work */
	TSharedPtr<FResults> Results;
	int32 Running = 0;
	TArray<TSharedPtr<FPending>> WaitingForPicture;
	TSharedPtr<FHoamatThumbnail, ESPMode::ThreadSafe> Camera;

	// when it is safe to save
	float UnsafeFor = 0;
	FVector LastVelocity = FVector::ZeroVector;
	TWeakObjectPtr<APawn> LastPawn;
	float MotionAge = 0;
	TOptional<FHoamatWorldState> SafeState;
	float SnapshotAge = 0;

	// automatic saving
	float AutoAge = 0;
	FName AutoReason;
	float AutoWait = 0;
	TSet<FName> AutoBlockers;

	// loading
	EHoamatLoadPhase Phase = EHoamatLoadPhase::None;
	FString LoadingSlot;
	EHoamatSaveResult LoadingResult = EHoamatSaveResult::Ok;
	TSharedPtr<FHoamatSaveData> LoadingData;
	FHoamatWorldState LoadingWorld;
	TArray<FString> ContinueWith;
	bool bNewGame = false;
	TOptional<FVector2D> StartPlace;
	FName StartVehicle;
	bool bMapReady = false;
	double PhaseStart = 0;
	UPROPERTY(Transient)
	TObjectPtr<AActor> StreamingProbe;
	FDelegateHandle MapLoadedHandle;
	FDelegateHandle TravelFailedHandle;

	void LoadTuning();
	IHoamatSaveWorld* SaveWorld() const;
	APawn* PlayerPawn() const;
	void Launch(TFunction<void()> Work, TFunction<void()> Then);
	void TakeResults();
	void ScanFolder();
	void SortSlots();
	void Save(const FString& Slot, EHoamatSlotKind Kind, const FString& Name);
	void WritePending(const TSharedPtr<FPending>& Pending);
	FString NextAutoSlot() const;
	FString OwnQuickSlot() const;
	void WatchSafety(float DeltaSeconds);
	void WatchAutoSave(float DeltaSeconds);

	void SetPhase(EHoamatLoadPhase NewPhase);
	void OnRead(const FString& Slot, EHoamatSaveResult Result, TSharedPtr<FHoamatSaveData> Data);
	void OpenMap(const FString& Map);
	void OnMapLoaded(UWorld* World);
	void OnTravelFailed(UWorld* World, ETravelFailure::Type Type, const FString& Message);
	void ContinueLoading();
	void EndLoading(EHoamatSaveResult Result);
	void RestoreBlocks();
};
