#include "HoamatSaveSubsystem.h"

#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GeneralProjectSettings.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HoamatProgress.h"
#include "HoamatSaveLog.h"
#include "HoamatSaveWorld.h"
#include "HoamatSettings.h"
#include "HoamatStanding.h"
#include "HoamatThumbnail.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "JsonObjectConverter.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

namespace
{
	const TCHAR* Extension = TEXT(".hsave");
	/** The only quick save of all games in older versions, and of a map that was opened without a game */
	const TCHAR* QuickSlot = TEXT("quick");
	const TCHAR* QuickPrefix = TEXT("quick-");
	const TCHAR* AutoPrefix = TEXT("auto-");
	const TCHAR* ManualPrefix = TEXT("slot-");
	const FName WorldBlock = TEXT("world");
	constexpr int32 WorldVersion = 1;

	/** Speed is compared over this time, so that single frames on a bump are no crash */
	constexpr float MotionStep = 0.1f;

	FString ShortId(const FGuid& Game)
	{
		return Game.ToString(EGuidFormats::DigitsLower).Left(8);
	}

	EHoamatSlotKind KindOf(const FString& Slot)
	{
		return Slot == QuickSlot || Slot.StartsWith(QuickPrefix) ? EHoamatSlotKind::Quick : Slot.StartsWith(AutoPrefix) ? EHoamatSlotKind::Auto : EHoamatSlotKind::Manual;
	}

	FString MapOf(const UWorld* World)
	{
		return World ? UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) : FString();
	}

	void PutBlock(FJsonObject& Blocks, FName Name, int32 Version, const TSharedRef<FJsonObject>& Data)
	{
		const TSharedRef<FJsonObject> Block = MakeShared<FJsonObject>();
		Block->SetNumberField(TEXT("version"), Version);
		Block->SetObjectField(TEXT("data"), Data);
		Blocks.SetObjectField(Name.ToString(), Block);
	}

	TSharedPtr<FJsonObject> TakeBlock(const FJsonObject* Blocks, FName Name, int32& Version)
	{
		const TSharedPtr<FJsonObject>* Block = nullptr;
		const TSharedPtr<FJsonObject>* Data = nullptr;
		if (!Blocks || !Blocks->TryGetObjectField(Name.ToString(), Block) || !(*Block)->TryGetObjectField(TEXT("data"), Data))
		{
			return nullptr;
		}
		(*Block)->TryGetNumberField(TEXT("version"), Version);
		return *Data;
	}

	TArray<uint8> ToJpeg(const TArray<FColor>& Pixels, FIntPoint Size, int32 Quality)
	{
		TArray64<uint8> Out;
		if (Pixels.Num() == Size.X * Size.Y && Pixels.Num() > 0)
		{
			const FImageView View(Pixels.GetData(), Size.X, Size.Y);
			FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CompressImage(Out, EImageFormat::JPEG, View, Quality);
		}
		return TArray<uint8>(Out);
	}
}

// --- structs as JSON

bool UHoamatSaveSubsystem::StructToJson(const UScriptStruct* Type, const void* Value, FJsonObject& Out)
{
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!FJsonObjectConverter::UStructToJsonObject(Type, Value, Json, 0, CPF_Transient))
	{
		return false;
	}
	Out.Values = MoveTemp(Json->Values);
	return true;
}

bool UHoamatSaveSubsystem::JsonToStruct(const FJsonObject& In, const UScriptStruct* Type, void* Value)
{
	return FJsonObjectConverter::JsonAttributesToUStruct(In.Values, Type, Value, 0, CPF_Transient);
}

// --- life

UHoamatSaveSubsystem* UHoamatSaveSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* Instance = UGameplayStatics::GetGameInstance(WorldContext);
	return Instance ? Instance->GetSubsystem<UHoamatSaveSubsystem>() : nullptr;
}

void UHoamatSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadTuning();
	Folder = FPaths::ProjectSavedDir() / TEXT("SaveGames/Hoamat");
	Results = MakeShared<FResults>();
	Pipe = MakeUnique<UE::Tasks::FPipe>(UE_SOURCE_LOCATION);
	// used on the other thread, where modules cannot be loaded
	FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));

	MapLoadedHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UHoamatSaveSubsystem::OnMapLoaded);
	if (GEngine)
	{
		TravelFailedHandle = GEngine->OnTravelFailure().AddUObject(this, &UHoamatSaveSubsystem::OnTravelFailed);
	}
	ScanFolder();
	bReady = true;
}

void UHoamatSaveSubsystem::Deinitialize()
{
	Flush();
	bReady = false;
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(MapLoadedHandle);
	if (GEngine)
	{
		GEngine->OnTravelFailure().Remove(TravelFailedHandle);
	}
	Camera.Reset();
	Blocks.Reset();
	Super::Deinitialize();
}

