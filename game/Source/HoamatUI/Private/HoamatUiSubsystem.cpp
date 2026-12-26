#include "HoamatUiSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "HoamatProgress.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSettings.h"
#include "HoamatStanding.h"
#include "HoamatTitleMode.h"
#include "HoamatUiConfig.h"
#include "HoamatUiGame.h"
#include "HoamatUiInput.h"
#include "HoamatUiKeys.h"
#include "HoamatUiLog.h"
#include "HoamatUiRoot.h"
#include "HoamatUiTest.h"
#include "HoamatUiText.h"
#include "HoamatVehicle.h"

#include "HoamatVehicleData.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "MoviePlayer.h"


namespace
{
	/** Above everything else that the game puts into its picture */
	constexpr int32 Depth = 50;
}

UHoamatUiSubsystem* UHoamatUiSubsystem::Get(const UObject* WorldContext)
{
	const UGameInstance* Game = UGameplayStatics::GetGameInstance(WorldContext);
	return Game ? Game->GetSubsystem<UHoamatUiSubsystem>() : nullptr;
}

bool UHoamatUiSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningCommandlet() && !IsRunningDedicatedServer() && FSlateApplication::IsInitialized();
}

void UHoamatUiSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UHoamatSettingsSubsystem* Settings = Collection.InitializeDependency<UHoamatSettingsSubsystem>();
	UHoamatProgressSubsystem* Progress = Collection.InitializeDependency<UHoamatProgressSubsystem>();
	UHoamatStandingSubsystem* Standing = Collection.InitializeDependency<UHoamatStandingSubsystem>();
	UHoamatSaveSubsystem* Save = Collection.InitializeDependency<UHoamatSaveSubsystem>();
	if (!Settings || !Progress || !Standing || !Save)
	{
		return;
	}
	Settings->OnChanged.AddDynamic(this, &UHoamatUiSubsystem::OnSettingChanged);
	Settings->OnControlsChanged.AddDynamic(this, &UHoamatUiSubsystem::OnControlsChanged);
	Settings->OnDisplayConfirm.AddDynamic(this, &UHoamatUiSubsystem::OnDisplayConfirm);
	Progress->OnPlaceDiscovered.AddDynamic(this, &UHoamatUiSubsystem::OnPlaceDiscovered);
	Save->OnSlotsChanged.AddDynamic(this, &UHoamatUiSubsystem::OnSlotsChanged);
	Save->OnSaveStarted.AddDynamic(this, &UHoamatUiSubsystem::OnSaveStarted);
	Save->OnSaveFinished.AddDynamic(this, &UHoamatUiSubsystem::OnSaveFinished);
	Save->OnLoadPhase.AddDynamic(this, &UHoamatUiSubsystem::OnLoadPhase);
	Save->OnLoadFinished.AddDynamic(this, &UHoamatUiSubsystem::OnLoadFinished);
	PadHandle = IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().AddLambda([this](EInputDeviceConnectionState State, FPlatformUserId, FInputDeviceId)
	{
		if (Root && State == EInputDeviceConnectionState::Disconnected)
		{
			Root->PadLost();
		}
	});
	// opening a map stops the game; the movie player goes on drawing the loading screen. The editor has none.
	if (IsMoviePlayerEnabled())
	{
		MovieHandle = GetMoviePlayer()->OnPrepareLoadingScreen().AddWeakLambda(this, [this]
		{
			FLoadingScreenAttributes Movie;
			Movie.WidgetLoadingScreen = Root ? Root->LoadingForMovie() : nullptr;
			if (Movie.WidgetLoadingScreen)
			{
				GetMoviePlayer()->SetViewportDPIScale(1);
				GetMoviePlayer()->SetupLoadingScreen(Movie);
			}
		});
	}
	bReady = true;
	OnSettingChanged(NAME_None);
	Test = FHoamatUiTest::FromCommandLine(this);
}

