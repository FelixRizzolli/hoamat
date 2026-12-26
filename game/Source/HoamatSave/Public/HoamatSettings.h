#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "HoamatSettings.generated.h"

class APawn;
class AController;
class FJsonObject;
class UInputMappingContext;
class UInputModifierScalar;
class USoundClass;
class USoundMix;

UENUM(BlueprintType)
enum class EHoamatSettingType : uint8
{
	/** 0 or 1 */
	Switch,
	/** A number between Min and Max in steps of Step */
	Slider,
	/** One of Options */
	Choice
};

/** One setting as described in settings.json. The screens can be built from the list of these. */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatSetting
{
	GENERATED_BODY()

	/** Name in all calls. Texts: "setting.<id>" and, for the explanation, "setting.<id>.help". */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	FName Id;

	/** Page: graphics, sound, controls, camera, game or accessibility. Text: "settings.<page>". */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	FName Page;

	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	EHoamatSettingType Type = EHoamatSettingType::Switch;

	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float Min = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float Max = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	float Step = 0;

	/** Unit of a slider: percent, degrees, fps, minutes, scale or none. Text: "unit.<unit>". */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	FName Unit;

	/**
	 * Values of a choice. Text: "option.<id>.<value>". The values of "resolution" are like 1920x1080 and
	 * come from the monitor; show them as they are.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	TArray<FString> Options;

	/** Numbers are written with a point, switches as 0 and 1 */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	FString Default;

	/** Takes effect only with ApplyDisplay, and must be confirmed */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	bool bDisplay = false;

	/** Another setting that must have one of these values for this one to matter, else show it greyed out */
	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	FName NeedsSetting;

	UPROPERTY(BlueprintReadOnly, Category = "Settings")
	TArray<FString> NeedsValues;
};

/** One key that the player can change, as described in controls.json */
USTRUCT(BlueprintType)
struct HOAMATSAVE_API FHoamatControl
{
	GENERATED_BODY()

	/** Name in all calls, for example throttle.key1 or steer_left.pad */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	FName Id;

	/** What it does, for example steer_left. Text: "control.<what>". Controls with the same one belong in one row. */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	FName What;

	/** driving, camera, foot, foot_view, general. Text: "controls.<group>". */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	FName Group;

	/** Column: key1, key2 or pad */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	FName Column;

	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	bool bGamepad = false;

	/** Takes an axis (mouse movement, stick) instead of a key or button */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	bool bAxis = false;

	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	FKey Default;

	/** Name of the input action in the game */
	UPROPERTY(BlueprintReadOnly, Category = "Controls")
	FName Action;

	/** Works only while the player walks */
	bool IsOnFoot() const { return Group == TEXT("foot") || Group == TEXT("foot_view"); }
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatSettingChanged, FName, Id);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHoamatControlsChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHoamatDisplayConfirm, float, SecondsLeft);

/**
 * All settings of the player. A change takes effect at once and is stored by itself, except the settings marked
 * bDisplay: those wait for ApplyDisplay, and go back unless ConfirmDisplay follows in time.
 */