TStatId UHoamatSaveSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatSaveSubsystem, STATGROUP_Tickables);
}

void UHoamatSaveSubsystem::LoadTuning()
{
	const TSharedRef<FJsonObject> Json = HoamatData::Load(TEXT("save.json"));
	Json->TryGetNumberField(TEXT("backups"), Tuning.Backups);
	Json->TryGetNumberField(TEXT("autoSlots"), Tuning.AutoSlots);
	Json->TryGetNumberField(TEXT("autoGapSeconds"), Tuning.AutoGap);
	Json->TryGetNumberField(TEXT("autoRetrySeconds"), Tuning.AutoRetry);
	Json->TryGetNumberField(TEXT("autoMaxAttention"), Tuning.AutoMaxAttention);
	Json->TryGetNumberField(TEXT("safeSeconds"), Tuning.SafeSeconds);
	Json->TryGetNumberField(TEXT("crashAcceleration"), Tuning.CrashAcceleration);
	Json->TryGetNumberField(TEXT("snapshotSeconds"), Tuning.SnapshotSeconds);
	Json->TryGetNumberField(TEXT("streamingTimeoutSeconds"), Tuning.StreamingTimeout);
	Json->TryGetBoolField(TEXT("restoreSpeed"), Tuning.bRestoreSpeed);
	Json->TryGetStringField(TEXT("startMap"), Tuning.StartMap);
	const TSharedPtr<FJsonObject>* Picture = nullptr;
	if (Json->TryGetObjectField(TEXT("thumbnail"), Picture))
	{
		(*Picture)->TryGetNumberField(TEXT("width"), Tuning.ThumbnailSize.X);
		(*Picture)->TryGetNumberField(TEXT("height"), Tuning.ThumbnailSize.Y);
		(*Picture)->TryGetNumberField(TEXT("quality"), Tuning.ThumbnailQuality);
		(*Picture)->TryGetNumberField(TEXT("waitSeconds"), Tuning.ThumbnailWait);
	}
	Tuning.AutoSlots = FMath::Max(Tuning.AutoSlots, 1);
	Tuning.ThumbnailSize = Tuning.ThumbnailSize.ComponentMax(FIntPoint(16, 16));
}

void UHoamatSaveSubsystem::UseForTest(const FString& InFolder, const FHoamatSaveFormat& InFormat)
{
	Flush();
	Folder = InFolder;
	Format = InFormat;
	Thumbnails.Reset();
	ScanFolder();
	OnSlotsChanged.Broadcast();
}

FString UHoamatSaveSubsystem::FileOf(const FString& Slot) const
{
	return Folder / Slot + Extension;
}

APawn* UHoamatSaveSubsystem::PlayerPawn() const
{
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController(GetWorld());
	return Player ? Player->GetPawn() : nullptr;
}

IHoamatSaveWorld* UHoamatSaveSubsystem::SaveWorld() const
{
	const UWorld* World = GetWorld();
	return World ? Cast<IHoamatSaveWorld>(World->GetAuthGameMode()) : nullptr;
}

void UHoamatSaveSubsystem::Launch(TFunction<void()> Work, TFunction<void()> Then)
{
	// one after the other, so that a read sees the write before it
	Pipe->Launch(UE_SOURCE_LOCATION, [Work = MoveTemp(Work), Then = MoveTemp(Then), Results = Results]() mutable
	{
		Work();
		Results->Enqueue(MoveTemp(Then));
	}, UE::Tasks::ETaskPriority::BackgroundNormal);
}

void UHoamatSaveSubsystem::TakeResults()
{
	TFunction<void()> Then;
	while (Results->Dequeue(Then))
	{
		Then();
	}
}

void UHoamatSaveSubsystem::Flush()
{
	if (!Pipe)
	{
		return;
	}
	const TArray<TSharedPtr<FPending>> Now = MoveTemp(WaitingForPicture);
	WaitingForPicture.Reset();
	for (const TSharedPtr<FPending>& Pending : Now)
	{
		WritePending(Pending);
	}
	Pipe->WaitUntilEmpty();
	TakeResults();
}

void UHoamatSaveSubsystem::Tick(float DeltaSeconds)
{
	TakeResults();

	if (WaitingForPicture.Num() > 0)
	{
		TArray<FColor> Picture;
		const bool bTaken = Camera && Camera->Take(Picture);
		for (int32 i = WaitingForPicture.Num() - 1; i >= 0; --i)
		{
			const TSharedPtr<FPending> Pending = WaitingForPicture[i];
			if (bTaken || FPlatformTime::Seconds() > Pending->Deadline)
			{
				Pending->Picture = Picture;
				WaitingForPicture.RemoveAt(i);
				WritePending(Pending);
			}
		}
	}

	if (IsLoading())
	{
		ContinueLoading();
		return;
	}
	const UWorld* World = GetWorld();
	if (World && !World->IsPaused() && SaveWorld())
	{
		WatchSafety(DeltaSeconds);
		WatchAutoSave(DeltaSeconds);
	}
}

