#include "HoamatUiTest.h"

#include "Engine/Engine.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HoamatProgress.h"
#include "HoamatSaveFormat.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSettings.h"
#include "HoamatSoundSubsystem.h"
#include "HoamatStanding.h"
#include "HoamatUiLog.h"
#include "HoamatUiPaint.h"
#include "HoamatUiRoot.h"
#include "HoamatUiSubsystem.h"
#include "HoamatUiText.h"
#include "HoamatVehicleData.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** Frames until the engine has finished its first shaders and fonts */
	constexpr int32 Warmup = 120;
	constexpr int32 AfterScreen = 40;
	constexpr double Patience = 90;
}

TSharedPtr<FHoamatUiTest> FHoamatUiTest::FromCommandLine(UHoamatUiSubsystem* Ui)
{
#if UE_BUILD_SHIPPING
	return nullptr;
#else
	const TSharedRef<FHoamatUiTest> Out = MakeShared<FHoamatUiTest>();
	Out->Ui = Ui;
	FParse::Value(FCommandLine::Get(), TEXT("HoamatUiTest="), Out->ReportFile);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatUiShots="), Out->ShotFolder);
	if (Out->ReportFile.IsEmpty() && Out->ShotFolder.IsEmpty())
	{
		return nullptr;
	}
	Out->Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HoamatUiTest") / FPaths::GetBaseFilename(Out->ReportFile.IsEmpty() ? Out->ShotFolder : Out->ReportFile));
	IFileManager::Get().DeleteDirectory(*Out->Folder, false, true);
	HoamatUi::Audit().bOn = true;
	// warnings of the engine lie over the pictures otherwise
	GAreScreenMessagesEnabled = false;
	Out->Use(FString());
	Out->Add([] {}, Warmup);
	Out->BuildTest();
	if (!Out->ShotFolder.IsEmpty())
	{
		FString Values;
		FParse::Value(FCommandLine::Get(), TEXT("HoamatUiSet="), Values, false);
		TArray<FString> Variants;
		Values.ParseIntoArray(Variants, TEXT(";"));
		for (const FString& Variant : Variants)
		{
			Out->Add([Test = &Out.Get(), Variant] { Test->Use(Variant); });
			Out->ToTitle();
			Out->BuildShots();
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("HoamatUiPlay")))
	{
		Out->Add([Test = &Out.Get()]
		{
			Test->Use(TEXT("name=play"));
			Test->Ui->DriveForTest = nullptr;
			Test->Ui->CatalogForTest = nullptr;
			Test->Saves().UseForTest(Test->Folder / TEXT("play"), FHoamatSaveFormat());
		});
		Out->ToTitle();
		Out->BuildPlay();
	}
	return Out;
#endif
}

void FHoamatUiTest::Use(const FString& Variant)
{
	// a new file for each: everything else has its usual value
	Settings().UseForTest(Folder / FString::Printf(TEXT("settings-%d.json"), Next));
	Settings().SetValue(TEXT("language"), TEXT("de"));
	FIntPoint Window(1920, 1080);
	Prefix.Reset();
	TArray<FString> Pairs;
	Variant.ParseIntoArray(Pairs, TEXT(","));
	for (const FString& Pair : Pairs)
	{
		FString Id, Value, Height;
		Pair.Split(TEXT("="), &Id, &Value);
		if (Id == TEXT("name"))
		{
			Prefix = Value + TEXT("/");
		}
		else if (Id == TEXT("size") && Value.Split(TEXT("x"), &Value, &Height))
		{
			Window = FIntPoint(FCString::Atoi(*Value), FCString::Atoi(*Height));
		}
		else if (!Settings().SetValue(*Id, Value))
		{
			Check(false, TEXT("setting ") + Pair);
		}
	}
	FSystemResolution::RequestResolutionChange(Window.X, Window.Y, EWindowMode::Windowed);
	Ui->Hud = FHoamatHudState();
	UHoamatStandingSubsystem::Get(Ui)->SetAttention(0);
	bDriving = true;
	MakeVehicles();
	MakeSaves();
}

void FHoamatUiTest::ToTitle()
{
	Add([this] { Ui->ToTitle(); }, 20);
	Add([] {}, Warmup);
}

SHoamatUiRoot& FHoamatUiTest::Root() const
{
	return *Ui->GetRoot();
}

UHoamatSettingsSubsystem& FHoamatUiTest::Settings() const
{
	return *UHoamatSettingsSubsystem::Get(Ui);
}

UHoamatSaveSubsystem& FHoamatUiTest::Saves() const
{
	return *UHoamatSaveSubsystem::Get(Ui);
}

// --- steps

void FHoamatUiTest::Tick(float Delta)
{
	if (Next >= Steps.Num() || ++Frames < Steps[Next].Wait)
	{
		return;
	}
	if (Next < Steps.Num() && Steps[Next].Until)
	{
		const double Now = FPlatformTime::Seconds();
		Since = Since > 0 ? Since : Now;
		const bool bThere = Steps[Next].Until();
		if (!bThere && Now - Since < Patience)
		{
			return;
		}
		Check(bThere, FString::Printf(TEXT("%s (%.0f s)"), *Steps[Next].What, Now - Since));
		Since = 0;
	}
	Frames = 0;
	const TFunction<void()> Do = Steps[Next++].Do;
	Do();
	if (Next >= Steps.Num())
	{
		Finish();
	}
}

void FHoamatUiTest::Finish()
{
	for (const FString& Problem : HoamatUi::Audit().Problems)
	{
		Overflowing.Add(Problem);
	}
	Check(Overflowing.IsEmpty(), TEXT("all texts fit"));
	for (const FString& One : Overflowing)
	{
		Report.Add(TEXT("     ") + One);
	}
	Report.Add(FString::Printf(TEXT("%d checks failed"), Failed));
	if (!ReportFile.IsEmpty())
	{
		FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
	}
	if (!ShotFolder.IsEmpty())
	{
		FFileHelper::SaveStringArrayToFile(Report, *(ShotFolder / TEXT("texts.txt")), FFileHelper::EEncodingOptions::ForceUTF8);
	}
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
}

void FHoamatUiTest::Check(bool bOk, const FString& What)
{
	Failed += bOk ? 0 : 1;
	Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
	UE_LOG(LogHoamatUi, Display, TEXT("UI %s %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
}

void FHoamatUiTest::Shot(const FString& Name)
{
	Add([this, Name]
	{
		LookForOverflow(Prefix + Name);
		if (!ShotFolder.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(ShotFolder / Prefix + Name + TEXT(".png"), true, false);
		}
	}, AfterScreen);
	Add([] {}, 6);
}

// --- input as from the devices

void FHoamatUiTest::Press(const FKey& Key)
{
	const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
	FSlateApplication::Get().ProcessKeyDownEvent(Event);
	FSlateApplication::Get().ProcessKeyUpEvent(Event);
}

void FHoamatUiTest::Hold(const FKey& Key, bool bDown)
{
	const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
	bDown ? FSlateApplication::Get().ProcessKeyDownEvent(Event) : FSlateApplication::Get().ProcessKeyUpEvent(Event);
}

void FHoamatUiTest::Analog(const FKey& Key, float Value)
{
	FSlateApplication::Get().ProcessAnalogInputEvent(FAnalogInputEvent(Key, FModifierKeysState(), 0, false, 0, 0, Value));
}

void FHoamatUiTest::MouseMove(const FVector2D& To)
{
	FSlateApplication& Slate = FSlateApplication::Get();
	Slate.SetCursorPos(To);
	Slate.ProcessMouseMoveEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, To, Cursor, Slate.GetPressedMouseButtons(), EKeys::Invalid, 0, FModifierKeysState()));
	Cursor = To;
}

void FHoamatUiTest::MouseDown(const FVector2D& At)
{
	MouseMove(At);
	// offscreen, unseen notifications of the editor take clicks in the lower right corner
	TArray<TSharedRef<SWindow>> Windows;
	FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
	for (const TSharedRef<SWindow>& Window : Windows)
	{
		if (Window->GetType() == EWindowType::Notification)
		{
			Window->HideWindow();
		}
	}
	FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, FPointerEvent(FSlateApplication::CursorPointerIndex, At, At,
		{ EKeys::LeftMouseButton }, EKeys::LeftMouseButton, 0, FModifierKeysState()));
}

