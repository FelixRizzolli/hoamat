#include "HoamatSettings.h"

#include "AudioDevice.h"
#include "Camera/CameraComponent.h"
#include "Dom/JsonObject.h"
#include "EnhancedInputLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "HoamatSaveFormat.h"
#include "HoamatSaveLog.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/SlateRenderer.h"
#include "Scalability.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"

namespace
{
	constexpr int32 FileVersion = 1;
	constexpr int32 FileBackups = 1;
	/** Several changes in a row are written once */
	constexpr float StoreDelay = 1;
	/** Field of view that the vehicles are made for. The setting is seen from here. */
	constexpr float NormalFieldOfView = 90;
	const FString VolumePrefix = TEXT("volume_");
	const FName Quality = TEXT("quality");
	const FName WindowMode = TEXT("window_mode");
	const FName Resolution = TEXT("resolution");
	const TCHAR* Custom = TEXT("custom");
	const TCHAR* Native = TEXT("native");

	bool ParseFile(const TArray<uint8>& Bytes, TSharedPtr<FJsonObject>& Out)
	{
		FString Text;
		FFileHelper::BufferToString(Text, Bytes.GetData(), Bytes.Num());
		return FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out) && Out && Out->HasField(TEXT("version"));
	}

	FString NumberText(float Value)
	{
		return FString::SanitizeFloat(Value, 0);
	}

	/** Pushed in both directions, like a stick or the mouse. Triggers only go one way and can stand in for buttons. */
	bool IsTwoWay(const FKey& Key)
	{
		return Key.IsAxis1D() && Key != EKeys::Gamepad_LeftTriggerAxis && Key != EKeys::Gamepad_RightTriggerAxis;
	}

	EWindowMode::Type WindowModeOf(const FString& Value)
	{
		return Value == TEXT("fullscreen") ? EWindowMode::Fullscreen : Value == TEXT("windowed") ? EWindowMode::Windowed : EWindowMode::WindowedFullscreen;
	}
}

UHoamatSettingsSubsystem* UHoamatSettingsSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* Instance = UGameplayStatics::GetGameInstance(WorldContext);
	return Instance ? Instance->GetSubsystem<UHoamatSettingsSubsystem>() : nullptr;
}

bool UHoamatSettingsSubsystem::OwnsMachine()
{
	return !GIsEditor && !IsRunningCommandlet();
}

void UHoamatSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	File = FPaths::ProjectSavedDir() / TEXT("Hoamat/settings.json");
	ReadData();

	Mix = NewObject<USoundMix>(this);
	for (const FHoamatSetting& Setting : Settings)
	{
		const FString Id = Setting.Id.ToString();
		if (Id.StartsWith(VolumePrefix) && Id != TEXT("volume_master"))
		{
			SoundClasses.Add(FName(*Id.Mid(VolumePrefix.Len())), NewObject<USoundClass>(this, FName(*(TEXT("SC_") + Id))));
		}
	}
	GetGameInstance()->GetOnPawnControllerChanged().AddDynamic(this, &UHoamatSettingsSubsystem::OnPawnChanged);
	MapLoadedHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UHoamatSettingsSubsystem::OnMapLoaded);
	Load();
	bReady = true;
}

void UHoamatSettingsSubsystem::Deinitialize()
{
	bReady = false;
	if (ConfirmLeft > 0)
	{
		RevertDisplay();
	}
	if (StoreIn >= 0)
	{
		Store();
	}
	GetGameInstance()->GetOnPawnControllerChanged().RemoveDynamic(this, &UHoamatSettingsSubsystem::OnPawnChanged);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(MapLoadedHandle);
	Super::Deinitialize();
}

TStatId UHoamatSettingsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatSettingsSubsystem, STATGROUP_Tickables);
}