// --- slots

void UHoamatSaveSubsystem::ScanFolder()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*")), true, false);
	TSet<FString> Names;
	for (const FString& File : Files)
	{
		// also those of which only a backup is left
		const int32 End = File.Find(Extension);
		if (End > 0)
		{
			Names.Add(File.Left(End));
		}
	}
	Slots.Reset();
	for (const FString& Slot : Names)
	{
		FHoamatSlotInfo Best;
		EHoamatSaveResult State = EHoamatSaveResult::Damaged;
		const FString Main = FileOf(Slot);
		for (const FString& File : HoamatFiles::Candidates(Main, Tuning.Backups))
		{
			FHoamatSlotInfo Info;
			const EHoamatSaveResult Result = Format.ReadInfo(File, Info);
			if (Result == EHoamatSaveResult::Ok || Result == EHoamatSaveResult::TooNew)
			{
				Best = Info;
				State = Result == EHoamatSaveResult::Ok && File != Main ? EHoamatSaveResult::OkFromBackup : Result;
				break;
			}
		}
		// the name of the file counts, players copy and rename files
		Best.Slot = Slot;
		Best.Kind = KindOf(Slot);
		Best.State = State;
		Slots.Add(Best);
	}
	SortSlots();
}

void UHoamatSaveSubsystem::SortSlots()
{
	Slots.StableSort([](const FHoamatSlotInfo& A, const FHoamatSlotInfo& B) { return A.Saved > B.Saved; });
}

void UHoamatSaveSubsystem::RefreshSlots()
{
	Launch([] {}, [this]
	{
		Thumbnails.Reset();
		ScanFolder();
		OnSlotsChanged.Broadcast();
	});
}

bool UHoamatSaveSubsystem::FindSlot(const FString& Slot, FHoamatSlotInfo& Out) const
{
	const FHoamatSlotInfo* Found = Slots.FindByPredicate([&Slot](const FHoamatSlotInfo& S) { return S.Slot == Slot; });
	if (Found)
	{
		Out = *Found;
	}
	return Found != nullptr;
}

UTexture2D* UHoamatSaveSubsystem::GetThumbnail(const FString& Slot)
{
	if (const TObjectPtr<UTexture2D>* Known = Thumbnails.Find(Slot))
	{
		return *Known;
	}
	UTexture2D* Texture = nullptr;
	for (const FString& File : HoamatFiles::Candidates(FileOf(Slot), Tuning.Backups))
	{
		FHoamatSlotInfo Info;
		TArray<uint8> Picture;
		if (Format.ReadInfo(File, Info, &Picture) == EHoamatSaveResult::Ok)
		{
			Texture = Picture.Num() > 0 ? FImageUtils::ImportBufferAsTexture2D(Picture) : nullptr;
			break;
		}
	}
	Thumbnails.Add(Slot, Texture);
	return Texture;
}

void UHoamatSaveSubsystem::DeleteSlot(const FString& Slot)
{
	Launch([File = FileOf(Slot), Backups = Tuning.Backups] { HoamatFiles::Delete(File, Backups); }, [this, Slot]
	{
		Thumbnails.Remove(Slot);
		Slots.RemoveAll([&Slot](const FHoamatSlotInfo& S) { return S.Slot == Slot; });
		OnSlotsChanged.Broadcast();
	});
}

void UHoamatSaveSubsystem::RenameSlot(const FString& Slot, const FString& Name)
{
	const TSharedRef<EHoamatSaveResult> Result = MakeShared<EHoamatSaveResult>(EHoamatSaveResult::Ok);
	++Running;
	OnSaveStarted.Broadcast(Slot, KindOf(Slot));
	Launch([Result, Name, File = FileOf(Slot), Format = Format, Backups = Tuning.Backups]
	{
		FHoamatSaveData Data;
		*Result = Format.ReadFile(File, Backups, Data);
		if (*Result == EHoamatSaveResult::Ok || *Result == EHoamatSaveResult::OkFromBackup)
		{
			Data.Info.Name = Name;
			TArray<uint8> Bytes;
			const bool bWritten = Format.Write(Data, Bytes) && HoamatFiles::Write(File, Bytes, 0, [&Format](const TArray<uint8>& Written)
			{
				FHoamatSaveData Check;
				return Format.Read(Written, Check) == EHoamatSaveResult::Ok;
			});
			*Result = bWritten ? EHoamatSaveResult::Ok : EHoamatSaveResult::WriteFailed;
		}
	}, [this, Result, Slot]
	{
		--Running;
		if (*Result == EHoamatSaveResult::Ok)
		{
			ScanFolder();
			OnSlotsChanged.Broadcast();
		}
		OnSaveFinished.Broadcast(Slot, KindOf(Slot), *Result);
	});
}