void UHoamatUiSubsystem::SaveBeforeLeaving()
{
	UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(this);
	if (Save && Save->CanSave() && !Save->IsLoading())
	{
		Save->AutoSaveNow();
		Save->Flush();
	}
}

void UHoamatUiSubsystem::Deinitialize()
{
	bReady = false;
	IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().Remove(PadHandle);
	Test.Reset();
	if (MovieHandle.IsValid() && IsMoviePlayerEnabled())
	{
		GetMoviePlayer()->OnPrepareLoadingScreen().Remove(MovieHandle);
	}
	if (Input && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(Input);
	}
	Input.Reset();
	if (Root && GetGameInstance()->GetGameViewportClient())
	{
		GetGameInstance()->GetGameViewportClient()->RemoveViewportWidgetContent(Root.ToSharedRef());
	}
	Root.Reset();
	Super::Deinitialize();
}

TStatId UHoamatUiSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatUiSubsystem, STATGROUP_Tickables);
}

APlayerController* UHoamatUiSubsystem::Player() const
{
	return GetGameInstance()->GetFirstLocalPlayerController();
}

bool UHoamatUiSubsystem::IsTitle() const
{
	const UWorld* World = GetWorld();
	return World && Cast<AHoamatTitleMode>(World->GetAuthGameMode());
}

FString UHoamatUiSubsystem::CreatorMap() const
{
	const FHoamatUiConfig& Config = FHoamatUiConfig::Get();
	return !CreatorForTest.IsEmpty() ? CreatorForTest : Config.bCreator ? Config.CreatorMap : FString();
}

bool UHoamatUiSubsystem::HasCreator() const
{
	const FString Map = CreatorMap();
	return FPackageName::IsValidLongPackageName(Map) && FPackageName::DoesPackageExist(Map);
}

bool UHoamatUiSubsystem::IsCreator() const
{
	const UWorld* World = GetWorld();
	// also while the menu does not offer it: its level can be started directly
	const FString& Map = CreatorForTest.IsEmpty() ? FHoamatUiConfig::Get().CreatorMap : CreatorForTest;
	return World && !IsTitle() && World->GetOutermost()->GetName() == Map;
}

void UHoamatUiSubsystem::ToCreator()
{
	if (HasCreator())
	{
		UGameplayStatics::OpenLevel(this, *CreatorMap());
	}
}

void UHoamatUiSubsystem::Tick(float DeltaSeconds)
{
	UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
	UWorld* World = GetWorld();
	if (!Viewport || !World || !World->HasBegunPlay() || !Player())
	{
		return;
	}
	if (!Root)
	{
		SAssignNew(Root, SHoamatUiRoot, this);
		Input = MakeShared<FHoamatUiInput>(Root.ToSharedRef());
		FSlateApplication::Get().RegisterInputPreProcessor(Input);
	}
	if (!Root->GetParentWidget())
	{
		Viewport->AddViewportWidgetContent(Root.ToSharedRef(), Depth);
		// the cross of the window and Alt+F4
		Viewport->OnWindowCloseRequested().BindWeakLambda(this, [this]
		{
			SaveBeforeLeaving();
			return true;
		});
	}
	ReadDrive();
	if (Known != World)
	{
		Known = World;
		EnterWorld(World);
	}
	if (Test)
	{
		Test->Tick(DeltaSeconds);
	}
}

void UHoamatUiSubsystem::EnterWorld(UWorld* World)
{
	// what was said and offered belongs to the world before; a target may have been set in the new one already
	Targets.RemoveAll([World](const FHoamatUiTarget& Target) { return Target.World != World; });
	Root->ShowTargets();
	if (TasksWorld != World)
	{
		OpenTasks.Reset();
		FinishedTasks.Reset();
	}
	if (BlackWorld != World)
	{
		Root->DropBlack();
	}
	Root->SetPrompt(NAME_None, FText());
	Root->ShowSubtitle(FText(), FText(), 0);
	if (IsTitle())
	{
		Root->ForgetRoute();
		Root->Open(EHoamatScreen::Title, true);
	}
	else if (UHoamatSaveSubsystem::Get(this)->IsLoading())
	{
		// the new player needs the input mode again
		Root->Open(EHoamatScreen::Loading, true);
	}
	else
	{
		Root->CloseAll();
	}
	// the creator has its own screens and keys
	if (IsCreator())
	{
		Root->SetVisibility(EVisibility::Collapsed);
	}
}

