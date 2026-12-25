#include "HoamatSaveTest.h"

#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "GameFramework/GameModeBase.h"
#include "HoamatDamage.h"
#include "HoamatPlayerController.h"
#include "HoamatPlayerControls.h"
#include "HoamatProgress.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSaveWorld.h"
#include "HoamatSettings.h"
#include "HoamatStanding.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	const TCHAR* EmptyMap = TEXT("/Engine/Maps/Entry");
	const TCHAR* OtherMap = TEXT("/Engine/Maps/Templates/Template_Default");

	bool Same(const FHoamatWorldState& A, const FHoamatWorldState& B)
	{
		return FHoamatWorldState::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}

	FString Name(EHoamatSaveResult Result)
	{
		return StaticEnum<EHoamatSaveResult>()->GetNameStringByValue(int64(Result));
	}
}

bool UHoamatSaveTest::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Unused;
	return !UE_BUILD_SHIPPING && FParse::Value(FCommandLine::Get(), TEXT("HoamatSaveTest="), Unused);
}

void UHoamatSaveTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHoamatSaveSubsystem>();
	Collection.InitializeDependency<UHoamatSettingsSubsystem>();
	FParse::Value(FCommandLine::Get(), TEXT("HoamatSaveTest="), ReportFile);
	Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HoamatSaveTest"));
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	Save().UseForTest(Folder, FHoamatSaveFormat());
	UHoamatSettingsSubsystem::Get(this)->UseForTest(Folder / TEXT("settings.json"));
	Save().OnSaveFinished.AddDynamic(this, &UHoamatSaveTest::OnSaved);
	Save().OnLoadFinished.AddDynamic(this, &UHoamatSaveTest::OnLoaded);
	Save().OnLoadPhase.AddDynamic(this, &UHoamatSaveTest::OnPhase);
	FloorHandle = FWorldDelegates::OnWorldInitializedActors.AddUObject(this, &UHoamatSaveTest::AddFloor);

	Do([this]
	{
		TestFormat();
		TestDamageList();
	});
	BuildDrive();
	BuildSafety();
	BuildFiles();
	BuildVersions();
	BuildTravel();
	BuildSettings();
	StepStart = FPlatformTime::Seconds();
}

void UHoamatSaveTest::Deinitialize()
{
	FWorldDelegates::OnWorldInitializedActors.Remove(FloorHandle);
	Super::Deinitialize();
}

TStatId UHoamatSaveTest::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatSaveTest, STATGROUP_Tickables);
}

/** The maps of the engine have no ground to drive on */
void UHoamatSaveTest::AddFloor(const FActorsInitializedParams& Params)
{
	if (!Params.World || !Params.World->IsGameWorld() || !Params.World->GetOutermost()->GetName().StartsWith(TEXT("/Engine/")))
	{
		return;
	}
	AStaticMeshActor* Floor = Params.World->SpawnActor<AStaticMeshActor>(FVector(0, 0, -50), FRotator::ZeroRotator);
	Floor->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorScale3D(FVector(3000, 3000, 1));
}

// --- steps