// --- saving

bool UHoamatSaveSubsystem::CanSave() const
{
	FHoamatWorldState State;
	const IHoamatSaveWorld* World = SaveWorld();
	return !IsLoading() && World && World->CaptureWorld(State);
}

FString UHoamatSaveSubsystem::SaveNew(const FString& Name)
{
	const FString Slot = ManualPrefix + FGuid::NewGuid().ToString(EGuidFormats::DigitsLower).Left(12);
	Save(Slot, EHoamatSlotKind::Manual, Name);
	return Slot;
}

void UHoamatSaveSubsystem::SaveTo(const FString& Slot, const FString& Name)
{
	FHoamatSlotInfo Old;
	Save(Slot, KindOf(Slot), Name.IsEmpty() && FindSlot(Slot, Old) ? Old.Name : Name);
}

void UHoamatSaveSubsystem::QuickSave()
{
	Save(OwnQuickSlot(), EHoamatSlotKind::Quick, FString());
}

FString UHoamatSaveSubsystem::OwnQuickSlot() const
{
	return Game.IsValid() ? QuickPrefix + ShortId(Game) : FString(QuickSlot);
}

void UHoamatSaveSubsystem::RequestAutoSave(FName Reason)
{
	if (AutoReason.IsNone())
	{
		AutoReason = Reason.IsNone() ? FName(TEXT("event")) : Reason;
	}
}

void UHoamatSaveSubsystem::AutoSaveNow()
{
	const UHoamatSettingsSubsystem* Settings = GetGameInstance()->GetSubsystem<UHoamatSettingsSubsystem>();
	if (AutoBlockers.IsEmpty() && (!Settings || Settings->IsOn(TEXT("autosave"))))
	{
		Save(NextAutoSlot(), EHoamatSlotKind::Auto, FString());
	}
}

void UHoamatSaveSubsystem::BlockAutoSave(FName Who, bool bBlock)
{
	if (bBlock)
	{
		AutoBlockers.Add(Who);
	}
	else
	{
		AutoBlockers.Remove(Who);
	}
}

FString UHoamatSaveSubsystem::NextAutoSlot() const
{
	const FString Prefix = AutoPrefix + (Game.IsValid() ? ShortId(Game) + TEXT("-") : FString());
	FString Oldest;
	FDateTime When = FDateTime::MaxValue();
	for (int32 i = 1; i <= Tuning.AutoSlots; ++i)
	{
		const FString Slot = Prefix + FString::FromInt(i);
		FHoamatSlotInfo Info;
		if (!FindSlot(Slot, Info))
		{
			return Slot;
		}
		// a damaged one has no date and goes first
		if (Info.Saved < When)
		{
			When = Info.Saved;
			Oldest = Slot;
		}
	}
	return Oldest;
}