void FHoamatUiTest::MouseUp(const FVector2D& At)
{
	MouseMove(At);
	FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState()));
}

FVector2D FHoamatUiTest::CentreOf(const FString& Id)
{
	const TSharedPtr<SHoamatUiItem> Found = Root().Find(Id);
	if (!Found)
	{
		Check(false, TEXT("there is an item ") + Id);
		return FVector2D::ZeroVector;
	}
	const FGeometry& Geometry = Found->GetTickSpaceGeometry();
	return FVector2D(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5f));
}

void FHoamatUiTest::Click(const FString& Id)
{
	Add([this, Id] { Root().FocusItem(Id); });
	Add([this, Id] { MouseDown(CentreOf(Id)); }, 20);
	Add([this] { MouseUp(Cursor); }, 2);
}

// --- things to show

void FHoamatUiTest::MakeVehicles()
{
	// the numbers of Content/Python/vehicles.json; the assets themselves need the meshes
	if (!Vehicles)
	{
		Vehicles.Reset(NewObject<UHoamatVehicleCatalog>(GetTransientPackage()));
		const auto Make = [this](const TCHAR* Id, const TCHAR* Name, float Mass, float MaxRpm, float ShiftUp, float Limit, float FrontShare, TArray<float> Gears, TArray<FVector2D> Torque)
		{
			UHoamatVehicleData* Data = NewObject<UHoamatVehicleData>(GetTransientPackage(), Id);
			Data->DisplayName = FText::AsCultureInvariant(Name);
			Data->Mass = Mass;
			Data->MaxRPM = MaxRpm;
			Data->ShiftUpRPM = ShiftUp;
			Data->SpeedLimitKmh = Limit;
			Data->Axles.SetNum(2);
			Data->Axles[0].DriveShare = FrontShare;
			Data->Axles[1].DriveShare = 1 - FrontShare;
			Data->GearRatios = MoveTemp(Gears);
			Data->TorqueCurve = MoveTemp(Torque);
			Vehicles->Vehicles.Add(Data);
		};
		Make(TEXT("DA_Golf"), TEXT("Volkswagen Golf"), 1255, 6500, 5600, 0, 1, { 3.62f, 1.95f, 1.28f, 0.97f, 0.78f },
			{ { 0, 80 }, { 1000, 145 }, { 2500, 200 }, { 4000, 205 }, { 5500, 165 }, { 6500, 120 } });
		Make(TEXT("DA_Fendt"), TEXT("Fendt 211 Vario"), 3600, 2300, 2100, 40, 0.5f, { 8, 5, 3.2f, 2, 1.25f },
			{ { 0, 250 }, { 900, 430 }, { 1500, 470 }, { 2100, 380 }, { 2300, 200 } });
	}
	Vehicle = 0;
	Ui->CatalogForTest = Vehicles.Get();
	const FHoamatMapPlace* Start = FHoamatMap::Get().FindPlace(TEXT("auer"));
	const FMapPoint At = Start ? Start->At : FMapPoint::ZeroVector;
	Place = FVector(At.X * 100, At.Y * 100, FHoamatMap::Get().HeightAt(At) * 100);
	Ui->DriveForTest = [this](FHoamatDrive& Drive)
	{
		if (Ui->IsTitle())
		{
			return;
		}
		Drive.bPlaying = true;
		Drive.Location = Place;
		Drive.Yaw = 120;
		Drive.Vehicle = bDriving ? Vehicles->Vehicles[Vehicle].Get() : nullptr;
		Drive.Kmh = Vehicle == 0 ? 87 : 23.4f;
		Drive.Gear = Vehicle == 0 ? 4 : 3;
		Drive.Rpm = Vehicle == 0 ? 3650 : 1720;
	};
}

void FHoamatUiTest::MakeSaves()
{
	const FHoamatSaveFormat Format;
	Saves().UseForTest(Folder, Format);
	const auto Make = [&](const TCHAR* Slot, EHoamatSlotKind Kind, const TCHAR* Name, const TCHAR* Where, const TCHAR* Car, double Hours, double Km, float DaysAgo, int32 Number)
	{
		FHoamatSaveData Data;
		Data.Info.Slot = Slot;
		Data.Info.Kind = Kind;
		Data.Info.Game = FGuid(1, 2, 3, Number);
		Data.Info.GameNumber = Number;
		Data.Info.GameName = Number == 2 ? TEXT("Weinlese") : TEXT("");
		Data.Info.Name = Name;
		Data.Info.Place = Where;
		Data.Info.VehicleName = Car;
		Data.Info.PlaytimeSeconds = Hours * 3600;
		Data.Info.DistanceKm = Km;
		Data.Info.Saved = FDateTime(2026, 12, 23, 19, 40) - FTimespan::FromDays(DaysAgo);
		Data.Info.Map = TEXT("/Game/Hoamat/Maps/L_AuerMontan");
		Data.Info.Version = Format.GetVersion();
		Data.Blocks = MakeShared<FJsonObject>();
		TArray<uint8> Bytes;
		if (!Format.Write(Data, Bytes) || !FFileHelper::SaveArrayToFile(Bytes, *Saves().FileOf(Slot)))
		{
			Check(false, FString(TEXT("a save for the test: ")) + Slot);
		}
	};
	Make(TEXT("auto-1"), EHoamatSlotKind::Auto, TEXT(""), TEXT("montan-an-der-weinstrasse"), TEXT("Volkswagen Golf"), 3.2, 184.2, 0, 2);
	Make(TEXT("slot-1"), EHoamatSlotKind::Manual, TEXT("Vor dem Rennen nach Kalditsch"), TEXT("kalditsch"), TEXT("Volkswagen Golf"), 2.9, 171, 3, 2);
	Make(TEXT("quick"), EHoamatSlotKind::Quick, TEXT(""), TEXT("glen"), TEXT("Fendt 211 Vario"), 2.1, 96.4, 2, 1);
	Make(TEXT("slot-2"), EHoamatSlotKind::Manual, TEXT(""), TEXT("auer"), TEXT("Fendt 211 Vario"), 0.4, 12, 6, 1);
	FFileHelper::SaveStringToFile(TEXT("no save at all"), *Saves().FileOf(TEXT("slot-3")));
	Saves().RefreshSlots();
}

void FHoamatUiTest::LookForOverflow(const FString& Where)
{
	const FGeometry& Geometry = Root().GetTickSpaceGeometry();
	Walk(StaticCastSharedRef<SWidget>(Root().AsShared()), Geometry.GetLayoutBoundingRect(), Where);
}

void FHoamatUiTest::Walk(const TSharedRef<SWidget>& Widget, const FSlateRect& Room, const FString& Where)
{
	if (!Widget->GetVisibility().IsVisible())
	{
		return;
	}
	const FSlateRect Own = Widget->GetTickSpaceGeometry().GetLayoutBoundingRect();
	FSlateRect Inner = Room;
	if (Widget->GetType() == TEXT("SScrollBox"))
	{
		// what is outside can be scrolled to; only the width counts
		Inner = FSlateRect(Own.Left, -1e6f, Own.Right, 1e6f);
	}
	if (Widget->GetType() == TEXT("STextBlock"))
	{
		const STextBlock& Block = static_cast<const STextBlock&>(*Widget);
		const FVector2D Has = FVector2D(Widget->GetTickSpaceGeometry().GetLocalSize());
		const FVector2D Wants(Widget->GetDesiredSize());
		// a wrapped text also counts the space at the end of its lines
		const bool bCut = Wants.X > Has.X + (Wants.Y > 1.8 * Block.GetFont().Size ? 12 : 1.5) || Wants.Y > Has.Y + 1.5;
		const bool bOutside = Own.Left < Room.Left - 2 || Own.Right > Room.Right + 2 || Own.Top < Room.Top - 2 || Own.Bottom > Room.Bottom + 2;
		if (!Block.GetText().IsEmpty() && Has.X > 0 && (bCut || bOutside))
		{
			Overflowing.Add(FString::Printf(TEXT("%s: \"%s\" needs %.0f x %.0f, has %.0f x %.0f%s"), *Where, *Block.GetText().ToString().Left(60), Wants.X, Wants.Y, Has.X, Has.Y,
				bOutside ? TEXT(", outside") : TEXT("")));
		}
	}
	FChildren* Children = Widget->GetChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		Walk(Children->GetChildAt(Index), Inner, Where);
	}
}