void UHoamatSettingsSubsystem::ReadData()
{
	const auto Text = [](const TSharedPtr<FJsonObject>& From, const TCHAR* Field)
	{
		FString Out;
		From->TryGetStringField(Field, Out);
		return Out;
	};

	const TSharedRef<FJsonObject> Json = HoamatData::Load(TEXT("settings.json"));
	Json->TryGetNumberField(TEXT("confirmSeconds"), ConfirmSeconds);
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Json->TryGetArrayField(TEXT("settings"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> Entry = Value->AsObject();
			FHoamatSetting& Setting = Settings.AddDefaulted_GetRef();
			Setting.Id = FName(*Text(Entry, TEXT("id")));
			Setting.Page = FName(*Text(Entry, TEXT("page")));
			const FString Type = Text(Entry, TEXT("type"));
			Setting.Type = Type == TEXT("slider") ? EHoamatSettingType::Slider : Type == TEXT("choice") ? EHoamatSettingType::Choice : EHoamatSettingType::Switch;
			Entry->TryGetStringArrayField(TEXT("options"), Setting.Options);
			Entry->TryGetBoolField(TEXT("display"), Setting.bDisplay);
			bool bOn = false;
			double Number = 0;
			switch (Setting.Type)
			{
			case EHoamatSettingType::Switch:
				Entry->TryGetBoolField(TEXT("default"), bOn);
				Setting.Default = bOn ? TEXT("1") : TEXT("0");
				break;
			case EHoamatSettingType::Slider:
				Entry->TryGetNumberField(TEXT("min"), Setting.Min);
				Entry->TryGetNumberField(TEXT("max"), Setting.Max);
				Entry->TryGetNumberField(TEXT("step"), Setting.Step);
				Entry->TryGetNumberField(TEXT("default"), Number);
				Setting.Default = NumberText(Number);
				Setting.Unit = FName(*Text(Entry, TEXT("unit")));
				break;
			case EHoamatSettingType::Choice:
				Setting.Default = Text(Entry, TEXT("default"));
				break;
			}
			const TSharedPtr<FJsonObject>* Needs = nullptr;
			if (Entry->TryGetObjectField(TEXT("needs"), Needs) && (*Needs)->Values.Num() > 0)
			{
				const auto First = (*Needs)->Values.CreateConstIterator();
				Setting.NeedsSetting = FName(*FString(First.Key()));
				(*Needs)->TryGetStringArrayField(First.Key(), Setting.NeedsValues);
			}
			Effects.Add(Setting.Id, Entry);
		}
	}
	TArray<FIntPoint> Sizes;
	if (OwnsMachine() && FApp::CanEverRender() && UKismetSystemLibrary::GetSupportedFullscreenResolutions(Sizes))
	{
		if (FHoamatSetting* Setting = Settings.FindByPredicate([](const FHoamatSetting& S) { return S.Id == Resolution; }))
		{
			for (int32 i = Sizes.Num() - 1; i >= 0; --i)
			{
				Setting->Options.AddUnique(FString::Printf(TEXT("%dx%d"), Sizes[i].X, Sizes[i].Y));
			}
		}
	}

	const TSharedRef<FJsonObject> Keyboard = HoamatData::Load(TEXT("controls.json"));
	TArray<FString> Names;
	Keyboard->TryGetStringArrayField(TEXT("reserved"), Names);
	for (const FString& Name : Names)
	{
		Reserved.Add(FKey(*Name));
	}
	if (Keyboard->TryGetArrayField(TEXT("controls"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> Entry = Value->AsObject();
			for (const TCHAR* Column : { TEXT("key1"), TEXT("key2"), TEXT("pad") })
			{
				FString Key;
				if (!Entry->TryGetStringField(Column, Key))
				{
					continue;
				}
				FHoamatControl& Control = Controls.AddDefaulted_GetRef();
				Control.What = FName(*Text(Entry, TEXT("what")));
				Control.Group = FName(*Text(Entry, TEXT("group")));
				Control.Action = FName(*Text(Entry, TEXT("action")));
				Control.Column = Column;
				Control.Id = FName(*FString::Printf(TEXT("%s.%s"), *Control.What.ToString(), Column));
				Control.bGamepad = Control.Column == TEXT("pad");
				Control.Default = Key.IsEmpty() ? EKeys::Invalid : FKey(*Key);
				Control.bAxis = IsTwoWay(Control.Default);
				if (!Key.IsEmpty() && !Control.Default.IsValid())
				{
					UE_LOG(LogHoamatSave, Error, TEXT("controls.json: %s is no key"), *Key);
				}
			}
		}
	}
}

// --- file

void UHoamatSettingsSubsystem::UseForTest(const FString& InFile)
{
	StoreIn = -1;
	File = InFile;
	Load();
}

void UHoamatSettingsSubsystem::Load()
{
	Values.Reset();
	Keys.Reset();
	TSharedPtr<FJsonObject> Json;
	for (const FString& Name : HoamatFiles::Candidates(File, FileBackups))
	{
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *Name, FILEREAD_Silent) && ParseFile(Bytes, Json))
		{
			break;
		}
		Json.Reset();
	}
	if (Json)
	{
		const TSharedPtr<FJsonObject>* Stored = nullptr;
		if (Json->TryGetObjectField(TEXT("values"), Stored))
		{
			for (const auto& Pair : (*Stored)->Values)
			{
				// not checked for the unknown ones: another version of the game may know them
				Values.Add(FName(*FString(Pair.Key)), Pair.Value->AsString());
			}
		}
		if (Json->TryGetObjectField(TEXT("keys"), Stored))
		{
			for (const auto& Pair : (*Stored)->Values)
			{
				const FString Key = Pair.Value->AsString();
				const FName Id(*FString(Pair.Key));
				const FKey Parsed = Key.IsEmpty() ? EKeys::Invalid : FKey(*Key);
				if (Key.IsEmpty() || CanUseKey(Id, Parsed))
				{
					Keys.Add(Id, Parsed);
				}
			}
		}
	}
	// out of range or no longer offered
	for (const FHoamatSetting& Setting : Settings)
	{
		if (const FString* Value = Values.Find(Setting.Id))
		{
			const FString Copy = *Value;
			Values.Remove(Setting.Id);
			const bool bOld = bReady;
			bReady = false;
			SetValue(Setting.Id, Copy);
			bReady = bOld;
		}
	}
	StoreIn = -1;
	ApplyAll();
	OnControlsChanged.Broadcast();
}