void UHoamatSaveSubsystem::Save(const FString& Slot, EHoamatSlotKind Kind, const FString& Name)
{
	const auto Refuse = [this, &Slot, Kind](EHoamatSaveResult Result)
	{
		UE_LOG(LogHoamatSave, Display, TEXT("Not saved to %s: %s"), *Slot, *UEnum::GetValueAsString(Result));
		OnSaveFinished.Broadcast(Slot, Kind, Result);
	};
	if (IsLoading())
	{
		return Refuse(EHoamatSaveResult::Busy);
	}
	const IHoamatSaveWorld* World = SaveWorld();
	FHoamatWorldState State;
	if (!World || !World->CaptureWorld(State))
	{
		return Refuse(EHoamatSaveResult::NoWorld);
	}
	if (!IsSafe() || !World->IsOnGround())
	{
		if (!SafeState)
		{
			return Refuse(EHoamatSaveResult::NotSafe);
		}
		State = *SafeState;
		// nobody wants to start into the same crash
		for (FHoamatVehicleState& Vehicle : State.Vehicles)
		{
			Vehicle.Velocity = Vehicle.Spin = FVector::ZeroVector;
		}
	}
	State.Map = MapOf(GetWorld());

	const TSharedPtr<FPending> Pending = MakeShared<FPending>();
	Pending->Data.Blocks = MakeShared<FJsonObject>();
	if (Loaded)
	{
		Pending->Data.Blocks->Values = Loaded->Values;
	}
	const TSharedRef<FJsonObject> WorldJson = MakeShared<FJsonObject>();
	StructToJson(FHoamatWorldState::StaticStruct(), &State, *WorldJson);
	PutBlock(*Pending->Data.Blocks, WorldBlock, WorldVersion, WorldJson);
	for (const TPair<FName, FHoamatBlock>& Block : Blocks)
	{
		const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
		if (Block.Value.Capture && Block.Value.Capture(*Data))
		{
			PutBlock(*Pending->Data.Blocks, Block.Key, Block.Value.Version, Data);
		}
		else
		{
			Pending->Data.Blocks->RemoveField(Block.Key.ToString());
		}
	}

	FHoamatSlotInfo& Info = Pending->Data.Info;
	Info.Slot = Slot;
	Info.Kind = Kind;
	Info.Name = Name;
	Info.Saved = FDateTime::UtcNow();
	Info.GameVersion = GetDefault<UGeneralProjectSettings>()->ProjectVersion;
	Info.Map = State.Map;
	Info.Game = Game;
	Info.GameName = GameName;
	Info.GameNumber = GameNumber;
	if (const FHoamatVehicleState* Vehicle = State.Driven())
	{
		Info.Vehicle = Vehicle->Vehicle;
		Info.VehicleName = Vehicle->DisplayName;
	}
	if (const UHoamatProgressSubsystem* Progress = GetGameInstance()->GetSubsystem<UHoamatProgressSubsystem>())
	{
		Info.Place = Progress->NearestPlace(State.PlayerLocation);
		Info.PlaytimeSeconds = Progress->GetState().PlaytimeSeconds;
		Info.DistanceKm = Progress->GetTotalDistance() / 1000;
	}

	++Running;
	if (Kind == EHoamatSlotKind::Auto)
	{
		AutoAge = 0;
		AutoReason = NAME_None;
	}
	OnSaveStarted.Broadcast(Slot, Kind);

	if (FApp::CanEverRender())
	{
		if (!Camera)
		{
			Camera = FSceneViewExtensions::NewExtension<FHoamatThumbnail>();
		}
		Camera->Request(Tuning.ThumbnailSize);
		Pending->Deadline = FPlatformTime::Seconds() + Tuning.ThumbnailWait;
		WaitingForPicture.Add(Pending);
	}
	else
	{
		WritePending(Pending);
	}
}

void UHoamatSaveSubsystem::WritePending(const TSharedPtr<FPending>& Pending)
{
	const TSharedRef<bool> bWritten = MakeShared<bool>(false);
	const FString File = FileOf(Pending->Data.Info.Slot);
	Launch([Pending, bWritten, File, Format = Format, Backups = Tuning.Backups, Size = Tuning.ThumbnailSize, Quality = Tuning.ThumbnailQuality]
	{
		Pending->Data.Thumbnail = ToJpeg(Pending->Picture, Size, Quality);
		TArray<uint8> Bytes;
		*bWritten = Format.Write(Pending->Data, Bytes) && HoamatFiles::Write(File, Bytes, Backups, [&Format](const TArray<uint8>& Written)
		{
			FHoamatSaveData Check;
			return Format.Read(Written, Check) == EHoamatSaveResult::Ok;
		});
	}, [this, Pending, bWritten]
	{
		--Running;
		FHoamatSlotInfo Info = Pending->Data.Info;
		Info.Version = Format.GetVersion();
		if (*bWritten)
		{
			Thumbnails.Remove(Info.Slot);
			Slots.RemoveAll([&Info](const FHoamatSlotInfo& S) { return S.Slot == Info.Slot; });
			Slots.Add(Info);
			SortSlots();
			OnSlotsChanged.Broadcast();
		}
		UE_LOG(LogHoamatSave, Display, TEXT("%s %s"), *bWritten ? TEXT("Saved to") : TEXT("Could not write"), *Info.Slot);
		OnSaveFinished.Broadcast(Info.Slot, Info.Kind, *bWritten ? EHoamatSaveResult::Ok : EHoamatSaveResult::WriteFailed);
	});
}

void UHoamatSaveSubsystem::WatchSafety(float DeltaSeconds)
{
	APawn* Pawn = PlayerPawn();
	if (!Pawn)
	{
		UnsafeFor = Tuning.SafeSeconds;
		return;
	}
	UnsafeFor -= DeltaSeconds;
	MotionAge += DeltaSeconds;
	if (Pawn != LastPawn)
	{
		LastPawn = Pawn;
		LastVelocity = Pawn->GetVelocity();
		MotionAge = 0;
	}
	else if (MotionAge >= MotionStep)
	{
		const FVector Velocity = Pawn->GetVelocity();
		if ((Velocity - LastVelocity).Size() / MotionAge > Tuning.CrashAcceleration * 100)
		{
			UnsafeFor = Tuning.SafeSeconds;
		}
		LastVelocity = Velocity;
		MotionAge = 0;
	}
	if (!SaveWorld()->IsOnGround())
	{
		UnsafeFor = Tuning.SafeSeconds;
	}

	SnapshotAge += DeltaSeconds;
	if (IsSafe() && SnapshotAge >= Tuning.SnapshotSeconds)
	{
		SnapshotAge = 0;
		FHoamatWorldState State;
		if (SaveWorld()->CaptureWorld(State))
		{
			SafeState = State;
		}
	}
}