void FHoamatUiTest::ToGame()
{
	// without the vehicles there is only the interface in this world
	Add([this] { UGameplayStatics::OpenLevel(Ui, TEXT("/Engine/Maps/Entry"), true, TEXT("game=/Script/Engine.GameModeBase")); });
	Add([this]
	{
		Check(!Ui->IsTitle(), TEXT("in the game"));
		Check(Ui->GetScreen() == EHoamatScreen::None, TEXT("only the driving display in the game"));
	}, Warmup);
}

// --- pictures

void FHoamatUiTest::BuildShots()
{
	const auto Show = [this](EHoamatScreen Screen, const FString& Name, TFunction<void()> Before = nullptr)
	{
		Add([this, Screen, Before]
		{
			if (Before)
			{
				Before();
			}
			Root().Open(Screen, Ui->IsTitle());
		});
		Shot(Name);
	};
	const auto Then = [this](const FString& Name, TFunction<void()> Do)
	{
		Add(Do);
		Shot(Name);
	};
	Then(TEXT("01-title"), [this] { Root().SetDusk(1); });
	Then(TEXT("02-quit"), [this] { Press(EKeys::Escape); });
	Add([this] { Press(EKeys::Escape); });
	Show(EHoamatScreen::Load, TEXT("03-load"));
	Then(TEXT("04-load-broken"), [this] { Root().FocusItem(TEXT("slot.slot-3")); });
	Show(EHoamatScreen::NewGame, TEXT("05-new"));
	Show(EHoamatScreen::Credits, TEXT("06-credits"));
	Show(EHoamatScreen::Help, TEXT("07-help"));
	Add([this] { Root().ShowPhase(EHoamatLoadPhase::Streaming); });
	// so that the light is in the middle of the line
	WaitFor(TEXT("the light runs"), [this] { return FPlatformTime::Seconds() - Root().GetLoading()->Started > 1.5; });
	Add([this]
	{
		if (!ShotFolder.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(ShotFolder / Prefix + TEXT("08-loading.png"), true, false);
		}
	});
	Add([] {}, 6);
	Then(TEXT("09-title-creator"), [this]
	{
		Ui->CreatorForTest = TEXT("/Engine/Maps/Entry");
		Root().Open(EHoamatScreen::Title, true);
	});
	Add([this] { Ui->CreatorForTest.Reset(); });
	ToGame();
	Then(TEXT("10-hud"), [this]
	{
		Ui->ShowMessage(HoamatUi::T(TEXT("msg.welcome"), FHoamatMap::Get().PlaceName(TEXT("auer"))), HoamatUi::T(TEXT("msg.welcome_text.auer")));
		Root().ShowSaving(true, true);
	});
	Then(TEXT("11-hud-police"), [this]
	{
		Root().ShowSaving(false, false);
		Vehicle = 1;
		UHoamatStandingSubsystem::Get(Ui)->SetAttention(3);
		Ui->Hud.Money = 1240;
		Ui->Hud.Health = 0.5f;
		Ui->Hud.DamageFront = 0.7f;
		Ui->Hud.DamageLeft = 0.3f;
		Ui->Hud.DamageEngine = 0.6f;
	});
	Then(TEXT("12-hud-hidden"), [this]
	{
		Vehicle = 0;
		UHoamatStandingSubsystem::Get(Ui)->SetAttention(5);
		UHoamatStandingSubsystem::Get(Ui)->SetSeen(Place, 9);
		Ui->Hud.Money = 1020;
		Ui->Hud.Health = 0.2f;
		Ui->Hud.bBurning = true;
	});
	Then(TEXT("13-hud-foot"), [this]
	{
		bDriving = false;
		Ui->Hud.Item = TEXT("crate");
		Ui->Hud.ItemCount = 3;
	});
	Then(TEXT("14-hud-reduced"), [this]
	{
		bDriving = true;
		Ui->Hud = FHoamatHudState();
		UHoamatStandingSubsystem::Get(Ui)->SetAttention(0);
		Settings().SetValue(TEXT("hud"), TEXT("reduced"));
	});
	Add([this] { Settings().SetValue(TEXT("hud"), TEXT("full")); });
	Then(TEXT("15-hud-target"), [this]
	{
		// a second job behind the first, ahead and to the right
		const FVector2D At(Place);
		Ui->SetTarget(TEXT("other"), INVTEXT("Milch für die Alm"), FText(), { At + FVector2D(-30000, 20000) });
		Ui->SetTarget(TEXT("job"), INVTEXT("Äpfel für den Törggele-Abend"), INVTEXT("Bring die sechs Kisten zum Hof oberhalb der Kirche, ohne eine zu verlieren"),
			{ At + FVector2D(-90000, 90000), At + FVector2D(-2000, 25000) });
	});
	Show(EHoamatScreen::Map, TEXT("16-map-target"));
	Add([this] { Ui->ClearTarget(NAME_None); Root().CloseAll(); });
	Show(EHoamatScreen::Pause, TEXT("20-pause"));
	Show(EHoamatScreen::Map, TEXT("21-map"));
	Then(TEXT("22-map-route"), [this] { Root().FocusItem(TEXT("place.montan-an-der-weinstrasse")); Press(EKeys::Enter); });
	Show(EHoamatScreen::Garage, TEXT("23-garage"));
	const TCHAR* Notes[] = { TEXT("tasks"), TEXT("messages"), TEXT("places"), TEXT("numbers") };
	Add([this] { Root().Open(EHoamatScreen::Notebook); });
	Then(TEXT("28-note-jobs"), [this]
	{
		FHoamatUiTask Apples, Milk, Old, Lost;
		Apples.Id = TEXT("apples");
		Apples.Title = INVTEXT("Test: Äpfel für den Törggele-Abend");
		Apples.Person = INVTEXT("Test Person");
		Apples.Place = INVTEXT("Test Hof");
		Apples.Step = INVTEXT("Bring die sechs Kisten zum Hof oberhalb der Kirche, ohne eine zu verlieren");
		Apples.Done = 2;
		Apples.Needed = 6;
		Apples.SecondsLeft = 754;
		Apples.Euros = 45;
		Apples.bTracked = true;
		Milk.Id = TEXT("milk");
		Milk.Title = INVTEXT("Test: Milch");
		Milk.Person = INVTEXT("Test Person");
		Milk.Step = INVTEXT("Hol die Kannen");
		Milk.SecondsLeft = 41;
		Milk.Euros = 12.5;
		Old.Title = INVTEXT("Test: Zaun flicken");
		Old.Person = INVTEXT("Test Person");
		Old.Euros = 30;
		Old.When = FDateTime(2026, 6, 14, 23, 30);
		Lost = Old;
		Lost.Title = INVTEXT("Test: Eier ausliefern");
		Lost.bFailed = true;
		Lost.Euros = 0;
		Ui->SetTasks({ Apples, Milk }, { Old, Lost });
		Root().SelectTab(0);
	});
	Add([this] { Ui->SetTasks({}, {}); });
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Then(FString::Printf(TEXT("%d-note-%s"), 24 + Index, Notes[Index]), [this, Index] { Root().SelectTab(Index); });
	}
	Add([this] { Root().Open(EHoamatScreen::Settings); });
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Then(FString::Printf(TEXT("%d-settings-%d"), 30 + Index, Index), [this, Index] { Root().SelectTab(Index); });
	}
	Then(TEXT("36-settings-brightness"), [this] { Root().SelectTab(0); Root().FocusItem(TEXT("set.brightness")); });
	Add([this] { Root().SelectTab(2); }, 20);
	Then(TEXT("37-settings-keys"), [this] { Root().FocusItem(TEXT("bind.photo.key1")); });
	Then(TEXT("38-settings-listen"), [this] { Root().FocusItem(TEXT("bind.throttle.key1")); Press(EKeys::Enter); });
	Then(TEXT("39-settings-used"), [this] { Press(EKeys::S); });
	Add([this] { Press(EKeys::Escape); });
	Show(EHoamatScreen::Save, TEXT("40-save"));
	Show(EHoamatScreen::Photo, TEXT("41-photo"));
	const auto Fits = [this](const TCHAR* Where)
	{
		// on a large scale the rows are scrolled to, one after the other
		const TSharedRef<TArray<FString>> Rows = MakeShared<TArray<FString>>();
		const TSharedRef<TArray<FString>> Cut = MakeShared<TArray<FString>>();
		const TSharedRef<FIntPoint> At = MakeShared<FIntPoint>(0, 0);
		Add([this, Rows, Where]
		{
			*Rows = Root().ItemIds().FilterByPredicate([](const FString& Id) { return Id.StartsWith(TEXT("key.")); });
			if (Settings().GetNumber(TEXT("ui_scale")) < 1.4f)
			{
				const TArray<FString> Hidden = Root().CutItems();
				Check(Rows->Num() > 5 && Hidden.IsEmpty(), Prefix + Where + TEXT(": all rows are in the picture ") + FString::Join(Hidden, TEXT(" ")));
				Rows->Reset();
			}
		});
		WaitFor(TEXT("looked at the rows of the help"), [this, Rows, Cut, At, Where]
		{
			if (At->X >= Rows->Num())
			{
				if (Rows->Num())
				{
					Check(Cut->IsEmpty(), FString::Printf(TEXT("%s%s: all %d rows can be scrolled to %s"), *Prefix, Where, Rows->Num(), *FString::Join(*Cut, TEXT(" "))));
				}
				return true;
			}
			const FString Id = (*Rows)[At->X];
			if (At->Y == 0)
			{
				Root().FocusItem(Id);
			}
			if (++At->Y > 6)
			{
				if (Root().FocusedId() != Id || Root().CutItems().Contains(Id))
				{
					Cut->Add(Id);
				}
				*At = FIntPoint(At->X + 1, 0);
			}
			return false;
		});
	};
	Show(EHoamatScreen::Help, TEXT("42-help-game"));
	Fits(TEXT("help"));
	Then(TEXT("45-help-foot"), [this] { Root().FocusItem(TEXT("help.walk")); Press(EKeys::Enter); });
	Fits(TEXT("help on foot"));
	Then(TEXT("46-help-foot-pad"), [this] { Root().FocusItem(TEXT("help.switch")); Press(EKeys::Enter); });
	Add([this] { Press(EKeys::Enter); });
	const auto Bill = [this](bool bHospital)
	{
		FHoamatBill Out;
		Out.bHospital = bHospital;
		Out.MoneyLeft = 312.5;
		Out.Lines = { { TEXT("end.fine"), 0, 450 }, { TEXT("end.towing"), 0, 180 }, { TEXT("end.treatment"), 0, 95.5 } };
		Out.Taken = { TEXT("post"), TEXT("bell") };
		Ui->ShowEnd(Out);
	};
	Then(TEXT("43-talk"), [this]
	{
		Ui->ShowTalk(INVTEXT("Rosa, Marktfrau"), INVTEXT("Griaß di. Die Äpfel sind von heute früh, die Birnen von gestern. Und die Kiste da drüben zahlst du mir noch."),
			{ INVTEXT("Ein Kilo Äpfel, bitte."), INVTEXT("Welche Kiste?"), INVTEXT("Das war nicht ich, das war der Traktor. Der Traktor fährt manchmal einfach los, und dann stehe ich da und kann nichts dafür.") });
	});
	Then(TEXT("44-subtitle"), [this]
	{
		Ui->CloseTalk();
		Ui->ShowSubtitle(INVTEXT("Rosa"), INVTEXT("Halt! Meine Kisten! Der fährt mir den halben Stand um und grüßt nicht einmal!"), 30);
		Ui->SetPrompt(TEXT("handbrake"), HoamatUi::T(TEXT("hud.enter")));
	});
	Then(TEXT("50-busted"), [Bill] { Bill(false); });
	Then(TEXT("51-hospital"), [Bill] { Bill(true); });
	Add([this] { Root().CloseAll(); Ui->ShowBlack(UHoamatUiSubsystem::TimeLine(180, FDateTime(2026, 6, 14, 15, 5))); });
	WaitFor(TEXT("the picture is black"), [this] { return Ui->IsFullyBlack(); });
	Then(TEXT("52-black"), [] {});
	Add([this] { Root().DropBlack(); });
}