void UHoamatSettingsSubsystem::Store()
{
	StoreIn = -1;
	const TSharedRef<FJsonObject> ValuesJson = MakeShared<FJsonObject>();
	for (const TPair<FName, FString>& Pair : Values)
	{
		// not the display values that nobody has confirmed yet
		const FString* Safe = ConfirmLeft > 0 ? Confirmed.Find(Pair.Key) : Shown.Find(Pair.Key);
		ValuesJson->SetStringField(Pair.Key.ToString(), Safe ? *Safe : Pair.Value);
	}
	const TSharedRef<FJsonObject> KeysJson = MakeShared<FJsonObject>();
	for (const TPair<FName, FKey>& Pair : Keys)
	{
		KeysJson->SetStringField(Pair.Key.ToString(), Pair.Value.IsValid() ? Pair.Value.ToString() : FString());
	}
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("version"), FileVersion);
	Json->SetObjectField(TEXT("values"), ValuesJson);
	Json->SetObjectField(TEXT("keys"), KeysJson);
	FString Text;
	FJsonSerializer::Serialize(Json, TJsonWriterFactory<>::Create(&Text));
	const FTCHARToUTF8 Utf8(*Text);
	HoamatFiles::Write(File, TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length()), FileBackups, [](const TArray<uint8>& Bytes)
	{
		TSharedPtr<FJsonObject> Check;
		return ParseFile(Bytes, Check);
	});
}

// --- values

TArray<FName> UHoamatSettingsSubsystem::GetPages() const
{
	TArray<FName> Out;
	for (const FHoamatSetting& Setting : Settings)
	{
		Out.AddUnique(Setting.Page);
	}
	return Out;
}

TArray<FHoamatSetting> UHoamatSettingsSubsystem::GetSettings(FName Page) const
{
	return Settings.FilterByPredicate([Page](const FHoamatSetting& S) { return S.Page == Page; });
}

const FHoamatSetting* UHoamatSettingsSubsystem::Find(FName Id) const
{
	return Settings.FindByPredicate([Id](const FHoamatSetting& S) { return S.Id == Id; });
}

FString UHoamatSettingsSubsystem::GetValue(FName Id) const
{
	if (const FString* Value = Values.Find(Id))
	{
		return *Value;
	}
	const FHoamatSetting* Setting = Find(Id);
	return Setting ? Setting->Default : FString();
}

float UHoamatSettingsSubsystem::GetNumber(FName Id) const
{
	return FCString::Atof(*GetValue(Id));
}

bool UHoamatSettingsSubsystem::IsOn(FName Id) const
{
	return GetValue(Id) == TEXT("1");
}