UCLASS()
class HOAMATSAVE_API UHoamatSettingsSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UHoamatSettingsSubsystem* Get(const UObject* WorldContext);

	// --- values

	UFUNCTION(BlueprintPure, Category = "Settings")
	TArray<FName> GetPages() const;

	UFUNCTION(BlueprintPure, Category = "Settings")
	TArray<FHoamatSetting> GetSettings(FName Page) const;

	const FHoamatSetting* Find(FName Id) const;

	UFUNCTION(BlueprintPure, Category = "Settings")
	FString GetValue(FName Id) const;

	UFUNCTION(BlueprintPure, Category = "Settings")
	float GetNumber(FName Id) const;

	UFUNCTION(BlueprintPure, Category = "Settings")
	bool IsOn(FName Id) const;

	/** Numbers are limited to the range, unknown options refused. Returns whether the value is valid. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	bool SetValue(FName Id, const FString& Value);

	UFUNCTION(BlueprintCallable, Category = "Settings")
	bool SetNumber(FName Id, float Value);

	UFUNCTION(BlueprintPure, Category = "Settings")
	bool IsEnabled(FName Id) const;

	UFUNCTION(BlueprintPure, Category = "Settings")
	bool IsDefault(FName Id) const;

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void Reset(FName Id);

	/** Page "controls" also resets the keys. bDisplay settings wait for ApplyDisplay as usual. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void ResetPage(FName Page);

	/** Measures the computer and sets the quality. Takes a few seconds in which the picture stands still. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void DetectQuality();

	UPROPERTY(BlueprintAssignable, Category = "Settings")
	FHoamatSettingChanged OnChanged;

	// --- resolution and window

	/** Display settings differ from what is on the screen */
	UFUNCTION(BlueprintPure, Category = "Settings")
	bool IsDisplayPending() const;

	/** Switches the screen and starts the countdown */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void ApplyDisplay();

	UFUNCTION(BlueprintCallable, Category = "Settings")
	void ConfirmDisplay();

	/** Back to the last confirmed values. Also happens when the countdown ends. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void RevertDisplay();

	/** Seconds until the display goes back, or 0 when nothing waits for ConfirmDisplay */
	UFUNCTION(BlueprintPure, Category = "Settings")
	float GetConfirmSeconds() const { return ConfirmLeft; }

	/** Once a second while the countdown runs, and with 0 when it ended either way */
	UPROPERTY(BlueprintAssignable, Category = "Settings")
	FHoamatDisplayConfirm OnDisplayConfirm;

	// --- keys

	UFUNCTION(BlueprintPure, Category = "Controls")
	TArray<FHoamatControl> GetControls() const { return Controls; }

	/** Invalid key when the player has cleared it */
	UFUNCTION(BlueprintPure, Category = "Controls")
	FKey GetKey(FName Control) const;

	/** Whether the key fits: keyboard and mouse or gamepad, button or axis, and not reserved such as Escape */
	UFUNCTION(BlueprintPure, Category = "Controls")
	bool CanUseKey(FName Control, FKey Key) const;

	/**
	 * Other controls with the same key. On foot and driving are two worlds. The buttons on foot may also be those of the
	 * menus, because a gamepad has too few of them; then walking comes first.
	 */
	UFUNCTION(BlueprintPure, Category = "Controls")
	TArray<FName> GetConflicts(FName Control, FKey Key) const;

	/** bTakeOver clears the key from the others that use it. EKeys::Invalid clears the control. */
	UFUNCTION(BlueprintCallable, Category = "Controls")
	bool SetKey(FName Control, FKey Key, bool bTakeOver = true);

	/** Whether the key does something while the player walks */
	bool IsUsedOnFoot(FKey Key) const;

	UFUNCTION(BlueprintCallable, Category = "Controls")
	void ResetKeys();

	UPROPERTY(BlueprintAssignable, Category = "Controls")
	FHoamatControlsChanged OnControlsChanged;

	/**
	 * The game calls this once after filling a mapping context with its own keys. From then on the keys, dead
	 * zones and sensitivities of the player are kept up to date in it.
	 */
	void UseContext(UInputMappingContext* Context);

	// --- for the game

	/** Class for the sounds of a group (vehicles, ambience, voice, music, interface), so that its volume works */
	UFUNCTION(BlueprintPure, Category = "Settings")
	USoundClass* GetSoundClass(FName Group) const;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsTickable() const override { return bReady; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual ETickableTickType GetTickableTickType() const override { return HasAnyFlags(RF_ClassDefaultObject) ? ETickableTickType::Never : ETickableTickType::Conditional; }
	virtual TStatId GetStatId() const override;

	// --- for tests

	void UseForTest(const FString& InFile);
	/** Reads the file again and applies it */
	void Load();
	void Store();

private:
	struct FMapped
	{
		TWeakObjectPtr<UInputMappingContext> Context;
		/** Index in Controls for every mapping of the context, or -1 */
		TArray<int32> Indices;
		/** Sensitivity of the looking controls, by mapping */
		TMap<int32, TWeakObjectPtr<UInputModifierScalar>> Scales;
	};

	bool bReady = false;
	FString File;
	TArray<FHoamatSetting> Settings;
	TMap<FName, TSharedPtr<FJsonObject>> Effects;
	TMap<FName, FString> Values;
	/** What the screen shows */
	TMap<FName, FString> Shown;
	/** What to go back to while the countdown runs */
	TMap<FName, FString> Confirmed;
	float ConfirmSeconds = 15;
	float ConfirmLeft = 0;

	TArray<FHoamatControl> Controls;
	TSet<FKey> Reserved;
	TMap<FName, FKey> Keys;
	TArray<FMapped> Contexts;

	float StoreIn = -1;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USoundClass>> SoundClasses;
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> Mix;
	/** Field of view and arm length as the vehicle has them, which the settings change */
	TMap<TWeakObjectPtr<UActorComponent>, float> Bases;
	FDelegateHandle MapLoadedHandle;

	void ReadData();
	void Changed(FName Id);
	void Apply(FName Id);
	void ApplyAll();
	void ApplySound();
	void ApplyPawn(APawn* Pawn);
	void ApplyKeys(FMapped& Mapped);
	void ApplyContexts();
	void OnMapLoaded(UWorld* World);
	/** Not in the editor, whose own picture and sound would change */
	static bool OwnsMachine();
	void SwitchDisplay();

	UFUNCTION()
	void OnPawnChanged(APawn* Pawn, AController* Controller);
};