// --- the real world

void FHoamatUiTest::CheckVolumes(const FString& Where)
{
	struct FSlider { const TCHAR* Id; float FHoamatSoundSettings::* Group; };
	static const FSlider Sliders[] = {
		{ TEXT("volume_vehicles"), &FHoamatSoundSettings::Engine }, { TEXT("volume_ambience"), &FHoamatSoundSettings::World },
		{ TEXT("volume_voice"), &FHoamatSoundSettings::Speech }, { TEXT("volume_music"), &FHoamatSoundSettings::Music } };
	Add([this] { Root().Open(EHoamatScreen::Settings); });
	Add([this] { Root().SelectTab(1); }, 20);
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Sliders); ++Index)
	{
		Add([this, Index]
		{
			// each one to another value, so that no two can be mixed up
			Root().FocusItem(FString(TEXT("set.")) + Sliders[Index].Id);
			for (int32 Time = 0; Time <= Index; ++Time)
			{
				Press(EKeys::Left);
			}
		}, 8);
	}
	Add([this, Where]
	{
		const UWorld* World = Ui->GetWorld();
		const UHoamatSoundSubsystem* Sound = World ? World->GetSubsystem<UHoamatSoundSubsystem>() : nullptr;
		Check(Sound != nullptr, Where + TEXT(": the sound module runs"));
		for (const FSlider& Slider : Sliders)
		{
			const float Want = Settings().GetNumber(Slider.Id);
			const float Is = Sound ? Sound->GetSettings().*Slider.Group : -1;
			Check(Sound && !Settings().IsDefault(Slider.Id) && FMath::IsNearlyEqual(Want, Is, 0.001f), FString::Printf(TEXT("%s: %s is %.2f, the sound has %.2f"), *Where, Slider.Id, Want, Is));
		}
		Check(Sound && Sound->GetSettings().Master == 1, Where + TEXT(": the whole volume is applied only once"));
	}, 8);
}