bool UHoamatSettingsSubsystem::IsDefault(FName Id) const
{
	const FHoamatSetting* Setting = Find(Id);
	return Setting && GetValue(Id) == Setting->Default;
}

bool UHoamatSettingsSubsystem::IsEnabled(FName Id) const
{
	const FHoamatSetting* Setting = Find(Id);
	return Setting && (Setting->NeedsSetting.IsNone() || Setting->NeedsValues.Contains(GetValue(Setting->NeedsSetting)));
}

bool UHoamatSettingsSubsystem::SetNumber(FName Id, float Value)
{
	return SetValue(Id, NumberText(Value));
}

bool UHoamatSettingsSubsystem::SetValue(FName Id, const FString& Value)
{
	const FHoamatSetting* Setting = Find(Id);
	if (!Setting)
	{
		return false;
	}
	FString Clean = Value;
	switch (Setting->Type)
	{
	case EHoamatSettingType::Switch:
		if (Value != TEXT("0") && Value != TEXT("1"))
		{
			return false;
		}
		break;
	case EHoamatSettingType::Slider:
	{
		if (!Value.IsNumeric())
		{
			return false;
		}
		float Number = FCString::Atof(*Value);
		if (Setting->Step > 0)
		{
			Number = Setting->Min + FMath::RoundToFloat((Number - Setting->Min) / Setting->Step) * Setting->Step;
		}
		// without the last digits, so that equal values are equal texts
		Number = FMath::RoundToFloat(FMath::Clamp(Number, Setting->Min, Setting->Max) * 1000) / 1000;
		Clean = NumberText(Number);
		break;
	}
	case EHoamatSettingType::Choice:
		if (!Setting->Options.Contains(Value))
		{
			return false;
		}
		break;
	}
	if (Clean == GetValue(Id))
	{
		return true;
	}
	if (Clean == Setting->Default)
	{
		// a better default of a later version reaches everybody who has not chosen
		Values.Remove(Id);
	}
	else
	{
		Values.Add(Id, Clean);
	}
	if (bReady)
	{
		Changed(Id);
	}
	return true;
}

void UHoamatSettingsSubsystem::Changed(FName Id)
{
	const FHoamatSetting* Setting = Find(Id);
	bool bPreset = false;
	const auto IsPreset = [this](FName Of) { bool b = false; Effects[Of]->TryGetBoolField(TEXT("preset"), b); return b; };

	if (Id == Quality)
	{
		// the overall quality sets all its parts
		const FString Level = GetValue(Quality);
		if (Level != Custom)
		{
			for (const FHoamatSetting& Part : Settings)
			{
				if (IsPreset(Part.Id) && GetValue(Part.Id) != Level)
				{
					if (Level == Part.Default)
					{
						Values.Remove(Part.Id);
					}
					else
					{
						Values.Add(Part.Id, Level);
					}
					Apply(Part.Id);
					OnChanged.Broadcast(Part.Id);
				}
			}
		}
	}
	else
	{
		bPreset = IsPreset(Id);
	}
	if (!Setting->bDisplay)
	{
		Apply(Id);
	}
	StoreIn = StoreDelay;
	OnChanged.Broadcast(Id);

	if (bPreset)
	{
		// one part differs: custom, all the same: that level
		FString Level = GetValue(Id);
		for (const FHoamatSetting& Part : Settings)
		{
			if (IsPreset(Part.Id) && GetValue(Part.Id) != Level)
			{
				Level = Custom;
				break;
			}
		}
		if (GetValue(Quality) != Level)
		{
			Values.Add(Quality, Level);
			OnChanged.Broadcast(Quality);
		}
	}
}

void UHoamatSettingsSubsystem::Reset(FName Id)
{
	if (const FHoamatSetting* Setting = Find(Id))
	{
		SetValue(Id, FString(Setting->Default));
	}
}

void UHoamatSettingsSubsystem::ResetPage(FName Page)
{
	for (const FHoamatSetting& Setting : Settings)
	{
		if (Setting.Page == Page)
		{
			Reset(Setting.Id);
		}
	}
	if (Page == TEXT("controls"))
	{
		ResetKeys();
	}
}