void UHoamatSaveSubsystem::WatchAutoSave(float DeltaSeconds)
{
	const UHoamatSettingsSubsystem* Settings = GetGameInstance()->GetSubsystem<UHoamatSettingsSubsystem>();
	if (Settings && !Settings->IsOn(TEXT("autosave")))
	{
		AutoReason = NAME_None;
		return;
	}
	AutoAge += DeltaSeconds;
	AutoWait -= DeltaSeconds;
	if (Settings && AutoAge >= Settings->GetNumber(TEXT("autosave_minutes")) * 60)
	{
		RequestAutoSave(TEXT("interval"));
	}
	const UHoamatStandingSubsystem* Standing = GetGameInstance()->GetSubsystem<UHoamatStandingSubsystem>();
	if (Standing && Standing->GetAttentionStep() > Tuning.AutoMaxAttention)
	{
		return;
	}
	if (!AutoReason.IsNone() && AutoAge >= Tuning.AutoGap && AutoWait <= 0 && AutoBlockers.IsEmpty() && IsSafe() && !IsSaving())
	{
		UE_LOG(LogHoamatSave, Display, TEXT("Automatic save: %s"), *AutoReason.ToString());
		// when writing fails, the next try comes with the next reason, but not at once
		AutoWait = Tuning.AutoRetry;
		Save(NextAutoSlot(), EHoamatSlotKind::Auto, FString());
	}
}

// --- loading

bool UHoamatSaveSubsystem::GetContinueSlot(FHoamatSlotInfo& Out) const
{
	const FHoamatSlotInfo* Found = Slots.FindByPredicate([](const FHoamatSlotInfo& S) { return S.CanLoad(); });
	if (Found)
	{
		Out = *Found;
	}
	return Found != nullptr;
}

void UHoamatSaveSubsystem::QuickLoad()
{
	// the slots are sorted, the newest first
	const FString Own = OwnQuickSlot();
	const FHoamatSlotInfo* Found = Slots.FindByPredicate([this, &Own](const FHoamatSlotInfo& S)
	{
		return S.CanLoad() && (S.Slot == Own || (S.Slot == QuickSlot && S.Game == Game));
	});
	LoadSlot(Found ? Found->Slot : Own);
}

void UHoamatSaveSubsystem::Continue()
{
	TArray<FString> Order;
	for (const FHoamatSlotInfo& Slot : Slots)
	{
		if (Slot.CanLoad())
		{
			Order.Add(Slot.Slot);
		}
	}
	if (Order.IsEmpty())
	{
		OnLoadFinished.Broadcast(FString(), EHoamatSaveResult::NotFound);
		return;
	}
	const FString First = Order[0];
	Order.RemoveAt(0);
	const bool bIdle = !IsLoading();
	LoadSlot(First);
	if (bIdle)
	{
		ContinueWith = MoveTemp(Order);
	}
}

void UHoamatSaveSubsystem::LoadSlot(const FString& Slot)
{
	if (IsLoading())
	{
		OnLoadFinished.Broadcast(Slot, EHoamatSaveResult::Busy);
		return;
	}
	ContinueWith.Reset();
	bNewGame = false;
	LoadingSlot = Slot;
	SetPhase(EHoamatLoadPhase::Reading);
	const TSharedPtr<FHoamatSaveData> Data = MakeShared<FHoamatSaveData>();
	const TSharedRef<EHoamatSaveResult> Result = MakeShared<EHoamatSaveResult>(EHoamatSaveResult::NotFound);
	Launch([Data, Result, File = FileOf(Slot), Format = Format, Backups = Tuning.Backups] { *Result = Format.ReadFile(File, Backups, *Data); },
		[this, Slot, Data, Result] { OnRead(Slot, *Result, Data); });
}