void UHoamatUiSubsystem::ReadDrive()
{
	Drive = FHoamatDrive();
	const APlayerController* Controller = Player();
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (Pawn)
	{
		Drive.bPlaying = true;
		Drive.Location = Pawn->GetActorLocation();
		Drive.Yaw = Pawn->GetActorRotation().Yaw;
		if (const AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Pawn))
		{
			Drive.Vehicle = Vehicle->Data;
			Drive.Kmh = Vehicle->GetSpeedKmh();
			Drive.Gear = Vehicle->GetGear();
			Drive.Rpm = Vehicle->GetRpm();
			Drive.bHandbrake = Vehicle->GetHandbrake();
		}
	}
	if (DriveForTest)
	{
		DriveForTest(Drive);
	}
}

const UHoamatVehicleCatalog* UHoamatUiSubsystem::GetCatalog()
{
	if (CatalogForTest)
	{
		return CatalogForTest;
	}
	if (!Catalog)
	{
		Catalog = LoadObject<UHoamatVehicleCatalog>(nullptr, *FHoamatUiConfig::Get().Catalog, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	return Catalog;
}

void UHoamatUiSubsystem::ChooseVehicle(int32 Index)
{
	if (IHoamatUiGame* Game = GetWorld() ? Cast<IHoamatUiGame>(GetWorld()->GetAuthGameMode()) : nullptr)
	{
		Game->ChooseVehicle(Index);
		const UHoamatVehicleCatalog* All = GetCatalog();
		if (All && All->Vehicles.IsValidIndex(Index) && All->Vehicles[Index])
		{
			ShowMessage(HoamatUi::T(TEXT("msg.vehicle"), All->Vehicles[Index]->DisplayName), FText());
		}
	}
}

void UHoamatUiSubsystem::ToTitle()
{
	UGameplayStatics::SetGamePaused(this, false);
	UGameplayStatics::OpenLevel(this, *FHoamatUiConfig::Get().TitleMap, true, TEXT("game=/Script/HoamatUI.HoamatTitleMode"));
}

FText UHoamatUiSubsystem::Text(const FString& Key)
{
	return HoamatUi::T(Key);
}

void UHoamatUiSubsystem::ShowMessage(const FText& Title, const FText& Body)
{
	FHoamatMessage& Message = Messages.AddDefaulted_GetRef();
	Message.Title = Title;
	Message.Body = Body;
	Message.When = FDateTime::UtcNow();
	if (Root)
	{
		Root->Toast(Message);
	}
	if (Messages.Num() > FHoamatUiConfig::Get().RememberedMessages)
	{
		Messages.RemoveAt(0);
	}
}

void UHoamatUiSubsystem::ShowEnd(const FHoamatBill& NewBill)
{
	Bill = NewBill;
	if (Root)
	{
		Root->Open(EHoamatScreen::End, true);
	}
}

void UHoamatUiSubsystem::ShowTalk(const FText& Speaker, const FText& Line, const TArray<FText>& Answers)
{
	Talk = { Speaker, Line, Answers };
	if (Root)
	{
		Root->Open(EHoamatScreen::Talk, true);
	}
}

void UHoamatUiSubsystem::CloseTalk()
{
	if (GetScreen() == EHoamatScreen::Talk)
	{
		Root->CloseAll();
	}
}

void UHoamatUiSubsystem::Answer(int32 Index)
{
	if (Index == INDEX_NONE)
	{
		CloseTalk();
	}
	OnTalkAnswer.Broadcast(Index);
}

void UHoamatUiSubsystem::ShowSubtitle(const FText& Speaker, const FText& Line, float Seconds)
{
	if (Root)
	{
		Root->ShowSubtitle(Speaker, Line, Seconds);
	}
}

void UHoamatUiSubsystem::SetPrompt(FName Control, const FText& What)
{
	if (Root)
	{
		Root->SetPrompt(Control, What);
	}
}

void UHoamatUiSubsystem::ShowBlack(const FText& Line, bool bAtOnce)
{
	BlackWorld = GetWorld();
	if (Root)
	{
		Root->ShowBlack(Line, bAtOnce);
	}
}

void UHoamatUiSubsystem::HideBlack()
{
	if (Root)
	{
		Root->HideBlack();
	}
}

bool UHoamatUiSubsystem::IsFullyBlack() const
{
	return Root && Root->IsFullyBlack();
}

bool UHoamatUiSubsystem::IsBlackShown() const
{
	return Root && Root->IsBlackShown();
}

FText UHoamatUiSubsystem::TimeLine(int32 Minutes, const FDateTime& Now)
{
	const int32 Hours = FMath::RoundToInt32(Minutes / 60.f);
	return Minutes < 60 ? HoamatUi::T(TEXT("black.clock"), FText::FromString(FString::Printf(TEXT("%d:%02d"), Now.GetHour(), Now.GetMinute())))
		: Hours == 1 ? HoamatUi::T(TEXT("black.hour")) : HoamatUi::T(TEXT("black.hours"), FText::AsNumber(Hours));
}

const FVector2D* FHoamatUiTarget::Nearest(const FVector2D& From) const
{
	const FVector2D* Out = nullptr;
	for (const FVector2D& Place : Places)
	{
		if (!Out || FVector2D::DistSquared(From, Place) < FVector2D::DistSquared(From, *Out))
		{
			Out = &Place;
		}
	}
	return Out;
}

void UHoamatUiSubsystem::SetTarget(FName Id, const FText& Title, const FText& Step, const TArray<FVector2D>& Places)
{
	Targets.RemoveAll([Id](const FHoamatUiTarget& Target) { return Target.Id == Id; });
	Targets.Add({ Id, Title, Step, Places, GetWorld() });
	if (Root)
	{
		Root->ShowTargets();
	}
}

void UHoamatUiSubsystem::SetTasks(const TArray<FHoamatUiTask>& Open, const TArray<FHoamatUiTask>& Finished)
{
	OpenTasks = Open;
	FinishedTasks = Finished;
	TasksWorld = GetWorld();
	if (Root)
	{
		Root->TasksChanged();
	}
}

void UHoamatUiSubsystem::ClearTarget(FName Id)
{
	Targets.RemoveAll([Id](const FHoamatUiTarget& Target) { return Id.IsNone() || Target.Id == Id; });
	if (Root)
	{
		Root->ShowTargets();
	}
}

void UHoamatUiSubsystem::Open(EHoamatScreen Screen)
{
	if (Root)
	{
		Root->Open(Screen);
	}
}

void UHoamatUiSubsystem::CloseAll()
{
	if (Root)
	{
		Root->CloseAll();
	}
}

EHoamatScreen UHoamatUiSubsystem::GetScreen() const
{
	return Root ? Root->GetScreen() : EHoamatScreen::None;
}

// --- events

void UHoamatUiSubsystem::OnSettingChanged(FName Id)
{
	const UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(this);
	HoamatUi::SetHighContrast(Settings->IsOn(TEXT("high_contrast")));
	HoamatUi::SetImperial(Settings->GetValue(TEXT("units")) == TEXT("imperial"));
	HoamatKeys::UsePlayStation(Settings->GetValue(TEXT("button_symbols")) == TEXT("playstation"));
	FHoamatMap::Get().SetNames(Settings->GetValue(TEXT("place_names")));
	static const TSet<FName> Rebuilds = { TEXT("high_contrast"), TEXT("language"), TEXT("units"), TEXT("button_symbols"), TEXT("place_names"), TEXT("ui_scale") };
	if (Root && Rebuilds.Contains(Id))
	{
		Root->Refresh();
	}
}

void UHoamatUiSubsystem::OnControlsChanged()
{
	if (Root)
	{
		Root->Refresh();
	}
}

void UHoamatUiSubsystem::OnSlotsChanged()
{
	const EHoamatScreen Screen = GetScreen();
	if (Screen == EHoamatScreen::Title || Screen == EHoamatScreen::Load || Screen == EHoamatScreen::Save)
	{
		Root->Refresh();
	}
}

void UHoamatUiSubsystem::OnSaveStarted(const FString& Slot, EHoamatSlotKind Kind)
{
	if (Root)
	{
		Root->ShowSaving(true, true);
	}
}

void UHoamatUiSubsystem::OnSaveFinished(const FString& Slot, EHoamatSlotKind Kind, EHoamatSaveResult Result)
{
	const bool bOk = Result == EHoamatSaveResult::Ok;
	if (Root)
	{
		Root->ShowSaving(false, bOk);
	}
	if (!bOk)
	{
		ShowMessage(HoamatUi::T(TEXT("save.result.") + StaticEnum<EHoamatSaveResult>()->GetNameStringByValue(int64(Result))), FText());
	}
}

void UHoamatUiSubsystem::OnLoadPhase(EHoamatLoadPhase Phase)
{
	if (Root)
	{
		Root->ShowPhase(Phase);
	}
}

void UHoamatUiSubsystem::OnLoadFinished(const FString& Slot, EHoamatSaveResult Result)
{
	if (!Root)
	{
		return;
	}
	const bool bOk = Result == EHoamatSaveResult::Ok || Result == EHoamatSaveResult::OkFromBackup;
	WelcomePlace = NAME_None;
	if (bOk)
	{
		// what was said before belongs to another game or to a time that has not happened
		Messages.Reset();
		Root->ClearToasts();
		if (Slot.IsEmpty())
		{
			Welcome();
		}
	}
	if (Result != EHoamatSaveResult::Ok)
	{
		ShowMessage(HoamatUi::T(Slot.StartsWith(TEXT("quick")) && Result == EHoamatSaveResult::NotFound ? FString(TEXT("save.quick_none"))
			: TEXT("save.result.") + StaticEnum<EHoamatSaveResult>()->GetNameStringByValue(int64(Result))), FText());
	}
	if (Root->GetScreen() == EHoamatScreen::Loading)
	{
		// a failed load from the title goes back there, with the message in the list of games
		IsTitle() ? Root->Open(EHoamatScreen::Title, true) : Root->CloseAll();
	}
	if (!bOk && IsTitle())
	{
		Root->ShowProblem(Messages.Last().Title);
	}
}

void UHoamatUiSubsystem::Welcome()
{
	const APawn* Pawn = Player() ? Player()->GetPawn() : nullptr;
	const UHoamatProgressSubsystem* Progress = UHoamatProgressSubsystem::Get(this);
	WelcomePlace = Pawn && Progress ? Progress->NearestPlace(Pawn->GetActorLocation()) : NAME_None;
	const FText Name = FHoamatMap::Get().PlaceName(WelcomePlace);
	const FString Own = TEXT("msg.welcome_text.") + WelcomePlace.ToString();
	ShowMessage(Name.IsEmpty() ? HoamatUi::T(TEXT("msg.welcome_nowhere")) : HoamatUi::T(TEXT("msg.welcome"), Name),
		HoamatUi::T(HoamatUi::HasText(Own) ? Own : TEXT("msg.welcome_text")));
}

void UHoamatUiSubsystem::OnPlaceDiscovered(FName Place)
{
	// the welcome has said it already
	if (Place == WelcomePlace)
	{
		return;
	}
	ShowMessage(HoamatUi::T(TEXT("msg.place"), FHoamatMap::Get().PlaceName(Place)), FText());
}

void UHoamatUiSubsystem::OnDisplayConfirm(float SecondsLeft)
{
	if (Root)
	{
		Root->AskKeepDisplay(SecondsLeft);
	}
}