void UHoamatSettingsSubsystem::DetectQuality()
{
	const Scalability::FQualityLevels Levels = Scalability::BenchmarkQualityLevels();
	const TCHAR* Names[] = { TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("epic") };
	const auto Set = [this, &Names](const TCHAR* Id, int32 Level) { SetValue(Id, Names[FMath::Clamp(Level, 0, 3)]); };
	Set(TEXT("view_distance"), Levels.ViewDistanceQuality);
	Set(TEXT("shadows"), Levels.ShadowQuality);
	Set(TEXT("global_illumination"), Levels.GlobalIlluminationQuality);
	Set(TEXT("reflections"), Levels.ReflectionQuality);
	Set(TEXT("textures"), Levels.TextureQuality);
	Set(TEXT("effects"), Levels.EffectsQuality);
	Set(TEXT("foliage"), Levels.FoliageQuality);
	Set(TEXT("terrain"), Levels.LandscapeQuality);
	Set(TEXT("shading"), Levels.ShadingQuality);
	Set(TEXT("post_processing"), Levels.PostProcessQuality);
	Set(TEXT("anti_aliasing_quality"), Levels.AntiAliasingQuality);
}

// --- effects

void UHoamatSettingsSubsystem::ApplyAll()
{
	if (OwnsMachine())
	{
		// the engine has opened the window with its own copy of these, made at the last ApplyDisplay
		for (const FHoamatSetting& Setting : Settings)
		{
			if (Setting.bDisplay)
			{
				Shown.Add(Setting.Id, GetValue(Setting.Id));
			}
		}
	}
	for (const FHoamatSetting& Setting : Settings)
	{
		if (!Setting.bDisplay && !Setting.Id.ToString().StartsWith(VolumePrefix))
		{
			Apply(Setting.Id);
		}
	}
	ApplySound();
}

void UHoamatSettingsSubsystem::Apply(FName Id)
{
	const FString Value = GetValue(Id);
	const FString Name = Id.ToString();

	const TSharedPtr<FJsonObject>* Variables = nullptr;
	if (OwnsMachine() && Effects[Id]->TryGetObjectField(TEXT("cvars"), Variables))
	{
		for (const auto& Pair : (*Variables)->Values)
		{
			// the value itself when the table does not translate it
			FString Text = Value;
			Pair.Value->AsObject()->TryGetStringField(Value, Text);
			if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(*FString(Pair.Key)))
			{
				Variable->Set(*Text, ECVF_SetByGameSetting);
			}
			else
			{
				UE_LOG(LogHoamatSave, Warning, TEXT("settings.json: there is no console variable %s"), *FString(Pair.Key));
			}
		}
	}

	if (Name.StartsWith(VolumePrefix))
	{
		ApplySound();
	}
	else if (Id == TEXT("field_of_view") || Id == TEXT("camera_distance") || Id == TEXT("vibration"))
	{
		const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
		if (Player && Player->GetPawn())
		{
			ApplyPawn(Player->GetPawn());
		}
	}
	else if (Id == TEXT("mouse_sensitivity") || Id == TEXT("stick_sensitivity") || Id == TEXT("stick_dead_zone"))
	{
		ApplyContexts();
	}
	else if (!OwnsMachine())
	{
		return;
	}
	else if (Id == TEXT("brightness"))
	{
		if (GEngine)
		{
			GEngine->DisplayGamma = GetNumber(Id);
		}
	}
	else if (Id == TEXT("mute_in_background"))
	{
		FApp::SetUnfocusedVolumeMultiplier(IsOn(Id) ? 0 : 1);
	}
	else if (Id == TEXT("subtitles"))
	{
		if (GEngine)
		{
			GEngine->bSubtitlesEnabled = IsOn(Id);
		}
	}
	else if (Id == TEXT("language"))
	{
		FInternationalization& Texts = FInternationalization::Get();
		Texts.SetCurrentCulture(Value == TEXT("system") ? Texts.GetDefaultCulture()->GetName() : Value);
	}
	else if (Id == TEXT("color_filter") || Id == TEXT("color_filter_strength"))
	{
		if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
		{
			const FString Filter = GetValue(TEXT("color_filter"));
			const EColorVisionDeficiency Type = Filter == TEXT("deuteranopia") ? EColorVisionDeficiency::Deuteranope
				: Filter == TEXT("protanopia") ? EColorVisionDeficiency::Protanope
				: Filter == TEXT("tritanopia") ? EColorVisionDeficiency::Tritanope : EColorVisionDeficiency::NormalVision;
			// corrects the colours for the player, does not show what he sees
			FSlateApplication::Get().GetRenderer()->SetColorVisionDeficiencyType(Type, FMath::RoundToInt(GetNumber(TEXT("color_filter_strength")) * 10), true, false);
		}
	}
}