void FHoamatUiTest::BuildPlay()
{
	const auto InWorld = [this] { return Ui->GetScreen() == EHoamatScreen::None && Ui->GetDrive().Vehicle; };
	const auto Then = [this](const FString& Name, TFunction<void()> Do)
	{
		Add(Do);
		Shot(Name);
	};
	CheckVolumes(TEXT("title"));
	Add([this]
	{
		for (const TCHAR* Id : { TEXT("volume_vehicles"), TEXT("volume_ambience"), TEXT("volume_voice"), TEXT("volume_music") })
		{
			Settings().Reset(Id);
		}
		Root().Open(EHoamatScreen::Title, true);
	});
	Click(TEXT("title.new"));
	Click(TEXT("new.go"));
	WaitFor(TEXT("a new game starts"), InWorld);
	Add([this]
	{
		const FHoamatLoading* Loading = Root().GetLoading();
		const int32 Drawn = Loading ? Loading->DrawnAlone.load() : 0;
		Check(Drawn > 5, FString::Printf(TEXT("the loading screen moves while the map opens: %d pictures"), Drawn));
	});
	Add([] {}, 200);
	Add([this]
	{
		// one welcome, and nothing from before
		const FText Welcome = HoamatUi::T(TEXT("msg.welcome"), FHoamatMap::Get().PlaceName(TEXT("auer")));
		int32 Count = 0;
		for (const FHoamatMessage& Message : Ui->GetMessages())
		{
			Count += Message.Title.EqualTo(Welcome) ? 1 : 0;
		}
		Check(Count == 1 && Ui->GetMessages()[0].Title.EqualTo(Welcome), FString::Printf(TEXT("one welcome at the start, and nothing before it: %d"), Count));
	});
	Then(TEXT("60-play"), [this]
	{
		Place = Ui->GetDrive().Location;
		Hold(EKeys::W, true);
	});
	WaitFor(TEXT("the car drives with W"), [this] { return Ui->GetDrive().Kmh > 25; });
	Then(TEXT("61-play-drive"), [this] { Check(Ui->GetDrive().Rpm > 500, FString::Printf(TEXT("engine speed %.0f"), Ui->GetDrive().Rpm)); });
	Add([this] { Hold(EKeys::W, false); });
	Then(TEXT("62-play-pause"), [this] { Press(EKeys::Escape); });
	CheckVolumes(TEXT("game"));
	Then(TEXT("63-play-map"), [this] { Root().Open(EHoamatScreen::Map); });
	Then(TEXT("64-play-garage"), [this] { Root().Open(EHoamatScreen::Garage); });
	Then(TEXT("65-play-photo"), [this] { Root().CloseAll(); Root().Open(EHoamatScreen::Photo); });
	Add([this] { Root().CloseAll(); });
	Add([this] { Press(EKeys::F5); });
	WaitFor(TEXT("F5 saves"), [this] { return Saves().GetSlots().Num() > 0; });
	Then(TEXT("66-play-load"), [this] { Place = Ui->GetDrive().Location; Root().Open(EHoamatScreen::Load); });
	Add([this] { Press(EKeys::Enter); }, 20);
	Shot(TEXT("67-play-sure"));
	// the question has the harmless answer first
	Add([this] { Press(EKeys::Left); });
	Add([this] { Press(EKeys::Enter); });
	Shot(TEXT("68-play-loading"));
	// in the same map it takes only a moment; the list of saves closes at its end
	WaitFor(TEXT("the save loads"), InWorld);
	Add([this]
	{
		const double Away = FVector::Dist2D(Place, Ui->GetDrive().Location) / 100;
		Check(Away < 30, FString::Printf(TEXT("the car stands where it was saved, %.1f m away"), Away));
	}, 60);
	Shot(TEXT("69-play-again"));
	WaitFor(TEXT("the car stands safely"), [this] { return Saves().IsSafe(); });
	Add([this]
	{
		Ui->SaveBeforeLeaving();
		Saves().RefreshSlots();
	});
	WaitFor(TEXT("leaving saves automatically"), [this]
	{
		return Saves().GetSlots().ContainsByPredicate([](const FHoamatSlotInfo& Info) { return Info.Kind == EHoamatSlotKind::Auto && Info.CanLoad() && Info.GameNumber == 1; });
	});
	Add([this] { Ui->ToTitle(); });
	WaitFor(TEXT("back to the title"), [this] { return Ui->GetScreen() == EHoamatScreen::Title; });
}

// --- checks

void FHoamatUiTest::Reach(const FString& Where, TSharedRef<TSet<FString>> Seen, TSharedRef<TArray<FString>> Open)
{
	// all in one frame: moving the focus needs no drawing
	while (Open->Num())
	{
		const FString From = Open->Pop();
		for (const FKey& Key : { EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right })
		{
			const TSharedPtr<SHoamatUiItem> Item = Root().Find(From);
			if (!Item)
			{
				continue;
			}
			const EUINavigation Way = Key == EKeys::Up ? EUINavigation::Up : Key == EKeys::Down ? EUINavigation::Down : Key == EKeys::Left ? EUINavigation::Left : EUINavigation::Right;
			const TSharedPtr<SWidget> To = Root().Neighbour(Item->GetNav(), Way);
			if (To)
			{
				const FString Id = StaticCastSharedPtr<SHoamatUiItem>(To)->GetId();
				if (!Seen->Contains(Id))
				{
					Seen->Add(Id);
					Open->Add(Id);
				}
			}
		}
	}
	TArray<FString> Missing;
	for (const FString& Id : Root().ItemIds())
	{
		if (!Seen->Contains(Id))
		{
			Missing.Add(Id);
		}
	}
	Check(Missing.IsEmpty(), Where + TEXT(": all items can be reached") + (Missing.IsEmpty() ? FString::Printf(TEXT(" (%d)"), Seen->Num()) : TEXT(", but not ") + FString::Join(Missing, TEXT(", "))));
}

void FHoamatUiTest::CheckReach(const FString& Where)
{
	Add([this, Where]
	{
		const TSharedRef<TSet<FString>> Seen = MakeShared<TSet<FString>>();
		const TSharedRef<TArray<FString>> Open = MakeShared<TArray<FString>>();
		const FString First = Root().FocusedId();
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetUserFocusedWidget(0);
		if (Root().ItemIds().Num())
		{
			Check(!First.IsEmpty() && Focused == Root().Find(First), Where + TEXT(": the focus is on ") + First);
			Seen->Add(First);
			Open->Add(First);
		}
		Reach(Where, Seen, Open);
		LookForOverflow(Where);
	}, 12);
}

