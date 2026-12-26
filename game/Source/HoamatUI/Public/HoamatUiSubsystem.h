#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatUiSubsystem.generated.h"

class SHoamatUiRoot;
class UHoamatVehicleCatalog;
class UHoamatVehicleData;

/** What the player sees of himself and the vehicle. The systems that own the numbers keep them up to date here. */
USTRUCT(BlueprintType)
struct HOAMATUI_API FHoamatHudState
{
	GENERATED_BODY()

	/** 0 to 1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	float Health = 1;

	/** In euros. Below zero hides the money, as long as the game has none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	double Money = -1;

	/** Thing in the hands. Text: "item.<id>". None for empty hands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	FName Item;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	int32 ItemCount = 1;

	/** Damage of the vehicle by side and of its engine, 0 to 1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	float DamageFront = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	float DamageRear = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	float DamageLeft = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	float DamageRight = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	float DamageEngine = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	bool bBurning = false;
};

USTRUCT(BlueprintType)
struct HOAMATUI_API FHoamatBillLine
{
	GENERATED_BODY()

	/** Text key, for example bill.fence or end.fine */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	FString Text;

	/** 0 shows no number */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	int32 Count = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	double Euros = 0;
};

/** The screen after an arrest or an accident */
USTRUCT(BlueprintType)
struct HOAMATUI_API FHoamatBill
{
	GENERATED_BODY()

	/** Patched up in the hospital instead of caught by the police */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	bool bHospital = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	TArray<FHoamatBillLine> Lines;

	/** Money of the player afterwards */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	double MoneyLeft = 0;

	/** Things that were taken away, as text item.<id> */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interface")
	TArray<FName> Taken;
};

/** Where the player should go, for example the next step of a job */
struct FHoamatUiTarget
{
	FName Id;
	FText Title;
	FText Step;
	/** Unreal units, x to the east, y to the south */
	TArray<FVector2D> Places;
	/** It is forgotten together with this world */
	TWeakObjectPtr<UWorld> World;

	/** The place next to a point, or null when it has none */
	const FVector2D* Nearest(const FVector2D& From) const;
};

/** One job on the page "tasks" of the notebook */
struct FHoamatUiTask
{
	FName Id;
	FText Title;
	FText Person;
	FText Place;
	FText Step;
	int32 Done = 0;
	int32 Needed = 1;
	/** Below zero: no limit */
	float SecondsLeft = -1;
	/** Pay in euros, 0 shows none */
	double Euros = 0;
	/** The one the display shows */
	bool bTracked = false;
	/** For finished ones: how it ended and the date of the game */
	bool bFailed = false;
	FDateTime When;
};

UENUM(BlueprintType)
enum class EHoamatScreen : uint8
{
	/** Playing, only the driving display */
	None,
	Title,
	Load,
	Save,
	NewGame,
	Pause,
	Settings,
	Map,
	Garage,
	Notebook,
	Photo,
	Help,
	Credits,
	Loading,
	End,
	/** Somebody talks with the player. The world goes on. */
	Talk
};

/** The vehicle as the display needs it, read once per frame */
struct FHoamatDrive
{
	bool bPlaying = false;
	/** Null when on foot */
	const UHoamatVehicleData* Vehicle = nullptr;
	float Kmh = 0;
	int32 Gear = 0;
	float Rpm = 0;
	bool bHandbrake = false;
	FVector Location = FVector::ZeroVector;
	/** Direction in degrees, 0 is east */
	float Yaw = 0;
};

struct FHoamatMessage
{
	FText Title;
	FText Body;
	FDateTime When;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHoamatEndClosed);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatTalkAnswer, int32, Answer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatTaskPicked, FName, Task);