void UHoamatSettingsSubsystem::ApplySound()
{
	UWorld* World = GetWorld();
	FAudioDevice* Device = World && OwnsMachine() ? World->GetAudioDeviceRaw() : nullptr;
	if (!Device)
	{
		return;
	}
	Device->SetTransientPrimaryVolume(GetNumber(TEXT("volume_master")));
	for (const TPair<FName, TObjectPtr<USoundClass>>& Pair : SoundClasses)
	{
		Device->RegisterSoundClass(Pair.Value);
		UGameplayStatics::SetSoundMixClassOverride(World, Mix, Pair.Value, GetNumber(FName(*(VolumePrefix + Pair.Key.ToString()))), 1, 0.1f, true);
	}
	UGameplayStatics::PushSoundMixModifier(World, Mix);
}

USoundClass* UHoamatSettingsSubsystem::GetSoundClass(FName Group) const
{
	return SoundClasses.FindRef(Group);
}

void UHoamatSettingsSubsystem::ApplyPawn(APawn* Pawn)
{
	for (auto It = Bases.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	const float Wider = GetNumber(TEXT("field_of_view")) - NormalFieldOfView;
	Pawn->ForEachComponent<UCameraComponent>(false, [this, Wider](UCameraComponent* Camera)
	{
		Camera->SetFieldOfView(FMath::Clamp(Bases.FindOrAdd(Camera, Camera->FieldOfView) + Wider, 20.f, 150.f));
	});
	Pawn->ForEachComponent<USpringArmComponent>(false, [this](USpringArmComponent* Arm)
	{
		Arm->TargetArmLength = Bases.FindOrAdd(Arm, Arm->TargetArmLength) * GetNumber(TEXT("camera_distance"));
	});
	if (APlayerController* Player = Cast<APlayerController>(Pawn->GetController()))
	{
		Player->bForceFeedbackEnabled = IsOn(TEXT("vibration"));
	}
}

void UHoamatSettingsSubsystem::OnPawnChanged(APawn* Pawn, AController* Controller)
{
	if (Pawn && Controller && Controller->IsLocalPlayerController())
	{
		ApplyPawn(Pawn);
	}
}

void UHoamatSettingsSubsystem::OnMapLoaded(UWorld* World)
{
	if (World && World->GetGameInstance() == GetGameInstance())
	{
		ApplySound();
	}
}

// --- display

bool UHoamatSettingsSubsystem::IsDisplayPending() const
{
	for (const TPair<FName, FString>& Pair : Shown)
	{
		if (GetValue(Pair.Key) != Pair.Value)
		{
			return true;
		}
	}
	return false;
}

void UHoamatSettingsSubsystem::ApplyDisplay()
{
	if (!IsDisplayPending())
	{
		return;
	}
	if (ConfirmLeft <= 0)
	{
		Confirmed = Shown;
	}
	for (TPair<FName, FString>& Pair : Shown)
	{
		Pair.Value = GetValue(Pair.Key);
	}
	SwitchDisplay();
	ConfirmLeft = ConfirmSeconds;
	OnDisplayConfirm.Broadcast(ConfirmLeft);
}

void UHoamatSettingsSubsystem::ConfirmDisplay()
{
	if (ConfirmLeft <= 0)
	{
		return;
	}
	ConfirmLeft = 0;
	if (UGameUserSettings* Engine = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		// from here the engine takes them when it opens the window at the next start
		Engine->ConfirmVideoMode();
		Engine->ScalabilityQuality = Scalability::GetQualityLevels();
		Engine->SaveSettings();
	}
	Store();
	OnDisplayConfirm.Broadcast(0);
}

void UHoamatSettingsSubsystem::RevertDisplay()
{
	if (ConfirmLeft <= 0)
	{
		// nothing switched yet, only forget what was chosen
		for (const TPair<FName, FString>& Pair : TMap<FName, FString>(Shown))
		{
			SetValue(Pair.Key, Pair.Value);
		}
		return;
	}
	ConfirmLeft = 0;
	Shown = Confirmed;
	for (const TPair<FName, FString>& Pair : Confirmed)
	{
		SetValue(Pair.Key, Pair.Value);
	}
	SwitchDisplay();
	OnDisplayConfirm.Broadcast(0);
}

void UHoamatSettingsSubsystem::SwitchDisplay()
{
	UGameUserSettings* Engine = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Engine || !OwnsMachine())
	{
		return;
	}
	const EWindowMode::Type Mode = WindowModeOf(Shown.FindRef(WindowMode));
	FIntPoint Size = Engine->GetDesktopResolution();
	FString Width;
	FString Height;
	if (Mode != EWindowMode::WindowedFullscreen && Shown.FindRef(Resolution).Split(TEXT("x"), &Width, &Height))
	{
		Size = FIntPoint(FCString::Atoi(*Width), FCString::Atoi(*Height));
	}
	Engine->SetFullscreenMode(Mode);
	Engine->SetScreenResolution(Size);
	Engine->ApplyResolutionSettings(false);
}