void UHoamatSaveSubsystem::OnRead(const FString& Slot, EHoamatSaveResult Result, TSharedPtr<FHoamatSaveData> Data)
{
	if (Phase != EHoamatLoadPhase::Reading || Slot != LoadingSlot)
	{
		return;
	}
	const auto IsOk = [&Result] { return Result == EHoamatSaveResult::Ok || Result == EHoamatSaveResult::OkFromBackup; };
	if (IsOk())
	{
		int32 Version = 0;
		const TSharedPtr<FJsonObject> World = TakeBlock(Data->Blocks.Get(), WorldBlock, Version);
		LoadingWorld = FHoamatWorldState();
		if (!World || !JsonToStruct(*World, FHoamatWorldState::StaticStruct(), &LoadingWorld))
		{
			Result = EHoamatSaveResult::Damaged;
		}
		else if (!FPackageName::DoesPackageExist(LoadingWorld.Map))
		{
			Result = EHoamatSaveResult::MapMissing;
		}
	}
	if (!IsOk())
	{
		if (ContinueWith.Num() > 0)
		{
			TArray<FString> Rest = MoveTemp(ContinueWith);
			const FString Next = Rest[0];
			Rest.RemoveAt(0);
			Phase = EHoamatLoadPhase::None;
			LoadSlot(Next);
			ContinueWith = MoveTemp(Rest);
			return;
		}
		EndLoading(Result);
		return;
	}
	LoadingResult = Result;
	LoadingData = Data;
	if (SaveWorld() && MapOf(GetWorld()) == LoadingWorld.Map)
	{
		bMapReady = true;
		SetPhase(EHoamatLoadPhase::Travelling);
	}
	else
	{
		OpenMap(LoadingWorld.Map);
	}
}

void UHoamatSaveSubsystem::NewGame(FName Place, FName Vehicle, const FString& Name)
{
	if (IsLoading())
	{
		OnLoadFinished.Broadcast(FString(), EHoamatSaveResult::Busy);
		return;
	}
	ContinueWith.Reset();
	LoadingSlot.Reset();
	LoadingData.Reset();
	LoadingResult = EHoamatSaveResult::Ok;
	bNewGame = true;
	StartVehicle = Vehicle;
	StartName = Name;
	StartPlace.Reset();
	const TArray<FHoamatPlace> Places = GetGameInstance()->GetSubsystem<UHoamatProgressSubsystem>()->GetPlaces();
	if (const FHoamatPlace* Found = Places.FindByPredicate([Place](const FHoamatPlace& P) { return P.Id == Place; }))
	{
		StartPlace = Found->Location;
	}
	if (!FPackageName::DoesPackageExist(Tuning.StartMap))
	{
		EndLoading(EHoamatSaveResult::MapMissing);
		return;
	}
	OpenMap(Tuning.StartMap);
}

void UHoamatSaveSubsystem::OpenMap(const FString& Map)
{
	bMapReady = false;
	SetPhase(EHoamatLoadPhase::Travelling);
	UGameplayStatics::OpenLevel(this, FName(*Map));
}

void UHoamatSaveSubsystem::OnMapLoaded(UWorld* World)
{
	if (!World || World->GetGameInstance() != GetGameInstance())
	{
		return;
	}
	SafeState.Reset();
	LastPawn.Reset();
	UnsafeFor = Tuning.SafeSeconds;
	AutoAge = 0;
	AutoReason = NAME_None;
	StreamingProbe = nullptr;
	if (Phase == EHoamatLoadPhase::Travelling)
	{
		bMapReady = true;
		PhaseStart = FPlatformTime::Seconds();
	}
}

void UHoamatSaveSubsystem::OnTravelFailed(UWorld* World, ETravelFailure::Type Type, const FString& Message)
{
	if (Phase == EHoamatLoadPhase::Travelling)
	{
		UE_LOG(LogHoamatSave, Error, TEXT("Cannot open the map: %s"), *Message);
		EndLoading(EHoamatSaveResult::MapMissing);
	}
}