void UHoamatSaveTest::Check(bool bOk, const FString& What)
{
	Failed += bOk ? 0 : 1;
	Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
	UE_LOG(LogTemp, Display, TEXT("SAVE %s %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
}

void UHoamatSaveTest::Do(TFunction<void()> Work)
{
	Steps.Add({ FString(), [Work] { Work(); return true; }, 0 });
}

void UHoamatSaveTest::Wait(float Seconds)
{
	Steps.Add({ FString(), [this, Seconds] { return StepTime >= Seconds; }, Seconds + 10 });
}

void UHoamatSaveTest::Until(const FString& StepName, float Timeout, TFunction<bool()> Condition)
{
	Steps.Add({ StepName, Condition, Timeout });
}

void UHoamatSaveTest::SaveAnd(TFunction<void(UHoamatSaveSubsystem&)> Call, EHoamatSaveResult Expected, const FString& What)
{
	Do([this, Call]
	{
		Saves = 0;
		LongestFrame = 0;
		Call(Save());
	});
	Until(What, 20, [this] { return Saves > 0; });
	Do([this, Expected, What] { Check(LastSave == Expected, FString::Printf(TEXT("%s: %s, longest frame %.1f ms"), *What, *Name(LastSave), LongestFrame * 1000)); });
}

void UHoamatSaveTest::LoadAnd(TFunction<void(UHoamatSaveSubsystem&)> Call, EHoamatSaveResult Expected, const FString& What)
{
	Do([this, Call]
	{
		bLoaded = false;
		Phases.Reset();
		Call(Save());
	});
	Until(What, 90, [this] { return bLoaded; });
	Do([this, Expected, What] { Check(LastLoad == Expected, What + TEXT(": ") + Name(LastLoad)); });
}

void UHoamatSaveTest::Tick(float DeltaSeconds)
{
	if (Next >= Steps.Num())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	LongestFrame = LastTick > 0 ? FMath::Max(LongestFrame, Now - LastTick) : 0;
	LastTick = Now;
	StepTime += DeltaSeconds;
	const FStep Step = Steps[Next];
	if (Step.Do())
	{
		++Next;
		StepTime = 0;
		StepStart = FPlatformTime::Seconds();
	}
	// with fixed steps the game runs faster than the disk, so both clocks have to be over
	else if (StepTime > Step.Timeout && FPlatformTime::Seconds() - StepStart > Step.Timeout)
	{
		Check(false, FString::Printf(TEXT("%s: nothing happened in %.0f s"), Step.Name.IsEmpty() ? TEXT("waiting") : *Step.Name, Step.Timeout));
		++Next;
		StepTime = 0;
		StepStart = FPlatformTime::Seconds();
	}
	if (Next >= Steps.Num())
	{
		Finish();
	}
}

void UHoamatSaveTest::Finish()
{
	Report.Add(FString::Printf(TEXT("%d of %d checks failed"), Failed, Report.Num()));
	FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
	FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
}

void UHoamatSaveTest::OnSaved(const FString& Slot, EHoamatSlotKind Kind, EHoamatSaveResult Result)
{
	++Saves;
	AutoSaves += Kind == EHoamatSlotKind::Auto && Result == EHoamatSaveResult::Ok ? 1 : 0;
	LastSave = Result;
}

void UHoamatSaveTest::OnLoaded(const FString& Slot, EHoamatSaveResult Result)
{
	bLoaded = true;
	LastLoad = Result;
}

void UHoamatSaveTest::OnPhase(EHoamatLoadPhase Phase)
{
	Phases.Add(Phase);
}

UHoamatSaveSubsystem& UHoamatSaveTest::Save() const
{
	return *GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>();
}

AHoamatPlayerController* UHoamatSaveTest::Player() const
{
	return Cast<AHoamatPlayerController>(GetGameInstance()->GetFirstLocalPlayerController());
}

AHoamatVehicle* UHoamatSaveTest::Car() const
{
	return Player() ? Cast<AHoamatVehicle>(Player()->GetPawn()) : nullptr;
}

void UHoamatSaveTest::Key(const TCHAR* KeyName, float Value)
{
	if (Player())
	{
		Player()->SimulateKey(KeyName, Value);
	}
}

void UHoamatSaveTest::RegisterMoney()
{
	Save().RegisterStruct<FHoamatTestMoney>(TEXT("test_money"), 1,
		[this] { return Money; },
		[this](const FHoamatTestMoney* In, int32) { Money = In ? *In : FHoamatTestMoney(); });
}

/** Changes a byte in the content, or cuts the file off */
void UHoamatSaveTest::Harm(const FString& File, bool bCut)
{
	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *File);
	if (bCut)
	{
		Bytes.SetNum(Bytes.Num() / 2);
	}
	else if (Bytes.Num() > 10)
	{
		Bytes[Bytes.Num() - 10] ^= 0x55;
	}
	FFileHelper::SaveArrayToFile(Bytes, *File);
}

bool UHoamatSaveTest::ReadWorld(const FString& Slot, FHoamatWorldState& Out, TArray<uint8>* Picture) const
{
	FHoamatSaveData Data;
	const TSharedPtr<FJsonObject>* Block = nullptr;
	const TSharedPtr<FJsonObject>* Json = nullptr;
	Save().GetFormat().ReadFile(Save().FileOf(Slot), 0, Data);
	if (Picture)
	{
		*Picture = Data.Thumbnail;
	}
	return Data.Blocks && Data.Blocks->TryGetObjectField(TEXT("world"), Block) && (*Block)->TryGetObjectField(TEXT("data"), Json)
		&& UHoamatSaveSubsystem::JsonToStruct(**Json, FHoamatWorldState::StaticStruct(), &Out);
}

// --- without the running game

void UHoamatSaveTest::TestFormat()
{
	FHoamatWorldState World;
	World.Map = TEXT("/Game/Test");
	World.PlayerLocation = FVector(-406040.123456789, 1695650.5, 23456.75);
	World.ViewRotation = FRotator(-12.5, 179.99, 0.25);
	World.TimeOfDay = 17.25f;
	World.Weather = TEXT("Rain");
	FHoamatVehicleState& Vehicle = World.Vehicles.AddDefaulted_GetRef();
	Vehicle.Vehicle = TEXT("DA_Golf");
	Vehicle.DisplayName = TEXT("Gölf \"GTI\" Nigglà");
	Vehicle.Velocity = FVector(1234.5, -0.001, 3);
	Vehicle.Parts.Add(TEXT("DoorFL"), { 0.5f, 62, false });
	Vehicle.Parts.Add(TEXT("BumperR"), { 1, 0, true });
	Vehicle.Dents.Add({ FVector(150, 20, 60), FVector(-8, 0, 1), 25 });
	Vehicle.Engine = 0.25f;
	Vehicle.Fire = 0.125f;
	Vehicle.bDriven = true;

	FHoamatSaveData Data;
	Data.Info.Name = TEXT("Törggelen in Montan");
	Data.Info.Saved = FDateTime(2026, 12, 24, 20, 15, 30);
	Data.Info.Game = FGuid::NewGuid();
	Data.Info.PlaytimeSeconds = 12345.678;
	Data.Thumbnail.Init(7, 100);
	Data.Blocks = MakeShared<FJsonObject>();
	UHoamatSaveSubsystem::StructToJson(FHoamatWorldState::StaticStruct(), &World, *Data.Blocks);

	const FHoamatSaveFormat Format;
	TArray<uint8> Bytes;
	FHoamatSaveData Back;
	FHoamatWorldState WorldBack;
	Check(Format.Write(Data, Bytes) && Format.Read(Bytes, Back) == EHoamatSaveResult::Ok, TEXT("a file is written and read"));
	Check(Back.Info.Name == Data.Info.Name && Back.Info.Saved == Data.Info.Saved && Back.Info.Game == Data.Info.Game
		&& Back.Info.PlaytimeSeconds == Data.Info.PlaytimeSeconds && Back.Thumbnail == Data.Thumbnail, TEXT("the header and the picture are the same"));
	Check(Back.Blocks && UHoamatSaveSubsystem::JsonToStruct(*Back.Blocks, FHoamatWorldState::StaticStruct(), &WorldBack) && Same(World, WorldBack),
		TEXT("the world is the same to the last digit, with parts and dents"));

	int32 Missed = 0;
	for (int32 i = 0; i < Bytes.Num(); ++i)
	{
		TArray<uint8> Bad = Bytes;
		Bad[i] ^= 0x10;
		FHoamatSaveData Out;
		// a damaged picture is left out and the game kept
		Missed += Format.Read(Bad, Out) == EHoamatSaveResult::Ok && Out.Thumbnail.Num() > 0 ? 1 : 0;
	}
	Check(Missed == 0, FString::Printf(TEXT("every one of %d changed bytes is noticed"), Bytes.Num()));
	Missed = 0;
	for (int32 i = 0; i < Bytes.Num(); ++i)
	{
		FHoamatSaveData Out;
		Missed += Format.Read(MakeArrayView(Bytes).Left(i), Out) == EHoamatSaveResult::Damaged ? 0 : 1;
	}
	Check(Missed == 0, TEXT("a file cut off anywhere is noticed"));

	const FString File = Folder / TEXT("header.test");
	FHoamatSlotInfo Info;
	FFileHelper::SaveArrayToFile(Bytes, *File);
	Check(Format.ReadInfo(File, Info) == EHoamatSaveResult::Ok && Info.Name == Data.Info.Name, TEXT("the header is read alone"));
	Harm(File, true);
	Check(Format.ReadInfo(File, Info) == EHoamatSaveResult::Damaged, TEXT("the header alone tells that the file was cut off"));
	IFileManager::Get().Delete(*File);
}

void UHoamatSaveTest::TestDamageList()
{
	TMap<int64, FHoamatBroken> Things;
	FRandomStream Random(1);
	for (int32 i = 0; i < 20000; ++i)
	{
		FHoamatBroken Thing;
		Thing.Location = FVector(Random.FRandRange(-6e5, 4e5), Random.FRandRange(1.1e6, 2.5e6), Random.FRandRange(2e4, 1e5));
		Thing.Id = UHoamatDamageSubsystem::MakeId(TEXT("SM_VinePost"), Thing.Location);
		Thing.Stage = 1 + i % 3;
		Thing.RepairAt = i % 5 ? i : -1;
		Things.Add(Thing.Id, Thing);
	}
	const double Start = FPlatformTime::Seconds();
	const FString Text = UHoamatDamageSubsystem::Pack(Things);
	const double Ms = (FPlatformTime::Seconds() - Start) * 1000;
	TMap<int64, FHoamatBroken> Back;
	bool bSame = UHoamatDamageSubsystem::Unpack(Text, Back) && Back.Num() == Things.Num();
	for (const TPair<int64, FHoamatBroken>& Pair : Things)
	{
		const FHoamatBroken* Other = Back.Find(Pair.Key);
		bSame = bSame && Other && Other->Stage == Pair.Value.Stage && Other->RepairAt == Pair.Value.RepairAt && Other->Location.Equals(Pair.Value.Location, 1);
	}
	Check(bSame, FString::Printf(TEXT("%d broken things are packed in %.1f ms (%d kB) and are the same afterwards"), Things.Num(), Ms, Text.Len() / 1024));
	Check(Things.Num() == 20000 && UHoamatDamageSubsystem::MakeId(TEXT("a"), FVector(10, 20, 30)) == UHoamatDamageSubsystem::MakeId(TEXT("A"), FVector(11, 19, 30))
		&& UHoamatDamageSubsystem::MakeId(TEXT("a"), FVector(10, 20, 30)) != UHoamatDamageSubsystem::MakeId(TEXT("a"), FVector(20, 20, 30)), TEXT("ids are stable and different"));
}

// --- a drive, saved and loaded

void UHoamatSaveTest::BuildDrive()
{
	Until(TEXT("the player sits in a vehicle"), 120, [this] { return Car() != nullptr; });
	Do([this]
	{
		RegisterMoney();
		Check(Save().GetSlots().IsEmpty(), TEXT("no saves at first"));
		FHoamatSlotInfo Info;
		Check(!Save().GetContinueSlot(Info), TEXT("nothing to continue"));
	});
	SaveAnd([](UHoamatSaveSubsystem& S) { S.QuickSave(); }, EHoamatSaveResult::NotSafe, TEXT("no save while the vehicle still falls to the ground"));
	Until(TEXT("the vehicle stands safely"), 30, [this] { return Save().IsSafe(); });
	Do([this] { Key(TEXT("W"), 1); });
	// on the real map the road bends after 40 m; a crash would make the save fall back to the last safe place
	Wait(2);
	Do([this]
	{
		Money.Cents = 4711;
		Money.Purses.Add(TEXT("Jacket"), FVector(1, 2, 3));
		UHoamatDamageSubsystem* Damage = UHoamatDamageSubsystem::Get(this);
		const FVector Here = Car()->GetActorLocation();
		Damage->Break(1, Here, 2, 90, 1);
		Damage->Break(2, Here + FVector(50000, 0, 0), 1, 0, -1);
		Damage->Break(3, Here + FVector(0, 50000, 0), 1, 0, 100000);
		UHoamatStandingSubsystem* Standing = UHoamatStandingSubsystem::Get(this);
		Standing->SetAttention(2.5f);
		Standing->SetSeen(Here, 0);
		Standing->SetVehicleWanted(TEXT("DA_Golf"), true);
		Standing->AddReputation(TEXT("montan"), -0.25f);
		Standing->CountOffence(TEXT("fence"));
		LongestFrame = 0;
	});
	Wait(1);
	Do([this]
	{
		Number = LongestFrame;
		LongestFrame = 0;
	});
	SaveAnd([this](UHoamatSaveSubsystem& S)
	{
		Odometer = UHoamatProgressSubsystem::Get(this)->GetOdometer(NAME_None);
		const double Start = FPlatformTime::Seconds();
		S.QuickSave();
		Check(true, FString::Printf(TEXT("the call for saving takes %.2f ms"), (FPlatformTime::Seconds() - Start) * 1000));
	}, EHoamatSaveResult::Ok, TEXT("quick save while driving"));
	Do([this]
	{
		Check(true, FString::Printf(TEXT("longest frame %.1f ms in the second before"), Number * 1000));
		// when the vehicle has just hit something, this is the last safe place
		TArray<uint8> Picture;
		Remembered = FHoamatWorldState();
		Check(ReadWorld(TEXT("quick"), Remembered, &Picture) && Remembered.Driven(), TEXT("the file holds the driven vehicle"));
		Check(Remembered.Driven() && Remembered.Driven()->Velocity.Size() > 500, TEXT("and it is moving, not the fallback after a crash"));
		FFileHelper::SaveArrayToFile(Picture, *(FPaths::GetPath(ReportFile) / TEXT("picture.jpg")));
		FHoamatSlotInfo Info;
		const UHoamatProgressSubsystem* Progress = UHoamatProgressSubsystem::Get(this);
		const bool bFound = Save().GetContinueSlot(Info);
		Check(bFound && Info.Slot == TEXT("quick") && Info.Vehicle == Remembered.Driven()->Vehicle && Info.PlaytimeSeconds > 3 && !Info.Place.IsNone(),
			FString::Printf(TEXT("the header: %s, %s, near %s, %.1f s, %.3f km"), *Info.Slot, *Info.VehicleName, *Info.Place.ToString(), Info.PlaytimeSeconds, Info.DistanceKm));
		Check(Odometer > 10, FString::Printf(TEXT("driven %.1f m at up to %.0f km/h"), Odometer, Progress->GetState().TopSpeedKmh));
		if (FApp::CanEverRender())
		{
			const UTexture2D* Texture = Save().GetThumbnail(TEXT("quick"));
			Check(Texture && Texture->GetSizeX() == 480 && Texture->GetSizeY() == 270, TEXT("the save has a picture"));
		}
	});
	Wait(3);
	Do([this]
	{
		Key(TEXT("W"), 0);
		Money = FHoamatTestMoney();
		UHoamatDamageSubsystem::Get(this)->Repair(2);
		UHoamatStandingSubsystem::Get(this)->SetAttention(0);
		Key(TEXT("V"), 1);
	});
	Wait(0.2f);
	Do([this]
	{
		Key(TEXT("V"), 0);
		Check(Car() && Car()->Data->GetFName() != Remembered.Driven()->Vehicle, TEXT("the player has changed to another vehicle"));
	});
	LoadAnd([this](UHoamatSaveSubsystem&) { Key(TEXT("F9"), 1); }, EHoamatSaveResult::Ok, TEXT("quick load with F9"));
	Do([this]
	{
		Key(TEXT("F9"), 0);
		const FHoamatVehicleState& Old = *Remembered.Driven();
		const float Off = FVector::Dist(Car()->GetActorLocation(), Old.Location) / 100;
		const float Speed = Car()->GetVelocity().Size();
		Check(Car()->Data->GetFName() == Old.Vehicle && Off < 2, FString::Printf(TEXT("the same vehicle, %.2f m from the saved place"), Off));
		Check(FMath::IsNearlyEqual(double(Speed), Old.Velocity.Size(), FMath::Max(Old.Velocity.Size() * 0.1, 50.)), FString::Printf(TEXT("rolls on at %.1f km/h, saved %.1f"), Speed * 0.036f, Old.Velocity.Size() * 0.036));
		Check(Car()->GetActorRotation().Equals(Old.Rotation, 3), TEXT("faces the same way"));
		Check(FMath::Abs(UHoamatProgressSubsystem::Get(this)->GetOdometer(Old.Vehicle) - Odometer) < 2, TEXT("the odometer is back"));
		Check(Money.Cents == 4711 && Money.Purses.FindRef(TEXT("Jacket")) == FVector(1, 2, 3), TEXT("the data of another system is back"));
		const UHoamatStandingSubsystem* Standing = UHoamatStandingSubsystem::Get(this);
		Check(Standing->GetAttentionStep() == 2 && Standing->GetState().WantedVehicles.Num() == 1 && Standing->GetReputation(TEXT("montan")) == -0.25f
			&& Standing->GetState().Offences.FindRef(TEXT("fence")) == 1, TEXT("attention, reputation and offences are back"));
		const UHoamatDamageSubsystem* Damage = UHoamatDamageSubsystem::Get(this);
		Check(Damage->Count() == 3 && Damage->Find(1)->Stage == 2 && Damage->Find(2), TEXT("the broken things are back"));
		Check(Phases == TArray<EHoamatLoadPhase>({ EHoamatLoadPhase::Reading, EHoamatLoadPhase::Travelling, EHoamatLoadPhase::Streaming, EHoamatLoadPhase::Restoring, EHoamatLoadPhase::None }),
			TEXT("the loading screen gets all phases"));
	});
	Wait(2.5f);
	Do([this]
	{
		UHoamatDamageSubsystem* Damage = UHoamatDamageSubsystem::Get(this);
		Check(Damage->Find(1) != nullptr, TEXT("nothing is repaired next to the player"));
		Damage->Break(4, Car()->GetActorLocation() + FVector(50000, 0, 0), 1, 0, 1);
	});
	Wait(2.5f);
	Do([this]
	{
		const UHoamatDamageSubsystem* Damage = UHoamatDamageSubsystem::Get(this);
		Check(!Damage->Find(4) && Damage->Find(3), TEXT("far away it is repaired when its time has come"));
	});
}

// --- in the air and in a crash

void UHoamatSaveTest::BuildSafety()
{
	Until(TEXT("safe again after loading"), 30, [this] { return Save().IsSafe() && Car()->GetWheelsOnGround() == 4; });
	Wait(2);
	Do([this]
	{
		Number = Car()->GetActorLocation().Z;
		Car()->SetActorLocation(Car()->GetActorLocation() + FVector(0, 0, 3000), false, nullptr, ETeleportType::TeleportPhysics);
		AutoSaves = 0;
		UHoamatStandingSubsystem::Get(this)->SetAttention(0);
		Save().RequestAutoSave(TEXT("test"));
	});
	Wait(1);
	Do([this] { Check(!Save().IsSafe() && Car()->GetActorLocation().Z > Number + 1000, TEXT("in the air is not safe")); });
	SaveAnd([](UHoamatSaveSubsystem& S) { S.QuickSave(); }, EHoamatSaveResult::Ok, TEXT("quick save in the air"));
	Do([this]
	{
		FHoamatWorldState World;
		const bool bRead = ReadWorld(TEXT("quick"), World);
		Check(bRead && FMath::Abs(World.PlayerLocation.Z - Number) < 300, TEXT("it holds the last safe place on the ground"));
		Check(AutoSaves == 0, TEXT("no automatic save in the air"));
	});
	Until(TEXT("the automatic save comes after landing"), 120, [this]
	{
		// it may have landed on its roof
		if (StepTime > 5 && Car()->GetActorUpVector().Z < 0.5f)
		{
			Car()->ResetUpright();
		}
		return AutoSaves > 0;
	});
	Do([this]
	{
		Check(AutoSaves == 1 && Car()->GetWheelsOnGround() >= 3 && Save().IsSafe(), TEXT("one automatic save, on the wheels"));
		Cast<UPrimitiveComponent>(Car()->GetRootComponent())->SetPhysicsLinearVelocity(Car()->GetActorForwardVector() * 1500);
	});
	Wait(0.5f);
	Do([this] { Cast<UPrimitiveComponent>(Car()->GetRootComponent())->SetPhysicsLinearVelocity(FVector::ZeroVector); });
	Wait(0.25f);
	Do([this] { Check(!Save().IsSafe(), TEXT("a sudden stop from 54 km/h counts as a crash")); });
	SaveAnd([](UHoamatSaveSubsystem& S) { S.AutoSaveNow(); }, EHoamatSaveResult::Ok, TEXT("automatic save when leaving, even now"));
	Do([this]
	{
		FHoamatSlotInfo Info;
		Check(Save().FindSlot(TEXT("auto-1"), Info) && Save().FindSlot(TEXT("auto-2"), Info), TEXT("the automatic saves take turns"));
	});
}

// --- slots, backups, damaged files

void UHoamatSaveTest::BuildFiles()
{
	const TSharedRef<FString> Slot = MakeShared<FString>();
	Until(TEXT("safe after the crash"), 30, [this] { return Save().IsSafe(); });
	Wait(1.5f);
	for (int32 i = 1; i <= 4; ++i)
	{
		SaveAnd([this, Slot, i](UHoamatSaveSubsystem& S)
		{
			Money.Cents = i;
			if (i == 1)
			{
				*Slot = S.SaveNew(TEXT("Erster Stand"));
			}
			else
			{
				S.SaveTo(*Slot, FString());
			}
		}, EHoamatSaveResult::Ok, FString::Printf(TEXT("save %d to a named slot"), i));
	}
	Do([this, Slot]
	{
		FHoamatSlotInfo Info;
		Check(Save().FindSlot(*Slot, Info) && Info.Name == TEXT("Erster Stand") && Save().GetSlots()[0].Slot == *Slot, TEXT("the slot keeps its name and is the newest"));
		const FString File = Save().FileOf(*Slot);
		Check(FPaths::FileExists(HoamatFiles::BackupName(File, 1)) && FPaths::FileExists(HoamatFiles::BackupName(File, 2)) && !FPaths::FileExists(HoamatFiles::BackupName(File, 3)),
			TEXT("two backups are kept"));
		Harm(File, false);
	});
	LoadAnd([Slot](UHoamatSaveSubsystem& S) { S.LoadSlot(*Slot); }, EHoamatSaveResult::OkFromBackup, TEXT("a damaged save is loaded from its backup"));
	Do([this, Slot]
	{
		Check(Money.Cents == 3, TEXT("it is the newest backup"));
		Save().RegisterBlock(TEXT("test_money"), FHoamatBlock());
		Save().UnregisterBlock(TEXT("test_money"));
	});
	Until(TEXT("safe to save again"), 30, [this] { return Save().IsSafe(); });
	Wait(1.5f);
	SaveAnd([Slot](UHoamatSaveSubsystem& S) { S.SaveTo(*Slot, FString()); }, EHoamatSaveResult::Ok, TEXT("save over the damaged file"));
	Do([this, Slot]
	{
		FHoamatSaveData Data;
		const FString File = Save().FileOf(*Slot);
		const EHoamatSaveResult Backup = Save().GetFormat().ReadFile(HoamatFiles::BackupName(File, 1), 0, Data);
		Check(Backup == EHoamatSaveResult::Ok, TEXT("the damaged file did not become a backup"));
		Money = FHoamatTestMoney();
		RegisterMoney();
		Check(Money.Cents == 3, TEXT("data without an owner was kept, and comes when the owner registers"));
		Data = FHoamatSaveData();
		Save().GetFormat().ReadFile(File, 0, Data);
		Check(Data.Blocks && Data.Blocks->HasField(TEXT("test_money")), TEXT("and it was written again"));

		// the game stopped between taking the old file away and putting the new one there
		IFileManager::Get().Move(*(File + TEXT(".tmp")), *File);
	});
	LoadAnd([Slot](UHoamatSaveSubsystem& S) { S.LoadSlot(*Slot); }, EHoamatSaveResult::OkFromBackup, TEXT("a save interrupted at the last moment is found"));
	Do([this, Slot]
	{
		const FString File = Save().FileOf(*Slot);
		IFileManager::Get().Move(*File, *(File + TEXT(".tmp")));
		for (const FString& Name : { File, HoamatFiles::BackupName(File, 1), HoamatFiles::BackupName(File, 2) })
		{
			Harm(Name, true);
		}
		Save().RefreshSlots();
		Save().Flush();
		FHoamatSlotInfo Info;
		Check(Save().FindSlot(*Slot, Info) && Info.State == EHoamatSaveResult::Damaged && !Info.CanLoad(), TEXT("a slot with only damaged files is listed as damaged"));
		Check(Save().GetContinueSlot(Info) && Info.Slot != *Slot, TEXT("continue does not offer it"));
	});
	LoadAnd([Slot](UHoamatSaveSubsystem& S) { S.LoadSlot(*Slot); }, EHoamatSaveResult::Damaged, TEXT("loading it says so"));
	LoadAnd([](UHoamatSaveSubsystem& S) { S.LoadSlot(TEXT("nothing")); }, EHoamatSaveResult::NotFound, TEXT("loading a missing slot says so"));
	Do([this]
	{
		// the newest looks right from outside, only its content is damaged
		FHoamatSlotInfo Info;
		Save().GetContinueSlot(Info);
		const FString File = Save().FileOf(Info.Slot);
		HoamatFiles::Delete(HoamatFiles::BackupName(File, 1), 0);
		HoamatFiles::Delete(HoamatFiles::BackupName(File, 2), 0);
		Harm(File, false);
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.Continue(); }, EHoamatSaveResult::Ok, TEXT("continue goes on to the next valid save"));
	SaveAnd([Slot](UHoamatSaveSubsystem& S) { S.RenameSlot(TEXT("quick"), TEXT("Umbenannt")); }, EHoamatSaveResult::Ok, TEXT("rename"));
	Do([this, Slot]
	{
		FHoamatSlotInfo Info;
		Check(Save().FindSlot(TEXT("quick"), Info) && Info.Name == TEXT("Umbenannt"), TEXT("the new name is in the list"));
		Save().DeleteSlot(*Slot);
		Save().Flush();
		TArray<FString> Left;
		IFileManager::Get().FindFiles(Left, *(Folder / *Slot + TEXT("*")), true, false);
		Check(!Save().FindSlot(*Slot, Info) && Left.IsEmpty(), TEXT("delete takes the backups away too"));
	});
}

// --- old and new versions

void UHoamatSaveTest::BuildVersions()
{
	Until(TEXT("safe before the versions"), 30, [this] { return Save().IsSafe(); });
	Wait(1.5f);
	SaveAnd([this](UHoamatSaveSubsystem& S)
	{
		Money.Cents = 12;
		S.QuickSave();
	}, EHoamatSaveResult::Ok, TEXT("save with version 1"));
	Do([this]
	{
		TMap<int32, FHoamatSaveFormat::FStep> Steps2;
		Steps2.Add(1, [](FHoamatSlotInfo& Info, FJsonObject& Blocks)
		{
			// version 1 counted in euros
			const TSharedPtr<FJsonObject> Data = Blocks.GetObjectField(TEXT("test_money"))->GetObjectField(TEXT("data"));
			Data->SetNumberField(TEXT("cents"), Data->GetNumberField(TEXT("cents")) * 100);
			return true;
		});
		Save().UseForTest(Folder, FHoamatSaveFormat(2, Steps2));
		FHoamatSlotInfo Info;
		Check(Save().FindSlot(TEXT("quick"), Info) && Info.Version == 1 && Info.CanLoad(), TEXT("the old save is offered by the new version"));
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::Ok, TEXT("the new version loads the old save"));
	Do([this] { Check(Money.Cents == 1200, TEXT("and has converted it")); });
	Until(TEXT("safe in version 2"), 30, [this] { return Save().IsSafe(); });
	Wait(1.5f);
	SaveAnd([](UHoamatSaveSubsystem& S) { S.QuickSave(); }, EHoamatSaveResult::Ok, TEXT("save with version 2"));
	Do([this]
	{
		Save().UseForTest(Folder, FHoamatSaveFormat());
		FHoamatSlotInfo Info;
		Check(Save().FindSlot(TEXT("quick"), Info) && Info.State == EHoamatSaveResult::TooNew, TEXT("the old version sees that the save is too new"));
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::TooNew, TEXT("and does not load it"));
	Do([this] { Save().UseForTest(Folder, FHoamatSaveFormat(3, {})); });
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::CannotConvert, TEXT("a version without a way to convert says so"));
	Do([this] { Save().UseForTest(Folder, FHoamatSaveFormat()); });
}

// --- to another map and back

void UHoamatSaveTest::BuildTravel()
{
	SaveAnd([this](UHoamatSaveSubsystem& S)
	{
		Cast<IHoamatSaveWorld>(GetWorld()->GetAuthGameMode())->CaptureWorld(Remembered = FHoamatWorldState());
		Money.Cents = 77;
		S.QuickSave();
	}, EHoamatSaveResult::Ok, TEXT("save before changing the map"));
	Do([this]
	{
		Number = GetWorld()->GetUniqueID();
		UGameplayStatics::OpenLevel(this, OtherMap);
	});
	Until(TEXT("the other map"), 60, [this] { return GetWorld() && GetWorld()->GetOutermost()->GetName() == OtherMap && Car(); });
	Do([this] { Money.Cents = 0; });
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::Ok, TEXT("loading goes back to the saved map"));
	Do([this]
	{
		const float Off = Car() ? FVector::Dist(Car()->GetActorLocation(), Remembered.PlayerLocation) / 100 : -1;
		Check(GetWorld()->GetOutermost()->GetName() != OtherMap && Off >= 0 && Off < 2 && Money.Cents == 77, FString::Printf(TEXT("the vehicle is %.2f m from the saved place"), Off));
		Number = Car() ? Car()->GetActorLocation().Z : 0;
	});
	Wait(3);
	Do([this] { Check(Car() && FMath::Abs(Car()->GetActorLocation().Z - Number) < 200, TEXT("and has not fallen through the ground")); });
	LoadAnd([](UHoamatSaveSubsystem& S) { S.NewGame(); }, EHoamatSaveResult::Ok, TEXT("new game"));
	Do([this]
	{
		const FHoamatProgressState& Progress = UHoamatProgressSubsystem::Get(this)->GetState();
		Check(Car() && Money.Cents == 0 && Progress.PlaytimeSeconds < 1 && UHoamatProgressSubsystem::Get(this)->GetTotalDistance() < 2 && UHoamatDamageSubsystem::Get(this)->Count() == 0
			&& UHoamatStandingSubsystem::Get(this)->GetAttentionStep() == 0, TEXT("a new game starts from nothing"));
		Check(Save().GetSlots().Num() > 0, TEXT("the saves are still there"));
		Remembered.PlayerLocation = Car() ? Car()->GetActorLocation() : FVector::ZeroVector;
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.NewGame(TEXT("montan-an-der-weinstrasse"), TEXT("DA_Fendt"), TEXT("Zweiter Anlauf")); }, EHoamatSaveResult::Ok, TEXT("new game with a place and a vehicle"));
	Do([this]
	{
		const FName Near = Car() ? UHoamatProgressSubsystem::Get(this)->NearestPlace(Car()->GetActorLocation()) : NAME_None;
		Check(Car() && Car()->Data->GetFName() == TEXT("DA_Fendt"), TEXT("starts in the chosen vehicle"));
		// the empty test map has no ground at that place
		const bool bThere = GetWorld()->GetOutermost()->GetName().StartsWith(TEXT("/Game/"));
		Check(!bThere || Near == TEXT("montan-an-der-weinstrasse"), TEXT("starts at the chosen place: ") + Near.ToString());
		Check(Save().GetGameNumber() == 1 && Save().GetGameName() == TEXT("Zweiter Anlauf"), TEXT("the game has its name and number"));
	});
	Until(TEXT("the new game stands safely"), 60, [this] { return Save().IsSafe() && Car() && Car()->GetWheelsOnGround() == 4; });
	Wait(2);
	for (int32 i = 1; i <= 4; ++i)
	{
		SaveAnd([](UHoamatSaveSubsystem& S) { S.AutoSaveNow(); }, EHoamatSaveResult::Ok, FString::Printf(TEXT("automatic save %d of the new game"), i));
	}
	Do([this]
	{
		FHoamatSlotInfo Old, Last;
		TArray<FHoamatSlotInfo> Mine;
		Check(Save().GetContinueSlot(Last) && Last.Kind == EHoamatSlotKind::Auto && Last.GameName == TEXT("Zweiter Anlauf") && Last.GameNumber == 1, TEXT("its saves carry the name"));
		for (const FHoamatSlotInfo& Info : Save().GetSlots())
		{
			if (Info.Kind == EHoamatSlotKind::Auto && Info.Game == Last.Game)
			{
				Mine.Add(Info);
			}
		}
		Check(Mine.Num() == 3 && Mine[0].Slot != Mine[1].Slot, TEXT("it has three automatic saves of its own"));
		Check(Save().FindSlot(TEXT("auto-2"), Old) && Old.Game != Last.Game, TEXT("those of the other game are still there"));
		Save().SetGameName(FString());
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.Continue(); }, EHoamatSaveResult::Ok, TEXT("continue the new game"));
	Do([this] { Check(Save().GetGameName() == TEXT("Zweiter Anlauf") && Save().GetGameNumber() == 1, TEXT("the name is loaded with it")); });

	// the quick save of every game
	const TSharedRef<FString> Own = MakeShared<FString>();
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::NotFound, TEXT("no quick load from another game"));
	Until(TEXT("safe for the quick save"), 30, [this] { return Save().IsSafe(); });
	Wait(1.5f);
	SaveAnd([this](UHoamatSaveSubsystem& S)
	{
		Money.Cents = 501;
		S.QuickSave();
	}, EHoamatSaveResult::Ok, TEXT("quick save of the new game"));
	Do([this, Own]
	{
		FHoamatSlotInfo Mine, Old;
		Save().GetContinueSlot(Mine);
		*Own = Mine.Slot;
		Check(Mine.Kind == EHoamatSlotKind::Quick && Mine.Slot.StartsWith(TEXT("quick-")), TEXT("it has its own slot: ") + Mine.Slot);
		Check(Save().FindSlot(TEXT("quick"), Old) && Old.Game != Mine.Game, TEXT("the quick save of the other game is still there"));
		Money.Cents = 0;
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::Ok, TEXT("quick load of the new game"));
	Do([this, Own]
	{
		Check(Money.Cents == 501, TEXT("it is its own save"));
		// as an older version has left it: this game in the shared slot
		Save().Flush();
		TArray<uint8> Bytes;
		Check(FFileHelper::LoadFileToArray(Bytes, *Save().FileOf(*Own)) && FFileHelper::SaveArrayToFile(Bytes, *Save().FileOf(TEXT("quick"))), TEXT("a save of an older version"));
		Save().DeleteSlot(*Own);
		Save().RefreshSlots();
		Save().Flush();
		Money.Cents = 0;
	});
	LoadAnd([](UHoamatSaveSubsystem& S) { S.QuickLoad(); }, EHoamatSaveResult::Ok, TEXT("the old shared slot is still read"));
	Do([this]
	{
		FHoamatSlotInfo Old;
		Check(Money.Cents == 501 && Save().FindSlot(TEXT("quick"), Old) && Old.Kind == EHoamatSlotKind::Quick, TEXT("with what was in it"));
	});
}

// --- settings and keys

void UHoamatSaveTest::BuildSettings()
{
	UHoamatSettingsSubsystem* S = UHoamatSettingsSubsystem::Get(this);
	const FString File = Folder / TEXT("settings.json");
	Until(TEXT("the vehicle stands for the keys"), 60, [this] { return Car() && Car()->GetWheelsOnGround() == 4; });
	Wait(2);
	Do([this, S, File]
	{
		Check(S->GetPages().Num() == 6, FString::Printf(TEXT("%d pages of settings"), S->GetPages().Num()));
		Check(S->SetNumber(TEXT("field_of_view"), 500) && S->GetNumber(TEXT("field_of_view")) == 120, TEXT("numbers are limited"));
		Check(!S->SetValue(TEXT("units"), TEXT("furlongs")) && S->GetValue(TEXT("units")) == TEXT("metric"), TEXT("unknown options are refused"));
		Check(!S->IsEnabled(TEXT("color_filter_strength")) && S->SetValue(TEXT("color_filter"), TEXT("protanopia")) && S->IsEnabled(TEXT("color_filter_strength")),
			TEXT("settings that depend on others"));
		S->SetValue(TEXT("quality"), TEXT("low"));
		const IConsoleVariable* Shadows = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.ShadowQuality"));
		Check(S->GetValue(TEXT("shadows")) == TEXT("low") && Shadows->GetInt() == 0, TEXT("the overall quality sets the parts and the engine"));
		S->SetValue(TEXT("shadows"), TEXT("high"));
		Check(S->GetValue(TEXT("quality")) == TEXT("custom") && Shadows->GetInt() == 2, TEXT("one other part makes it custom"));
		S->SetValue(TEXT("shadows"), TEXT("low"));
		Check(S->GetValue(TEXT("quality")) == TEXT("low"), TEXT("all the same again is that level"));
		S->SetValue(TEXT("volume_music"), TEXT("0.35"));
		Check(S->GetSoundClass(TEXT("music")) != nullptr, TEXT("there is a sound class for the music"));

		Check(S->CanUseKey(TEXT("throttle.key1"), EKeys::T) && !S->CanUseKey(TEXT("throttle.key1"), EKeys::Escape) && !S->CanUseKey(TEXT("throttle.key1"), EKeys::Gamepad_LeftX)
			&& !S->CanUseKey(TEXT("steer.pad"), EKeys::Gamepad_FaceButton_Left) && S->CanUseKey(TEXT("throttle.pad"), EKeys::Gamepad_FaceButton_Left), TEXT("which keys fit"));
		Check(S->GetConflicts(TEXT("throttle.key1"), EKeys::C) == TArray<FName>({ TEXT("camera.key1") }), TEXT("a key in use is found"));
		const UHoamatPlayerControls* OnFoot = Car()->GetController() ? Car()->GetController()->FindComponentByClass<UHoamatPlayerControls>() : nullptr;
		Check(OnFoot && OnFoot->GetKey(TEXT("IA_Use"), false) == EKeys::E && S->GetKey(TEXT("interact.key1")) == EKeys::E, TEXT("the walking keys are in the settings"));
		Check(S->GetConflicts(TEXT("interact.key1"), EKeys::V).IsEmpty() && S->GetConflicts(TEXT("interact.key1"), EKeys::Q) == TArray<FName>({ TEXT("shoulder.key1") })
			&& S->GetConflicts(TEXT("interact.key1"), EKeys::M) == TArray<FName>({ TEXT("map.key1") }) && S->GetConflicts(TEXT("stroll.pad"), EKeys::Gamepad_DPad_Down).IsEmpty(),
			TEXT("keys on foot and for driving do not disturb each other"));
		S->SetKey(TEXT("interact.key1"), EKeys::V);
		Check(OnFoot && OnFoot->GetKey(TEXT("IA_Use"), false) == EKeys::V && S->GetKey(TEXT("next_vehicle.key1")) == EKeys::V, TEXT("a new key on foot arrives"));
		S->SetNumber(TEXT("mouse_sensitivity"), 2);
		Check(OnFoot && OnFoot->LookSpeed == 2 && OnFoot->StickLookSpeed == 0.5f, TEXT("the mouse is faster on foot too, the stick is not"));
		S->SetNumber(TEXT("mouse_sensitivity"), 1);
		S->SetKey(TEXT("throttle.key1"), EKeys::C);
		S->SetKey(TEXT("handbrake.key2"), EKeys::B);
		Check(S->GetKey(TEXT("throttle.key1")) == EKeys::C && !S->GetKey(TEXT("camera.key1")).IsValid(), TEXT("the key goes to the new control"));
		Number = Car()->GetActorLocation().X;
		Remembered.PlayerLocation = Car()->GetActorLocation();
		Key(TEXT("W"), 1);
	});
	Wait(1);
	Do([this]
	{
		Check(FVector::Dist(Car()->GetActorLocation(), Remembered.PlayerLocation) < 50, TEXT("the old key does nothing"));
		Key(TEXT("W"), 0);
		Key(TEXT("C"), 1);
	});
	Wait(3);
	Do([this]
	{
		Check(Car()->GetSpeedKmh() > 5, FString::Printf(TEXT("the new key drives: %.0f km/h"), Car()->GetSpeedKmh()));
		Key(TEXT("C"), 0);
		Key(TEXT("B"), 1);
	});
	Wait(0.2f);
	Do([this, S]
	{
		Check(Car()->GetHandbrake(), TEXT("a second key that was empty before works"));
		Key(TEXT("B"), 0);
	});
	Wait(0.2f);
	Do([this, S]
	{
		S->SetValue(TEXT("handbrake_mode"), TEXT("toggle"));
	});
	Wait(0.2f);
	Do([this]
	{
		Check(!Car()->GetHandbrake(), TEXT("the handbrake is released"));
		Key(TEXT("SpaceBar"), 1);
	});
	Wait(0.2f);
	Do([this] { Key(TEXT("SpaceBar"), 0); });
	Wait(0.2f);
	Do([this, S, File]
	{
		Check(Car()->GetHandbrake(), TEXT("toggled, the handbrake stays on"));
		S->Store();
		S->Load();
		Check(S->GetValue(TEXT("volume_music")) == TEXT("0.35") && S->GetValue(TEXT("quality")) == TEXT("low") && S->GetKey(TEXT("throttle.key1")) == EKeys::C
			&& !S->GetKey(TEXT("camera.key1")).IsValid(), TEXT("settings and keys are stored and read"));
		S->SetValue(TEXT("units"), TEXT("imperial"));
		S->Store();
		FFileHelper::SaveStringToFile(TEXT("{ broken"), *File);
		S->Load();
		Check(S->GetValue(TEXT("volume_music")) == TEXT("0.35") && S->GetValue(TEXT("units")) == TEXT("metric"), TEXT("a damaged settings file is read from its backup"));

		const FString Old = S->GetValue(TEXT("window_mode"));
		S->SetValue(TEXT("window_mode"), Old == TEXT("windowed") ? TEXT("borderless") : TEXT("windowed"));
		Check(S->IsDisplayPending(), TEXT("the window waits for ApplyDisplay"));
		S->ApplyDisplay();
		Check(!S->IsDisplayPending() && S->GetConfirmSeconds() > 10, TEXT("the countdown runs"));
	});
	Until(TEXT("the display goes back by itself"), 30, [S] { return S->GetConfirmSeconds() <= 0; });
	Do([this, S]
	{
		Check(S->IsDefault(TEXT("window_mode")) && !S->IsDisplayPending(), TEXT("without an answer the old window comes back"));
		for (const FName& Page : S->GetPages())
		{
			S->ResetPage(Page);
		}
		bool bAll = S->GetKey(TEXT("throttle.key1")) == EKeys::W && S->GetKey(TEXT("camera.key1")) == EKeys::C;
		for (const FName& Page : S->GetPages())
		{
			for (const FHoamatSetting& Setting : S->GetSettings(Page))
			{
				bAll = bAll && S->IsDefault(Setting.Id);
			}
		}
		Check(bAll, TEXT("reset puts everything back"));
		S->Store();
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	});
}