/** All screens and the driving display. It opens and closes them by itself; the game only gives it data. */
UCLASS()
class HOAMATUI_API UHoamatUiSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UHoamatUiSubsystem* Get(const UObject* WorldContext);

	/** Data for the driving display. Change what you own and leave the rest. */
	UPROPERTY(BlueprintReadWrite, Category = "Interface")
	FHoamatHudState Hud;

	/** Shows a message for some seconds. It stays readable in the notebook. */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void ShowMessage(const FText& Title, const FText& Body);

	UFUNCTION(BlueprintCallable, Category = "Interface")
	void ShowEnd(const FHoamatBill& Bill);

	/** The player has read the bill and wants to go on */
	UPROPERTY(BlueprintAssignable, Category = "Interface")
	FHoamatEndClosed OnEndClosed;

	/**
	 * One step of a talk: who says what, and what the player can answer. Without answers there is only "go on", which
	 * counts as answer 0. Call it again from OnTalkAnswer for the next step, or CloseTalk.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void ShowTalk(const FText& Speaker, const FText& Line, const TArray<FText>& Answers);

	UFUNCTION(BlueprintCallable, Category = "Interface")
	void CloseTalk();

	/** Index of the answer, or -1 when the player walked away; then the talk is closed already */
	UPROPERTY(BlueprintAssignable, Category = "Interface")
	FHoamatTalkAnswer OnTalkAnswer;

	/** Something said in the world. Shown only with the setting for subtitles. */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void ShowSubtitle(const FText& Speaker, const FText& Line, float Seconds);

	/** What a key does here, for example "Get in" for the control "interact". An empty text takes it away. */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void SetPrompt(FName Control, const FText& What);

	/**
	 * Black over everything, with one line in the middle: for a jump in time or to another place. Wait for IsFullyBlack,
	 * jump, and call HideBlack when the world is ready. Again while it is black it only changes the line. The menus get
	 * no input meanwhile; the player in the world is not protected. It runs in real time and ends when another map opens.
	 * bAtOnce is for a world that has just been loaded: black from the next picture on.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void ShowBlack(const FText& Line, bool bAtOnce = false);

	/** The picture comes back, as soon as the line could be read */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void HideBlack();

	UFUNCTION(BlueprintPure, Category = "Interface")
	bool IsFullyBlack() const;

	/** Also while it comes and goes */
	UFUNCTION(BlueprintPure, Category = "Interface")
	bool IsBlackShown() const;

	/** "3 hours later", or below one hour the new time */
	UFUNCTION(BlueprintPure, Category = "Interface")
	static FText TimeLine(int32 Minutes, const FDateTime& Now);

	/**
	 * Shows on both maps where to go. The target set last also stands in the display, with direction and distance to the
	 * nearest of its places (Unreal units). The same Id replaces the old one. It is gone when another map opens.
	 */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void SetTarget(FName Id, const FText& Title, const FText& Step, const TArray<FVector2D>& Places);

	/** None takes all away */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void ClearTarget(FName Id);

	/** The jobs for the notebook, in the order they are shown. They are gone when another map opens. */
	void SetTasks(const TArray<FHoamatUiTask>& Open, const TArray<FHoamatUiTask>& Finished);

	/** The player wants the display to show this job */
	UPROPERTY(BlueprintAssignable, Category = "Interface")
	FHoamatTaskPicked OnTaskPicked;

	UFUNCTION(BlueprintCallable, Category = "Interface")
	void Open(EHoamatScreen Screen);

	/** Back to the game */
	UFUNCTION(BlueprintCallable, Category = "Interface")
	void CloseAll();

	UFUNCTION(BlueprintPure, Category = "Interface")
	EHoamatScreen GetScreen() const;

	/** A text of the interface in the language in use, with up to two values for {0} and {1} */
	static FText Text(const FString& Key);

	// --- for the screens
	const FHoamatDrive& GetDrive() const { return Drive; }
	const TArray<FHoamatMessage>& GetMessages() const { return Messages; }
	const FHoamatBill& GetBill() const { return Bill; }
	struct FTalk
	{
		FText Speaker;
		FText Line;
		TArray<FText> Answers;
	};
	const FTalk& GetTalk() const { return Talk; }
	void Answer(int32 Index);
	/** The one in the display is the last */
	const TArray<FHoamatUiTarget>& GetTargets() const { return Targets; }
	const TArray<FHoamatUiTask>& GetOpenTasks() const { return OpenTasks; }
	const TArray<FHoamatUiTask>& GetFinishedTasks() const { return FinishedTasks; }
	const UHoamatVehicleCatalog* GetCatalog();
	void ChooseVehicle(int32 Index);
	void ToTitle();
	/** For every way out of a running game. Returns when the file is written. */
	void SaveBeforeLeaving();
	/** Whether the title screen belongs to the map in use */
	bool IsTitle() const;
	/** Whether the character creator is switched on in ui.json and its level exists */
	bool HasCreator() const;
	bool IsCreator() const;
	void ToCreator();
	APlayerController* Player() const;

	// --- for tests
	TFunction<void(FHoamatDrive&)> DriveForTest;
	const UHoamatVehicleCatalog* CatalogForTest = nullptr;
	/** Another level in place of the character creator, switched on */
	FString CreatorForTest;
	TSharedPtr<SHoamatUiRoot> GetRoot() const { return Root; }

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return bReady; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override { return GetWorld(); }
	virtual TStatId GetStatId() const override;

private:
	bool bReady = false;
	FDelegateHandle PadHandle;
	FDelegateHandle MovieHandle;
	/** Where the new game started */
	FName WelcomePlace;
	void Welcome();
	FHoamatDrive Drive;
	TArray<FHoamatMessage> Messages;
	FHoamatBill Bill;
	FTalk Talk;
	TArray<FHoamatUiTarget> Targets;
	TArray<FHoamatUiTask> OpenTasks;
	TArray<FHoamatUiTask> FinishedTasks;
	TWeakObjectPtr<UWorld> TasksWorld;
	TWeakObjectPtr<UWorld> BlackWorld;
	TSharedPtr<SHoamatUiRoot> Root;
	TSharedPtr<class FHoamatUiInput> Input;
	TSharedPtr<class FHoamatUiTest> Test;
	/** The world whose screens are shown */
	TWeakObjectPtr<UWorld> Known;

	UPROPERTY(Transient)
	TObjectPtr<UHoamatVehicleCatalog> Catalog;

	FString CreatorMap() const;
	void ReadDrive();
	void EnterWorld(UWorld* World);

	UFUNCTION()
	void OnSettingChanged(FName Id);
	UFUNCTION()
	void OnControlsChanged();
	UFUNCTION()
	void OnSlotsChanged();
	UFUNCTION()
	void OnSaveStarted(const FString& Slot, EHoamatSlotKind Kind);
	UFUNCTION()
	void OnSaveFinished(const FString& Slot, EHoamatSlotKind Kind, EHoamatSaveResult Result);
	UFUNCTION()
	void OnLoadPhase(EHoamatLoadPhase Phase);
	UFUNCTION()
	void OnLoadFinished(const FString& Slot, EHoamatSaveResult Result);
	UFUNCTION()
	void OnPlaceDiscovered(FName Place);
	UFUNCTION()
	void OnDisplayConfirm(float SecondsLeft);
};