void UHoamatSaveSubsystem::ContinueLoading()
{
	const double Waited = FPlatformTime::Seconds() - PhaseStart;
	if (Phase == EHoamatLoadPhase::Travelling && bMapReady)
	{
		const APawn* Pawn = PlayerPawn();
		if (!SaveWorld() || !Pawn)
		{
			if (Waited > Tuning.StreamingTimeout)
			{
				EndLoading(EHoamatSaveResult::NoWorld);
			}
			return;
		}
		// makes the world load around the place before the player gets there
		FVector Place = LoadingWorld.PlayerLocation;
		if (bNewGame)
		{
			const FVector Usual = Pawn->GetActorLocation();
			Place = StartPlace ? FVector(*StartPlace, Usual.Z) : Usual;
		}
		StreamingProbe = GetWorld()->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(StreamingProbe);
		StreamingProbe->SetRootComponent(Root);
		Root->RegisterComponent();
		StreamingProbe->SetActorLocation(Place);
		UWorldPartitionStreamingSourceComponent* Source = NewObject<UWorldPartitionStreamingSourceComponent>(StreamingProbe);
		Source->TargetState = EStreamingSourceTargetState::Activated;
		Source->RegisterComponent();
		SetPhase(EHoamatLoadPhase::Streaming);
		return;
	}
	if (Phase != EHoamatLoadPhase::Streaming)
	{
		return;
	}
	const UWorldPartitionStreamingSourceComponent* Source = StreamingProbe ? StreamingProbe->FindComponentByClass<UWorldPartitionStreamingSourceComponent>() : nullptr;
	const bool bTimeout = Waited > Tuning.StreamingTimeout;
	if (Source && !Source->IsStreamingCompleted() && !bTimeout)
	{
		return;
	}
	if (bTimeout)
	{
		UE_LOG(LogHoamatSave, Warning, TEXT("The surroundings were not loaded in time"));
	}
	SetPhase(EHoamatLoadPhase::Restoring);
	EHoamatSaveResult Result = LoadingResult;
	if (bNewGame)
	{
		Loaded.Reset();
		Game = FGuid::NewGuid();
		GameName = StartName;
		GameNumber = 1;
		for (const FHoamatSlotInfo& Info : Slots)
		{
			GameNumber = FMath::Max(GameNumber, Info.GameNumber + 1);
		}
		if ((StartPlace || !StartVehicle.IsNone()) && !SaveWorld()->StartAt(StartVehicle, StartPlace.GetPtrOrNull()))
		{
			UE_LOG(LogHoamatSave, Warning, TEXT("The chosen start is not possible, taking the usual one"));
		}
	}
	else
	{
		if (!Tuning.bRestoreSpeed)
		{
			for (FHoamatVehicleState& Vehicle : LoadingWorld.Vehicles)
			{
				Vehicle.Velocity = Vehicle.Spin = FVector::ZeroVector;
			}
		}
		if (SaveWorld() && SaveWorld()->RestoreWorld(LoadingWorld))
		{
			Loaded = LoadingData->Blocks;
			Game = LoadingData->Info.Game;
			GameName = LoadingData->Info.GameName;
			GameNumber = LoadingData->Info.GameNumber;
		}
		else
		{
			Result = EHoamatSaveResult::NoWorld;
		}
	}
	if (Result != EHoamatSaveResult::NoWorld)
	{
		RestoreBlocks();
	}
	EndLoading(Result);
}

void UHoamatSaveSubsystem::RestoreBlocks()
{
	for (const TPair<FName, FHoamatBlock>& Block : Blocks)
	{
		if (Block.Value.Restore)
		{
			int32 Version = Block.Value.Version;
			const TSharedPtr<FJsonObject> Data = TakeBlock(Loaded.Get(), Block.Key, Version);
			Block.Value.Restore(Data.Get(), Version);
		}
	}
}

void UHoamatSaveSubsystem::EndLoading(EHoamatSaveResult Result)
{
	if (StreamingProbe)
	{
		StreamingProbe->Destroy();
		StreamingProbe = nullptr;
	}
	LoadingData.Reset();
	ContinueWith.Reset();
	const bool bOk = Result == EHoamatSaveResult::Ok || Result == EHoamatSaveResult::OkFromBackup;
	if (bOk)
	{
		SafeState.Reset();
		SnapshotAge = 0;
		LastPawn.Reset();
		AutoAge = 0;
		AutoReason = NAME_None;
		UnsafeFor = Tuning.SafeSeconds;
		// loaded from the pause menu
		UGameplayStatics::SetGamePaused(this, false);
	}
	UE_LOG(LogHoamatSave, Display, TEXT("Loading %s: %s"), LoadingSlot.IsEmpty() ? TEXT("a new game") : *LoadingSlot, *UEnum::GetValueAsString(Result));
	SetPhase(EHoamatLoadPhase::None);
	OnLoadFinished.Broadcast(LoadingSlot, Result);
}

void UHoamatSaveSubsystem::SetPhase(EHoamatLoadPhase NewPhase)
{
	PhaseStart = FPlatformTime::Seconds();
	if (Phase != NewPhase)
	{
		Phase = NewPhase;
		OnLoadPhase.Broadcast(Phase);
	}
}

// --- data of other systems

void UHoamatSaveSubsystem::RegisterBlock(FName Name, FHoamatBlock Block)
{
	check(Name != WorldBlock);
	if (Loaded && Block.Restore)
	{
		int32 Version = Block.Version;
		if (const TSharedPtr<FJsonObject> Data = TakeBlock(Loaded.Get(), Name, Version))
		{
			Block.Restore(Data.Get(), Version);
		}
	}
	Blocks.Add(Name, MoveTemp(Block));
}

void UHoamatSaveSubsystem::UnregisterBlock(FName Name)
{
	Blocks.Remove(Name);
}