void FHoamatUiTest::BuildTest()
{
	const auto Expect = [this](EHoamatScreen Screen, const FString& What)
	{
		Add([this, Screen, What]
		{
			const bool bThere = Ui->GetScreen() == Screen;
			Check(bThere, What + (bThere ? FString() : TEXT(", but it is ") + StaticEnum<EHoamatScreen>()->GetNameStringByValue(int64(Ui->GetScreen()))));
		}, 8);
	};
	const auto Tap = [this](const FKey& Key) { Add([this, Key] { Press(Key); }, 8); };

	// --- title, with the keyboard
	Add([this]
	{
		Check(Ui->GetScreen() == EHoamatScreen::Title, TEXT("the game starts with the title"));
		Check(Root().FocusedId() == TEXT("title.continue"), TEXT("continue has the focus, not ") + Root().FocusedId());
	});
	CheckReach(TEXT("title"));
	Tap(EKeys::Down);
	Add([this] { Check(Root().FocusedId() == TEXT("title.new"), TEXT("arrow down moves the focus")); });
	Tap(EKeys::Enter);
	Expect(EHoamatScreen::NewGame, TEXT("Enter opens the new game"));
	CheckReach(TEXT("new game"));
	Add([this] { Root().FocusItem(TEXT("new.name")); });
	Tap(EKeys::Enter);
	Add([this]
	{
		for (const TCHAR Letter : FString(TEXT("Nele")))
		{
			FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false));
		}
	}, 8);
	Tap(EKeys::Enter);
	Add([this]
	{
		Check(Root().GetNewName() == TEXT("Nele"), TEXT("the new game can have a name: ") + Root().GetNewName());
		Check(Ui->GetScreen() == EHoamatScreen::NewGame && Root().FocusedId() == TEXT("new.name"), TEXT("Enter ends typing and stays"));
	});
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::Title, TEXT("Escape goes back"));
	Add([this] { Check(Root().FocusedId() == TEXT("title.new"), TEXT("the focus is where it was")); });
	Tap(EKeys::Escape);
	Add([this]
	{
		Check(Root().HasQuestion(), TEXT("Escape on the title asks before quitting"));
		Check(Root().FocusedId() == TEXT("ask.1"), TEXT("the harmless answer has the focus"));
	});
	Tap(EKeys::Escape);
	Add([this] { Check(!Root().HasQuestion() && Root().FocusedId() == TEXT("title.new"), TEXT("Escape closes the question")); });

	// --- the character creator, with an empty map in its place
	Add([this]
	{
		Ui->CreatorForTest = TEXT("/Game/Hoamat/Nowhere/L_Missing");
		Root().Open(EHoamatScreen::Title, true);
	});
	Add([this]
	{
		Check(!Root().ItemIds().Contains(TEXT("title.creator")), TEXT("no character creator without its level"));
		Ui->CreatorForTest = TEXT("/Engine/Maps/Entry");
		Root().Open(EHoamatScreen::Title, true);
	}, 8);
	Click(TEXT("title.creator"));
	Add([this]
	{
		Check(Ui->IsCreator() && !Ui->IsTitle(), TEXT("the menu opens the character creator"));
		Press(EKeys::Escape);
	}, Warmup);
	Add([this]
	{
		Check(Ui->GetScreen() == EHoamatScreen::None && Root().GetVisibility() == EVisibility::Collapsed, TEXT("the creator keeps its keys and its picture"));
		Ui->ToTitle();
	}, 8);
	Add([this]
	{
		Check(Ui->GetScreen() == EHoamatScreen::Title && Root().GetVisibility() == EVisibility::Visible, TEXT("the title comes back after the creator"));
		Ui->CreatorForTest.Reset();
		Root().Open(EHoamatScreen::Title, true);
	}, Warmup);

	// --- saved games
	Click(TEXT("title.load"));
	Expect(EHoamatScreen::Load, TEXT("a click opens the saved games"));
	Add([this] { Check(Root().ItemIds().Num() == 5, FString::Printf(TEXT("five saves in the list: %d"), Root().ItemIds().Num())); });
	Add([this]
	{
		// by date alone the quick save of the other game would come second
		const TArray<FString> Want = { TEXT("slot.auto-1"), TEXT("slot.slot-1"), TEXT("slot.quick"), TEXT("slot.slot-2"), TEXT("slot.slot-3") };
		Check(Root().ItemIds() == Want, TEXT("the saves are grouped by game: ") + FString::Join(Root().ItemIds(), TEXT(" ")));
	});
	CheckReach(TEXT("load"));
	Add([this] { Root().FocusItem(TEXT("slot.slot-3")); });
	Tap(EKeys::Enter);
	Expect(EHoamatScreen::Load, TEXT("a damaged save cannot be loaded"));
	Tap(EKeys::Delete);
	Add([this]
	{
		Check(Root().HasQuestion(), TEXT("deleting asks first"));
		Root().FocusItem(TEXT("ask.0"));
		Press(EKeys::Enter);
	}, 8);
	Add([this]
	{
		FHoamatSlotInfo Info;
		Check(!Saves().FindSlot(TEXT("slot-3"), Info) && Root().ItemIds().Num() == 4, TEXT("the save is deleted"));
	}, 60);
	Tap(EKeys::Escape);

	// --- settings, with the gamepad
	Add([this] { Root().FocusItem(TEXT("title.settings")); });
	Tap(EKeys::Gamepad_FaceButton_Bottom);
	Expect(EHoamatScreen::Settings, TEXT("button A opens the settings"));
	Add([this] { Check(Root().UsesPad(), TEXT("the hints show the gamepad")); });
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Add([this, Index] { Check(Root().GetTab() == Index, FString::Printf(TEXT("settings page %d"), Index)); }, 8);
		CheckReach(FString::Printf(TEXT("settings page %d"), Index));
		Tap(EKeys::Gamepad_RightShoulder);
	}
	Add([this] { Check(Root().GetTab() == 0, TEXT("after the last page comes the first")); });
	const TSharedRef<FString> Was = MakeShared<FString>();
	Add([this, Was]
	{
		*Was = Settings().GetValue(TEXT("motion_blur"));
		Root().FocusItem(TEXT("set.motion_blur"));
	}, 8);
	Tap(EKeys::Gamepad_DPad_Right);
	Add([this, Was]
	{
		Check(Settings().GetValue(TEXT("motion_blur")) != *Was, TEXT("right on the pad changes a setting"));
		Check(Root().FocusedId() == TEXT("set.motion_blur"), TEXT("and keeps the focus"));
	});
	Add([this] { Root().SelectTab(1); });
	Add([this, Was]
	{
		*Was = Settings().GetValue(TEXT("volume_music"));
		Root().FocusItem(TEXT("set.volume_music"));
	}, 8);
	Tap(EKeys::Gamepad_DPad_Left);
	Add([this, Was]
	{
		Check(FCString::Atof(*Settings().GetValue(TEXT("volume_music"))) < FCString::Atof(**Was), TEXT("left lowers a slider"));
		Press(EKeys::Gamepad_FaceButton_Left);
	});
	Add([this]
	{
		Check(Root().HasQuestion(), TEXT("resetting asks first"));
		Root().FocusItem(TEXT("ask.0"));
		Press(EKeys::Gamepad_FaceButton_Bottom);
	}, 8);
	Add([this] { Check(Settings().IsDefault(TEXT("volume_music")), TEXT("the page is reset")); }, 8);

	// --- keys
	Add([this]
	{
		Root().SelectTab(2);
		Root().FocusItem(TEXT("bind.camera.key1"));
	}, 8);
	Tap(EKeys::Enter);
	Add([this] { Check(Root().IsListening(), TEXT("waits for a key")); });
	Tap(EKeys::J);
	Add([this] { Check(!Root().HasQuestion() && Settings().GetKey(TEXT("camera.key1")) == EKeys::J, TEXT("a free key is taken at once")); });
	Add([this] { Root().FocusItem(TEXT("bind.camera.key1")); }, 8);
	Tap(EKeys::Enter);
	Tap(EKeys::Gamepad_FaceButton_Top);
	Add([this] { Check(Root().IsListening() && Settings().GetKey(TEXT("camera.key1")) == EKeys::J, TEXT("a gamepad button is refused for a key")); });
	Tap(EKeys::W);
	Add([this]
	{
		Check(Root().HasQuestion() && !Root().IsListening(), TEXT("a used key asks first"));
		Check(Settings().GetKey(TEXT("camera.key1")) == EKeys::J, TEXT("and is not taken yet"));
		Press(EKeys::Escape);
	});
	Add([this]
	{
		Check(!Root().HasQuestion() && Settings().GetKey(TEXT("throttle.key1")) == EKeys::W, TEXT("cancelling leaves both keys"));
		Root().FocusItem(TEXT("bind.camera.key1"));
	}, 8);
	Tap(EKeys::Enter);
	Tap(EKeys::Escape);
	Add([this] { Check(!Root().IsListening() && Ui->GetScreen() == EHoamatScreen::Settings, TEXT("Escape stops waiting and stays in the settings")); });

	// --- languages: everything has to fit
	for (const TCHAR* Size : { TEXT("1.5"), TEXT("1") })
	{
		Add([this, Size] { Settings().SetValue(TEXT("ui_scale"), Size); }, 20);
		for (const TCHAR* Language : { TEXT("it"), TEXT("en"), TEXT("de") })
		{
			Add([this, Language] { Settings().SetValue(TEXT("language"), Language); });
			for (int32 Index = 0; Index < 6; ++Index)
			{
				Add([this, Index] { Root().SelectTab(Index); }, 12);
				Add([this, Index, Language, Size] { LookForOverflow(FString::Printf(TEXT("%s settings %d, size %s"), Language, Index, Size)); }, 12);
			}
			Add([this, Language] { Check(HoamatUi::Language() == Language, FString(TEXT("language ")) + Language); });
		}
	}
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::Title, TEXT("back on the title"));
	Add([this] { Root().Open(EHoamatScreen::Credits); });
	CheckReach(TEXT("credits"));
	Add([this] { Check(Root().ItemIds().Num() >= 5, TEXT("the credits have all sources")); });
	Tap(EKeys::Escape);

	// --- in the game
	ToGame();
	Add([this] { LookForOverflow(TEXT("hud")); });
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::Pause, TEXT("Escape pauses"));
	Add([this] { Check(UGameplayStatics::IsGamePaused(Ui), TEXT("the game stands still")); });
	CheckReach(TEXT("pause"));
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::None, TEXT("Escape goes on"));
	Add([this] { Check(!UGameplayStatics::IsGamePaused(Ui), TEXT("the game goes on")); });
	Tap(EKeys::Gamepad_Special_Right);
	Expect(EHoamatScreen::Pause, TEXT("the menu button pauses"));
	Tap(EKeys::Gamepad_FaceButton_Right);
	Expect(EHoamatScreen::None, TEXT("button B goes on"));
	const TPair<FKey, EHoamatScreen> Doors[] = { { EKeys::M, EHoamatScreen::Map }, { EKeys::N, EHoamatScreen::Notebook }, { EKeys::F1, EHoamatScreen::Help }, { EKeys::P, EHoamatScreen::Photo },
		{ EKeys::Gamepad_Special_Left, EHoamatScreen::Map }, { EKeys::Gamepad_DPad_Left, EHoamatScreen::Notebook }, { EKeys::Gamepad_DPad_Down, EHoamatScreen::Help },
		{ EKeys::Gamepad_DPad_Right, EHoamatScreen::Photo } };
	for (const TPair<FKey, EHoamatScreen>& Door : Doors)
	{
		const FString Name = StaticEnum<EHoamatScreen>()->GetNameStringByValue(int64(Door.Value));
		Tap(Door.Key);
		Expect(Door.Value, Door.Key.ToString() + TEXT(" opens ") + Name);
		CheckReach(Name);
		Tap(Door.Key.IsGamepadKey() ? EKeys::Gamepad_FaceButton_Right : EKeys::Escape);
		Expect(EHoamatScreen::None, TEXT("back from ") + Name);
	}

	// --- on foot
	Add([this] { bDriving = false; }, 8);
	Tap(EKeys::Gamepad_DPad_Down);
	Expect(EHoamatScreen::None, TEXT("on foot the D-pad down strolls and opens nothing"));
	Tap(EKeys::Gamepad_DPad_Left);
	Expect(EHoamatScreen::Notebook, TEXT("a free button still opens its screen on foot"));
	Tap(EKeys::Gamepad_FaceButton_Right);
	Tap(EKeys::F1);
	Expect(EHoamatScreen::Help, TEXT("F1 opens the help on foot"));
	Add([this] { Check(Root().FocusedId() == TEXT("help.switch"), TEXT("the help begins on its button: ") + Root().FocusedId()); }, 8);
	CheckReach(TEXT("help on foot"));
	Add([this] { Settings().SetValue(TEXT("ui_scale"), TEXT("1.5")); }, 20);
	Add([this] { Root().FocusItem(TEXT("key.shove")); }, 30);
	Add([this] { Check(Root().Find(TEXT("key.shove")).IsValid() && !Root().CutItems().Contains(TEXT("key.shove")), TEXT("the help scrolls to its last row at the largest text")); });
	Add([this] { Settings().SetValue(TEXT("ui_scale"), TEXT("1")); }, 20);

	// --- jobs in the notebook
	Add([this]
	{
		FHoamatUiTask A, B, Old;
		A.Id = TEXT("a");
		A.Title = INVTEXT("A");
		A.bTracked = true;
		B.Id = TEXT("b");
		B.Title = INVTEXT("B");
		Old.Title = INVTEXT("Old");
		Ui->SetTasks({ A, B }, { Old });
		Root().Open(EHoamatScreen::Notebook);
		Root().SelectTab(0);
	});
	CheckReach(TEXT("jobs in the notebook"));
	Add([this]
	{
		Check(Root().Find(TEXT("task.a")).IsValid() && Root().Find(TEXT("task.b")).IsValid() && Root().Find(TEXT("finished.0")).IsValid(), TEXT("the notebook lists open and finished jobs"));
		Listener.Reset(NewObject<UHoamatUiTestListener>());
		Ui->OnTaskPicked.AddDynamic(Listener.Get(), &UHoamatUiTestListener::OnTask);
		Root().FocusItem(TEXT("task.b"));
	});
	Tap(EKeys::Enter);
	Add([this]
	{
		Check(Listener->Task == TEXT("b"), TEXT("Enter picks a job: ") + Listener->Task.ToString());
		Ui->OnTaskPicked.RemoveAll(Listener.Get());
		Ui->SetTasks({}, {});
	});
	Add([this] { Check(!Root().Find(TEXT("task.a")).IsValid(), TEXT("the page follows when the jobs change")); });
	Tap(EKeys::Escape);
	Add([this] { Root().Open(EHoamatScreen::Help); });
	Tap(EKeys::Escape);
	Add([this] { bDriving = true; }, 8);

	// --- map
	Tap(EKeys::Gamepad_Special_Left);
	const TSharedRef<FHoamatMapView> Before = MakeShared<FHoamatMapView>();
	Add([this, Before]
	{
		*Before = Root().GetMapView();
		Analog(EKeys::Gamepad_LeftX, 1);
	}, 12);
	Add([this] { Analog(EKeys::Gamepad_LeftX, 0); }, 20);
	Add([this, Before]
	{
		Check(Root().GetMapView().Centre.X > Before->Centre.X + 50, TEXT("the left stick moves the map"));
		Analog(EKeys::Gamepad_RightTriggerAxis, 1);
	});
	Add([this] { Analog(EKeys::Gamepad_RightTriggerAxis, 0); }, 20);
	Add([this, Before]
	{
		Check(Root().GetMapView().MetresPerUnit < Before->MetresPerUnit * 0.95, TEXT("the trigger zooms"));
		Root().FocusItem(TEXT("place.montan-an-der-weinstrasse"));
		Press(EKeys::Gamepad_FaceButton_Bottom);
	});
	Add([this] { Check(Root().Find(TEXT("map.route")).IsValid(), TEXT("there is a way to Montan")); });
	Tap(EKeys::Gamepad_DPad_Right);
	Add([this] { Check(Root().FocusedId() == TEXT("map.route"), TEXT("right goes from the list to the route")); });
	Tap(EKeys::Gamepad_FaceButton_Bottom);
	Add([this] { Check(Root().GetRoute().IsSet() && Root().GetRoute()->Length > 1500, FString::Printf(TEXT("the route is set: %.0f m"), Root().GetRoute() ? Root().GetRoute()->Length : 0)); });
	Tap(EKeys::Gamepad_FaceButton_Right);
	Add([this]
	{
		const FMapPoint Goal = Root().GetRoute() ? Root().GetRoute()->Goal : FMapPoint::ZeroVector;
		Place = FVector(Goal.X * 100, Goal.Y * 100, 0);
	});
	WaitFor(TEXT("the route ends at its goal"), [this] { return !Root().GetRoute().IsSet(); });
	Add([this] { Check(!Root().GetMapView().Marker.IsSet(), TEXT("the place on the map is forgotten there")); });

	// --- where to go
	Add([this]
	{
		const FVector2D At(Place);
		const FVector2D Ahead(FRotator(0, Ui->GetDrive().Yaw, 0).Vector());
		const FVector2D Right(-Ahead.Y, Ahead.X);
		const auto Turn = [this] { return Root().TargetTurn().Get(-999); };
		Ui->SetTarget(TEXT("a"), INVTEXT("A"), INVTEXT("Go"), { At + Ahead * 90000, At + Right * 5000 });
		Check(FMath::IsNearlyEqual(Turn(), 90, 0.5f), FString::Printf(TEXT("the arrow points right, to the nearest place: %.1f"), Turn()));
		Ui->SetTarget(TEXT("b"), INVTEXT("B"), FText(), { At - Right * 5000 });
		Check(FMath::IsNearlyEqual(Turn(), -90, 0.5f), FString::Printf(TEXT("the target set last is shown, on the left: %.1f"), Turn()));
		Check(Root().GetMapView().Targets.Num() == 3, TEXT("the map shows all places of both targets"));
		Ui->SetTarget(TEXT("a"), INVTEXT("A"), INVTEXT("Go on"), { At + Ahead * 5000 });
		Check(Ui->GetTargets().Num() == 2 && FMath::IsNearlyEqual(Turn(), 0, 0.5f), FString::Printf(TEXT("the same target again replaces the old one, ahead: %.1f"), Turn()));
		Ui->ClearTarget(TEXT("a"));
		Check(Ui->GetTargets().Num() == 1 && Ui->GetTargets()[0].Id == TEXT("b"), TEXT("one target is taken away"));
		Ui->SetTarget(TEXT("c"), INVTEXT("C"), INVTEXT("Wait"), {});
		Check(!Root().TargetTurn().IsSet(), TEXT("a target without a place has no arrow"));
		Ui->ClearTarget(NAME_None);
		Check(Ui->GetTargets().IsEmpty() && Root().GetMapView().Targets.IsEmpty(), TEXT("all targets are taken away"));
	});

	// --- the grade in the display
	const TSharedRef<FVector> Street = MakeShared<FVector>();
	Add([this, Street] { *Street = Place; Place += FVector(100000, 0, 0); });
	const auto Drive = [this](const FVector& Step)
	{
		for (int32 Index = 0; Index < 60; ++Index)
		{
			Add([this, Step] { Place += Step; }, 1);
		}
	};
	const auto Grade = [this](float Want, float Room, const TCHAR* What)
	{
		Add([this, Want, Room, What] { Check(FMath::IsNearlyEqual(Root().GetGrade(), Want, Room), FString::Printf(TEXT("the grade %s: %.0f %%"), What, Root().GetGrade())); });
	};
	// 2 m in each picture, to where the car looks
	const FVector Forward = FRotator(0, 120, 0).Vector() * 200;
	Drive(Forward + FVector(0, 0, 24));
	Grade(12, 1, TEXT("on a road that climbs 12 %"));
	Add([this] { Place += FVector(0, 0, 3100); });
	Grade(0, 0.1f, TEXT("when lifted into the air"));
	// held 31 m above a square, then put on it 10 m further: without the check that shows 150 %
	Add([this] { Place += FVector(900, 500, -3100); });
	Grade(0, 0.1f, TEXT("when put down from the air"));
	Drive(Forward + FVector(0, 0, 50));
	Grade(25, 1, TEXT("on a steep road after that"));
	// by its slope alone this could be a road
	Add([this] { Place += FVector(6000, 0, 1800); });
	Grade(0, 0.1f, TEXT("after a jump of 60 m"));
	Drive(Forward - FVector(0, 0, 16));
	Grade(-8, 1, TEXT("downhill"));
	Add([this, Street] { Place = *Street; });

	// --- black for a jump in time
	const TSharedRef<double> Asked = MakeShared<double>(0);
	Add([this]
	{
		const FDateTime Clock(2026, 6, 14, 15, 5);
		const FString Lines[] = { UHoamatUiSubsystem::TimeLine(180, Clock).ToString(), UHoamatUiSubsystem::TimeLine(60, Clock).ToString(), UHoamatUiSubsystem::TimeLine(20, Clock).ToString() };
		Check(Lines[0] == TEXT("3 Stunden später") && Lines[1] == TEXT("Eine Stunde später") && Lines[2] == TEXT("Es ist 15:05 Uhr"), TEXT("lines for the time: ") + FString::Join(Lines, TEXT(", ")));
		Check(!Ui->IsBlackShown(), TEXT("no black at first"));
		Ui->ShowBlack(FText::FromString(Lines[0]));
		Check(Ui->IsBlackShown() && !Ui->IsFullyBlack(), TEXT("the black fades in"));
	});
	WaitFor(TEXT("the picture gets black"), [this] { return Ui->IsFullyBlack(); });
	Add([this] { LookForOverflow(TEXT("black")); });
	Tap(EKeys::Escape);
	Tap(EKeys::M);
	Tap(EKeys::Gamepad_Special_Right);
	Add([this, Asked]
	{
		Check(Ui->GetScreen() == EHoamatScreen::None && Ui->IsFullyBlack(), TEXT("no key opens a menu while it is black"));
		Ui->ShowBlack(INVTEXT("Test"));
		Check(Ui->IsFullyBlack(), TEXT("another line keeps it black"));
		Ui->HideBlack();
		*Asked = FPlatformTime::Seconds();
	});
	WaitFor(TEXT("the picture comes back"), [this] { return !Ui->IsBlackShown(); });
	Add([this, Asked]
	{
		const double Took = FPlatformTime::Seconds() - *Asked;
		Check(Took > 1.5, FString::Printf(TEXT("the line could be read before, %.1f s"), Took));
		Ui->ShowBlack(FText(), true);
		Check(Ui->IsFullyBlack(), TEXT("black at once"));
		Ui->HideBlack();
	});
	WaitFor(TEXT("the picture comes back again"), [this] { return !Ui->IsBlackShown(); });
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::Pause, TEXT("the keys work after the black"));
	Tap(EKeys::Escape);

	// --- garage, saving without a vehicle, photo, end
	Add([this] { Root().Open(EHoamatScreen::Garage); });
	CheckReach(TEXT("garage"));
	Tap(EKeys::Escape);
	Add([this] { Root().Open(EHoamatScreen::Save); });
	CheckReach(TEXT("save"));
	Tap(EKeys::Escape);
	Add([this] { Root().Open(EHoamatScreen::Photo); });
	Add([this] { Press(EKeys::H); }, 12);
	Add([this] { Check(Root().IsPhotoHidden(), TEXT("H hides the controls of the photo mode")); });
	Tap(EKeys::H);
	Tap(EKeys::F);
	Add([this]
	{
		TArray<FString> Photos;
		IFileManager::Get().FindFiles(Photos, *(FPaths::ProjectSavedDir() / TEXT("Photos/*.png")), true, false);
		const bool bToday = Photos.ContainsByPredicate([](const FString& Name) { return Name.Contains(FDateTime::Now().ToString(TEXT("%Y-%m-%d"))); });
		if (FApp::CanEverRender())
		{
			Check(bToday, TEXT("the photo is on the disk"));
		}
		else
		{
			Report.Add(TEXT("SKIPPED the photo file: runs without graphics"));
		}
	}, 120);
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::None, TEXT("back from the photo mode"));
	Add([this] { Ui->ShowEnd(FHoamatBill()); });
	Expect(EHoamatScreen::End, TEXT("the bill"));
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::End, TEXT("the bill cannot be skipped by accident"));
	Tap(EKeys::Enter);
	Expect(EHoamatScreen::None, TEXT("carry on after the bill"));

	// --- a lost gamepad
	Tap(EKeys::Gamepad_LeftThumbstick);
	Add([this] { Root().PadLost(); });
	Add([this]
	{
		Check(Ui->GetScreen() == EHoamatScreen::Pause && Root().HasQuestion(), TEXT("a lost gamepad pauses the game"));
		Press(EKeys::Escape);
	});
	Tap(EKeys::Escape);
	Expect(EHoamatScreen::None, TEXT("and the keyboard goes on"));

	// --- talking
	Add([this] { Ui->ShowTalk(INVTEXT("Rosa"), INVTEXT("Was darf es sein?"), { INVTEXT("Äpfel"), INVTEXT("Nichts") }); });
	Expect(EHoamatScreen::Talk, TEXT("a talk"));
	Add([this] { Check(!UGameplayStatics::IsGamePaused(Ui), TEXT("the world goes on during a talk")); });
	CheckReach(TEXT("talk"));
	Tap(EKeys::Gamepad_FaceButton_Right);
	Expect(EHoamatScreen::None, TEXT("button B walks away"));

	// --- back to the title
	Tap(EKeys::Escape);
	Add([this] { Root().FocusItem(TEXT("pause.to_title")); }, 8);
	Tap(EKeys::Enter);
	Add([this]
	{
		Check(Root().HasQuestion(), TEXT("leaving asks first"));
		Root().FocusItem(TEXT("ask.1"));
		Press(EKeys::Enter);
	}, 8);
	Add([this]
	{
		Check(Ui->IsTitle() && Ui->GetScreen() == EHoamatScreen::Title, TEXT("back on the title"));
		Check(!UGameplayStatics::IsGamePaused(Ui), TEXT("nothing is paused there"));
	}, Warmup);
}