void UHoamatSettingsSubsystem::Tick(float DeltaSeconds)
{
	if (ConfirmLeft > 0)
	{
		// after the switch the first frame can take long, that must not eat the time to answer
		const float Before = ConfirmLeft;
		ConfirmLeft -= FMath::Min(DeltaSeconds, 0.1f);
		if (ConfirmLeft <= 0)
		{
			ConfirmLeft = KINDA_SMALL_NUMBER;
			RevertDisplay();
		}
		else if (FMath::CeilToInt(Before) != FMath::CeilToInt(ConfirmLeft))
		{
			OnDisplayConfirm.Broadcast(ConfirmLeft);
		}
	}
	if (StoreIn >= 0)
	{
		StoreIn -= DeltaSeconds;
		if (StoreIn < 0)
		{
			Store();
		}
	}
}

// --- keys

FKey UHoamatSettingsSubsystem::GetKey(FName Control) const
{
	if (const FKey* Key = Keys.Find(Control))
	{
		return *Key;
	}
	const FHoamatControl* Found = Controls.FindByPredicate([Control](const FHoamatControl& C) { return C.Id == Control; });
	return Found ? Found->Default : EKeys::Invalid;
}

bool UHoamatSettingsSubsystem::CanUseKey(FName Control, FKey Key) const
{
	const FHoamatControl* Found = Controls.FindByPredicate([Control](const FHoamatControl& C) { return C.Id == Control; });
	return Found && Key.IsValid() && !Reserved.Contains(Key) && !Key.IsTouch() && !Key.IsAxis2D() && !Key.IsAxis3D()
		&& Key.IsGamepadKey() == Found->bGamepad && IsTwoWay(Key) == Found->bAxis;
}

TArray<FName> UHoamatSettingsSubsystem::GetConflicts(FName Control, FKey Key) const
{
	TArray<FName> Out;
	const FHoamatControl* This = Controls.FindByPredicate([Control](const FHoamatControl& C) { return C.Id == Control; });
	const auto Together = [This, &Key](const FHoamatControl& Other)
	{
		if (!This || This->IsOnFoot() == Other.IsOnFoot())
		{
			return true;
		}
		const FHoamatControl& Rest = This->IsOnFoot() ? Other : *This;
		return Rest.Group == TEXT("general") && !Key.IsGamepadKey();
	};
	for (const FHoamatControl& Other : Controls)
	{
		if (Key.IsValid() && Other.Id != Control && GetKey(Other.Id) == Key && Together(Other))
		{
			Out.Add(Other.Id);
		}
	}
	return Out;
}

bool UHoamatSettingsSubsystem::IsUsedOnFoot(FKey Key) const
{
	return Key.IsValid() && Controls.ContainsByPredicate([this, &Key](const FHoamatControl& C) { return C.IsOnFoot() && GetKey(C.Id) == Key; });
}

bool UHoamatSettingsSubsystem::SetKey(FName Control, FKey Key, bool bTakeOver)
{
	const FHoamatControl* Found = Controls.FindByPredicate([Control](const FHoamatControl& C) { return C.Id == Control; });
	if (!Found || (Key.IsValid() && !CanUseKey(Control, Key)))
	{
		return false;
	}
	if (bTakeOver)
	{
		for (const FName& Other : GetConflicts(Control, Key))
		{
			Keys.Add(Other, EKeys::Invalid);
		}
	}
	if (Key == Found->Default)
	{
		Keys.Remove(Control);
	}
	else
	{
		Keys.Add(Control, Key);
	}
	StoreIn = StoreDelay;
	ApplyContexts();
	OnControlsChanged.Broadcast();
	return true;
}

void UHoamatSettingsSubsystem::ResetKeys()
{
	Keys.Reset();
	StoreIn = StoreDelay;
	ApplyContexts();
	OnControlsChanged.Broadcast();
}

void UHoamatSettingsSubsystem::UseContext(UInputMappingContext* Context)
{
	if (!Context)
	{
		return;
	}
	Contexts.RemoveAll([Context](const FMapped& M) { return !M.Context.IsValid() || M.Context == Context; });
	FMapped& Mapped = Contexts.AddDefaulted_GetRef();
	Mapped.Context = Context;

	TSet<int32> Used;
	for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
	{
		const int32 Index = Controls.IndexOfByPredicate([&Mapping](const FHoamatControl& C)
		{
			return Mapping.Action && C.Action == Mapping.Action->GetFName() && C.Default == Mapping.Key;
		});
		// whole sticks and the whole mouse cannot be given to anything else
		if (Index < 0 && !Mapping.Key.IsAxis2D())
		{
			UE_LOG(LogHoamatSave, Warning, TEXT("controls.json does not have %s for %s"), *Mapping.Key.ToString(), *GetNameSafe(Mapping.Action));
		}
		Mapped.Indices.Add(Index);
		Used.Add(Index);
	}
	// the second keys that are empty at first: like the first key of the same control
	const int32 Own = Mapped.Indices.Num();
	for (int32 i = 0; i < Controls.Num(); ++i)
	{
		if (Used.Contains(i) || Controls[i].Default.IsValid())
		{
			continue;
		}
		for (int32 j = 0; j < Own; ++j)
		{
			if (Mapped.Indices[j] >= 0 && Controls[Mapped.Indices[j]].What == Controls[i].What)
			{
				const FEnhancedActionKeyMapping Like = Context->GetMappings()[j];
				FEnhancedActionKeyMapping& New = Context->MapKey(Like.Action, EKeys::Invalid);
				New.Modifiers = Like.Modifiers;
				New.Triggers = Like.Triggers;
				Mapped.Indices.Add(i);
				break;
			}
		}
	}
	ApplyKeys(Mapped);
}

void UHoamatSettingsSubsystem::ApplyContexts()
{
	Contexts.RemoveAll([](const FMapped& M) { return !M.Context.IsValid(); });
	for (FMapped& Mapped : Contexts)
	{
		ApplyKeys(Mapped);
	}
}

void UHoamatSettingsSubsystem::ApplyKeys(FMapped& Mapped)
{
	UInputMappingContext* Context = Mapped.Context.Get();
	for (int32 i = 0; i < Mapped.Indices.Num(); ++i)
	{
		FEnhancedActionKeyMapping& Mapping = Context->GetMapping(i);
		for (UInputModifier* Modifier : Mapping.Modifiers)
		{
			if (UInputModifierDeadZone* DeadZone = Cast<UInputModifierDeadZone>(Modifier))
			{
				DeadZone->LowerThreshold = GetNumber(TEXT("stick_dead_zone"));
			}
		}
		if (Mapped.Indices[i] < 0)
		{
			continue;
		}
		const FHoamatControl& Control = Controls[Mapped.Indices[i]];
		Mapping.Key = GetKey(Control.Id);
		if (Control.What == TEXT("look"))
		{
			TWeakObjectPtr<UInputModifierScalar>& Scale = Mapped.Scales.FindOrAdd(i);
			if (!Scale.IsValid())
			{
				Scale = NewObject<UInputModifierScalar>(Context);
				Mapping.Modifiers.Add(Scale.Get());
			}
			Scale->Scalar = FVector(GetNumber(Control.bGamepad ? TEXT("stick_sensitivity") : TEXT("mouse_sensitivity")));
		}
	}
	UEnhancedInputLibrary::RequestRebuildControlMappingsUsingContext(Context, true);
}
