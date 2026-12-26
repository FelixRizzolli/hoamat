#include "HoamatUiRoot.h"

#include "Algo/StableSort.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HoamatProgress.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSettings.h"
#include "HoamatUiConfig.h"
#include "HoamatUiKeys.h"
#include "HoamatUiPictures.h"
#include "HoamatUiText.h"
#include "HoamatVehicleData.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace HoamatUi;

namespace
{
	constexpr double HpPerKw = 1.35962;
	const TCHAR* SlotToAdd = TEXT("new");
	constexpr int32 LongestName = 40;

	/** Runs a function of the widget. The items never live longer than it. */
	template <typename F>
	FSimpleDelegate Do(F&& Function)
	{
		return FSimpleDelegate::CreateLambda(Forward<F>(Function));
	}

	TPair<FText, FText> Fact(const TCHAR* Key, const FText& Value)
	{
		return TPair<FText, FText>(T(Key), Value);
	}

	/** The addresses of a source and its licence, one below the other */
	FString Links(const FJsonObject& Entry)
	{
		TArray<FString> Out;
		Entry.TryGetStringArrayField(TEXT("links"), Out);
		return FString::Join(Out, LINE_TERMINATOR);
	}

	FString DriveText(const UHoamatVehicleData& Data)
	{
		// the first axle is the front one
		const bool bFront = Data.Axles.Num() > 0 && Data.Axles[0].DriveShare > 0;
		bool bRear = false;
		for (int32 i = 1; i < Data.Axles.Num(); ++i)
		{
			bRear |= Data.Axles[i].DriveShare > 0;
		}
		return bFront && bRear ? TEXT("garage.all") : bRear ? TEXT("garage.rear") : TEXT("garage.front");
	}
}

// --- title

TSharedRef<SWidget> SHoamatUiRoot::BuildTitle()
{
	FHoamatSlotInfo Last;
	const bool bContinue = Saves() && Saves()->GetContinueSlot(Last);
	const TSharedRef<SVerticalBox> Menu = SNew(SVerticalBox);
	const auto Add = [&Menu](const TSharedRef<SWidget>& One) { Menu->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[One]; };
	int32 Row = 0;
	if (bContinue)
	{
		const FText Place = FHoamatMap::Get().PlaceName(Last.Place);
		const FText Below = Place.IsEmpty() ? Duration(Last.PlaytimeSeconds)
			: FText::Format(INVTEXT("{0} · {1}"), Place, Duration(Last.PlaytimeSeconds));
		Add(MenuItem(TEXT("title.continue"), Row++, T(TEXT("title.continue")), Do([this] { Saves()->Continue(); }), Below));
	}
	Add(MenuItem(TEXT("title.new"), Row++, T(TEXT("title.new")), Do([this] { Open(EHoamatScreen::NewGame); })));
	if (Saves() && Saves()->GetSlots().Num())
	{
		Add(MenuItem(TEXT("title.load"), Row++, T(TEXT("title.load")), Do([this] { Open(EHoamatScreen::Load); })));
	}
	if (Owner->HasCreator())
	{
		Add(MenuItem(TEXT("title.creator"), Row++, T(TEXT("title.creator")), Do([this] { Owner->ToCreator(); })));
	}
	Add(MenuItem(TEXT("title.settings"), Row++, T(TEXT("title.settings")), Do([this] { Open(EHoamatScreen::Settings); })));
	Add(MenuItem(TEXT("title.help"), Row++, T(TEXT("title.help")), Do([this] { Open(EHoamatScreen::Help); })));
	Add(MenuItem(TEXT("title.credits"), Row++, T(TEXT("title.credits")), Do([this] { Open(EHoamatScreen::Credits); })));
	Add(MenuItem(TEXT("title.quit"), Row++, T(TEXT("title.quit")), Do([this] { AskLeave(true); })));

	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHoamatPaint).Live(true).OnDraw_Lambda([this, Row](FHoamatPainter& P)
			{
				HoamatPictures::Sky(P, Dusk, true, 660, P.Size.Y - 108 - Row * 66 - 26);
				const FLinearColor Dark = Hex(TEXT("0E0D0C"));
				P.Fade(FVector2f(0), FVector2f(P.Size.X * 0.5f, P.Size.Y), { FSlateGradientStop(FVector2D(0, 0), Dark.CopyWithNewOpacity(0.82f)),
					FSlateGradientStop(FVector2D(P.Size.X * 0.25, 0), Dark.CopyWithNewOpacity(0.41f)), FSlateGradientStop(FVector2D(P.Size.X * 0.5, 0), Dark.CopyWithNewOpacity(0)) }, false);
			})
		]
		+ SOverlay::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(80, 62, 0, 0)
			[
				// the name of the game is the same in every language
				SNew(STextBlock).Text(INVTEXT("HOAMAT")).Font(Spaced(88, "Light", 200)).ColorAndOpacity(C().Text)
			]
			+ SVerticalBox::Slot().FillHeight(1)[SNew(SSpacer)]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(62, 0, 0, 20)[SNew(SBox).WidthOverride(600)[Menu]]
			+ SVerticalBox::Slot().AutoHeight()[Foot({ SelectHint(T(TEXT("common.select"))) }, Words(T(TEXT("title.view")), Size::Small, C().Soft), false)]
		];
}

void SHoamatUiRoot::AskLeave(bool bQuit)
{
	const auto Quit = [this]
	{
		Owner->SaveBeforeLeaving();
		UKismetSystemLibrary::QuitGame(Owner, Owner->Player(), EQuitPreference::Quit, false);
	};
	if (bQuit)
	{
		Ask(T(TEXT("quit.title")), T(TEXT("quit.text_title")), { { T(TEXT("quit.confirm")), Do(Quit), true }, { T(TEXT("common.cancel")), FSimpleDelegate() } });
		return;
	}
	Ask(T(TEXT("pause.leave_title")), T(TEXT("quit.text")), {
		{ T(TEXT("pause.save")), Do([this] { Owner->SaveBeforeLeaving(); Owner->ToTitle(); }) },
		{ T(TEXT("pause.leave")), Do([this] { Owner->ToTitle(); }), true },
		{ T(TEXT("common.cancel")), FSimpleDelegate() } });
}

// --- saved games

FText SHoamatUiRoot::SlotTitle(const FHoamatSlotInfo& Info) const
{
	return Info.Kind == EHoamatSlotKind::Auto ? T(TEXT("load.auto")) : Info.Kind == EHoamatSlotKind::Quick ? T(TEXT("load.quick"))
		: Info.Name.IsEmpty() ? T(TEXT("load.unnamed")) : FText::AsCultureInvariant(Info.Name);
}

FText SHoamatUiRoot::GameTitle(const FHoamatSlotInfo& Info) const
{
	return !Info.GameName.IsEmpty() ? FText::AsCultureInvariant(Info.GameName)
		: Info.GameNumber > 0 ? T(TEXT("save.game_number"), FText::AsNumber(Info.GameNumber)) : T(TEXT("load.other"));
}

TSharedRef<SWidget> SHoamatUiRoot::BuildSlots(bool bSave)
{
	TArray<FHoamatSlotInfo> Slots = Saves() ? Saves()->GetSlots() : TArray<FHoamatSlotInfo>();
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	int32 Row = 0;
	const auto Add = [&](const FString& Slot, const TSharedRef<SWidget>& Picture, const FText& Above, const FText& Middle, const FText& Below, bool bBroken)
	{
		const TSharedRef<SWidget> Inner = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(10)[SNew(SBox).WidthOverride(176).HeightOverride(102)[Picture]]
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(12, 6, 16, 6)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(Above, Size::Small, C().Muted, "Regular", true)]
				+ SVerticalBox::Slot().AutoHeight()[Words(Middle, Size::Body, bBroken ? C().Bad : C().Text, "Bold", true)]
				+ SVerticalBox::Slot().AutoHeight()[Words(Below, Size::Small, C().Soft, "Regular", true)]
			];
		List->AddSlot().AutoHeight().Padding(0, Row ? 12 : 0, 0, 0)
		[
			Item(TEXT("slot.") + Slot, { 0, Row, 0 }, EHoamatUiLook::Card, Inner, Do([this, Slot, bSave] { bSave ? SaveSlot(Slot) : LoadSlot(Slot); }),
				TAttribute<bool>::CreateLambda([this, Slot] { return SlotName == Slot; }), FHoamatStep(), Do([this, Slot] { ShowSlot(Slot); }))
		];
		++Row;
	};
	if (bSave)
	{
		Slots.RemoveAll([](const FHoamatSlotInfo& Info) { return Info.Kind != EHoamatSlotKind::Manual; });
		Add(SlotToAdd, SNew(SHoamatPaint).OnDraw_Lambda([this](FHoamatPainter& P)
		{
			const FVector2f M = P.Size / 2;
			P.Lines({ M - FVector2f(14, 0), M + FVector2f(14, 0) }, C().Muted, 3);
			P.Lines({ M - FVector2f(0, 14), M + FVector2f(0, 14) }, C().Muted, 3);
			P.Lines({ FVector2f(1), FVector2f(P.Size.X - 1, 1), P.Size - FVector2f(1), FVector2f(1, P.Size.Y - 1), FVector2f(1) }, C().Muted.CopyWithNewOpacity(0.5f), 2);
		}), T(TEXT("load.save")), T(TEXT("load.empty")), FText(), false);
	}
	// one group for each playthrough, the one played last first; within it the newest save first
	TArray<FGuid> Games;
	for (const FHoamatSlotInfo& Info : Slots)
	{
		if (Info.CanLoad() && Info.GameNumber > 0)
		{
			Games.AddUnique(Info.Game);
		}
	}
	const auto GroupOf = [&Games](const FHoamatSlotInfo& Info)
	{
		const int32 Found = Info.CanLoad() ? Games.Find(Info.Game) : INDEX_NONE;
		return Found == INDEX_NONE ? Games.Num() : Found;
	};
	Algo::StableSortBy(Slots, GroupOf);
	int32 Group = INDEX_NONE;
	for (const FHoamatSlotInfo& Info : Slots)
	{
		if (Games.Num() && GroupOf(Info) != Group)
		{
			Group = GroupOf(Info);
			List->AddSlot().AutoHeight().Padding(0, Row ? 26 : 0, 0, Row ? 0 : 12)[Words(Group < Games.Num() ? GameTitle(Info) : T(TEXT("load.other")), Size::Medium, C().Muted)];
		}
		const bool bBroken = !Info.CanLoad();
		const FText Place = FHoamatMap::Get().PlaceName(Info.Place);
		Add(Info.Slot, SNew(SBox).RenderOpacity(bBroken ? 0.35f : 1)[MapPicture([this, Id = Info.Place] { return AroundPlace(Id, 6, false); })], SlotTitle(Info),
			bBroken ? T(Info.State == EHoamatSaveResult::TooNew ? TEXT("load.newer") : TEXT("load.broken")) : Place.IsEmpty() ? FText::AsCultureInvariant(Info.VehicleName) : Place,
			Info.Saved.GetYear() > 2000 ? Date(Info.Saved) : FText(), bBroken);
	}
	TSharedRef<SWidget> Left = Scrolled(List);
	if (Row == 0)
	{
		Left = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 40, 0, 12)[Words(T(TEXT("load.none")), Size::Menu, C().Text)]
			+ SVerticalBox::Slot().AutoHeight()[Words(T(TEXT("load.none_text")), Size::Body, C().Muted, "Regular", true)];
	}
	TArray<TSharedRef<SWidget>> Hints;
	if (!bSave && Row)
	{
		Hints.Add(Hint({ EKeys::Delete }, { EKeys::Gamepad_FaceButton_Left }, T(TEXT("load.delete")), Do([this] { DeleteSlot(); })));
	}
	if (Row)
	{
		Hints.Add(SelectHint(T(bSave ? TEXT("load.save") : TEXT("load.load"))));
	}
	Hints.Add(BackHint(T(TEXT("common.back"))));
	return Page(Words(T(bSave ? TEXT("load.save_title") : TEXT("load.title")), Size::Heading, C().Text, "Light"),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.46f).Padding(0, 0, 42, 0)[Left]
		+ SHorizontalBox::Slot().FillWidth(0.54f)[SAssignNew(SlotBox, SBox)],
		Foot(Hints, SNullWidget::NullWidget));
}

void SHoamatUiRoot::ShowSlot(const FString& Slot)
{
	SlotName = Slot;
	if (!SlotBox)
	{
		return;
	}
	FHoamatSlotInfo Info;
	const TSharedRef<SVerticalBox> Out = SNew(SVerticalBox);
	const auto Line = [&](const FText& Text, int32 Points, const FLinearColor& Colour, float Gap)
	{
		Out->AddSlot().AutoHeight().Padding(0, Gap, 0, 0)[Words(Text, Points, Colour, "Regular", true)];
	};
	if (!Saves()->FindSlot(Slot, Info))
	{
		Line(T(TEXT("load.empty")), Size::Menu, C().Text, 0);
		Line(T(TEXT("load.empty_text")), Size::Body, C().Muted, 12);
	}
	else if (!Info.CanLoad())
	{
		const bool bNewer = Info.State == EHoamatSaveResult::TooNew;
		Line(T(bNewer ? TEXT("load.newer") : TEXT("load.broken")), Size::Menu, C().Bad, 0);
		Line(T(bNewer ? TEXT("load.newer_text") : TEXT("load.broken_text")), Size::Body, C().Soft, 12);
	}
	else
	{
		UTexture2D* Picture = Saves()->GetThumbnail(Slot);
		TSharedRef<SWidget> Shown = MapPicture([this, Id = Info.Place] { return AroundPlace(Id, 3.6, true); });
		if (Picture)
		{
			const TSharedRef<FSlateBrush> Brush = MakeShared<FSlateBrush>();
			Brush->SetResourceObject(Picture);
			Brush->ImageSize = FVector2D(Picture->GetSizeX(), Picture->GetSizeY());
			Shown = SNew(SImage).Image_Lambda([Brush] { return &Brush.Get(); });
		}
		Out->AddSlot().FillHeight(1).Padding(0, 0, 0, 22)[Shown];
		Out->AddSlot().AutoHeight()[Words(Info.GameNumber > 0 ? FText::Format(INVTEXT("{0} · {1}"), GameTitle(Info), SlotTitle(Info)) : SlotTitle(Info), Size::Small, C().Muted, "Regular", true)];
		if (const FHoamatMapPlace* Place = FHoamatMap::Get().FindPlace(Info.Place))
		{
			Out->AddSlot().AutoHeight()[TwoNames(*Place, false, Size::Menu)];
		}
		if (Info.State == EHoamatSaveResult::OkFromBackup)
		{
			Line(T(TEXT("load.broken_text")), Size::Small, C().Gold, 8);
		}
		Out->AddSlot().AutoHeight().Padding(0, 22, 0, 0)[Facts({ Fact(TEXT("load.saved"), Date(Info.Saved)), Fact(TEXT("load.time"), Duration(Info.PlaytimeSeconds)),
			Fact(TEXT("load.vehicle"), FText::AsCultureInvariant(Info.VehicleName)), Fact(TEXT("load.distance"), Distance(Info.DistanceKm * 1000)) })];
	}
	SlotBox->SetContent(Panel(Out));
}

void SHoamatUiRoot::LoadSlot(const FString& Slot)
{
	FHoamatSlotInfo Info;
	if (!Saves()->FindSlot(Slot, Info) || !Info.CanLoad())
	{
		return;
	}
	const FSimpleDelegate Load = Do([this, Slot] { Saves()->LoadSlot(Slot); });
	if (!InGame())
	{
		Load.Execute();
		return;
	}
	Ask(T(TEXT("load.load_title")), T(TEXT("quit.text")), { { T(TEXT("load.load")), Load }, { T(TEXT("common.cancel")), FSimpleDelegate() } });
}

void SHoamatUiRoot::SaveSlot(const FString& Slot)
{
	if (Slot == SlotToAdd)
	{
		Saves()->SaveNew(FString());
		CloseAll();
		return;
	}
	FHoamatSlotInfo Info;
	Saves()->FindSlot(Slot, Info);
	Ask(T(TEXT("load.overwrite_title")), T(TEXT("load.overwrite_text"), SlotTitle(Info)), {
		{ T(TEXT("load.overwrite")), Do([this, Slot] { Saves()->SaveTo(Slot, FString()); CloseAll(); }), true }, { T(TEXT("common.cancel")), FSimpleDelegate() } });
}

void SHoamatUiRoot::DeleteSlot()
{
	FHoamatSlotInfo Info;
	if (!Saves()->FindSlot(SlotName, Info))
	{
		return;
	}
	Ask(T(TEXT("load.delete_title")), T(TEXT("load.delete_text"), FText::Format(INVTEXT("{0} ({1})"), SlotTitle(Info), Date(Info.Saved))), {
		{ T(TEXT("load.delete")), Do([this, Slot = SlotName] { FocusId.Reset(); Saves()->DeleteSlot(Slot); }), true }, { T(TEXT("common.cancel")), FSimpleDelegate() } });
}

// --- new game

TSharedRef<SWidget> SHoamatUiRoot::BuildNewGame()
{
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	int32 Row = 0;
	List->AddSlot().AutoHeight().Padding(0, 0, 0, 10)[Words(T(TEXT("new.start")), Size::Medium, C().Muted)];
	for (const FName& Id : FHoamatUiConfig::Get().StartPlaces)
	{
		const FHoamatMapPlace* Place = FHoamatMap::Get().FindPlace(Id);
		if (!Place)
		{
			continue;
		}
		const TSharedRef<SWidget> Inner = SNew(SBox).MinDesiredHeight(60).VAlign(VAlign_Center).Padding(20, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)[Words(FHoamatMap::Get().PlaceName(Id), Size::Body, C().Text, "Bold")]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Words(HeightAboveSea(FHoamatMap::Get().HeightAt(Place->At)), Size::Small, C().Muted)]
		];
		List->AddSlot().AutoHeight().Padding(0, 0, 0, 10)
		[
			Item(TEXT("place.") + Id.ToString(), { 0, Row++, 0 }, EHoamatUiLook::Card, Inner, Do([this, Id] { NewPlace = Id; Refresh(); }),
				TAttribute<bool>::CreateLambda([this, Id] { return NewPlace == Id; }))
		];
	}
	const UHoamatVehicleCatalog* Catalog = Owner->GetCatalog();
	if (Catalog && Catalog->Vehicles.Num())
	{
		List->AddSlot().AutoHeight().Padding(0, 14, 0, 10)[Words(T(TEXT("new.vehicle")), Size::Medium, C().Muted)];
		for (int32 Index = 0; Index < Catalog->Vehicles.Num(); ++Index)
		{
			if (const UHoamatVehicleData* Vehicle = Catalog->Vehicles[Index])
			{
				List->AddSlot().AutoHeight().Padding(0, 0, 0, 10)
				[
					Item(FString::Printf(TEXT("vehicle.%d"), Index), { 0, Row++, 0 }, EHoamatUiLook::Card,
						SNew(SBox).MinDesiredHeight(60).VAlign(VAlign_Center).Padding(20, 6)[Words(Vehicle->DisplayName, Size::Body, C().Text)],
						Do([this, Index] { NewVehicle = Index; }), TAttribute<bool>::CreateLambda([this, Index] { return NewVehicle == Index; }))
				];
			}
		}
	}
	// a controller has no letters; the game then gets a number
	if (!bPad)
	{
		List->AddSlot().AutoHeight().Padding(0, 14, 0, 10)[Words(T(TEXT("new.name")), Size::Medium, C().Muted)];
		const TSharedRef<SEditableText> Field = SNew(SEditableText).Text(FText::AsCultureInvariant(NewName)).HintText(T(TEXT("new.name_hint")))
			.Font(Font(Size::Body)).ColorAndOpacity(C().Text).SelectAllTextWhenFocused(true).RevertTextOnEscape(false)
			.OnTextChanged_Lambda([this](const FText& Text) { NewName = Text.ToString(); })
			.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How)
			{
				if (How == ETextCommit::OnEnter)
				{
					FocusItem(TEXT("new.name"));
				}
			});
		List->AddSlot().AutoHeight().Padding(0, 0, 0, 10)
		[
			Item(TEXT("new.name"), { 0, Row++, 0 }, EHoamatUiLook::Card, SNew(SBox).MinDesiredHeight(60).VAlign(VAlign_Center).Padding(20, 6)[Field],
				Do([Field] { FSlateApplication::Get().SetKeyboardFocus(Field, EFocusCause::SetDirectly); }))
		];
	}
	const auto Start = Do([this]
	{
		const UHoamatVehicleCatalog* All = Owner->GetCatalog();
		const UHoamatVehicleData* Vehicle = All && All->Vehicles.IsValidIndex(NewVehicle) ? All->Vehicles[NewVehicle].Get() : nullptr;
		LoadPlace = NewPlace;
		Saves()->NewGame(NewPlace, Vehicle ? Vehicle->GetFName() : NAME_None, NewName.TrimStartAndEnd().Left(LongestName));
		NewName.Reset();
	});
	return Page(Words(T(TEXT("new.title")), Size::Heading, C().Text, "Light"),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.46f).Padding(0, 0, 42, 0)[Scrolled(List)]
		+ SHorizontalBox::Slot().FillWidth(0.54f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1).Padding(0, 0, 0, 20)[MapPicture([this]
			{
				FHoamatMapView View = AroundPlace(NewPlace, 4.2, true);
				View.Centre.X += 300;
				return View;
			})]
			+ SVerticalBox::Slot().AutoHeight()[ButtonItem(TEXT("new.go"), { 1, 0, 0 }, T(TEXT("new.go"), FHoamatMap::Get().PlaceName(NewPlace)), Start, EHoamatUiLook::Primary)]
		],
		Foot({ SelectHint(T(TEXT("common.select"))), BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget));
}

// --- pause

TSharedRef<SWidget> SHoamatUiRoot::BuildPause()
{
	const TSharedRef<SVerticalBox> Menu = SNew(SVerticalBox);
	int32 Row = 0;
	const auto Add = [&](const TCHAR* Key, FSimpleDelegate OnPick, float Gap = 0)
	{
		Menu->AddSlot().AutoHeight().Padding(0, Gap, 0, 2)[MenuItem(Key, Row++, T(Key), OnPick)];
	};
	const auto To = [this](EHoamatScreen Where) { return Do([this, Where] { Open(Where); }); };
	Add(TEXT("pause.resume"), Do([this] { CloseAll(); }));
	Add(TEXT("pause.map"), To(EHoamatScreen::Map));
	Add(TEXT("pause.notebook"), To(EHoamatScreen::Notebook));
	Add(TEXT("pause.garage"), To(EHoamatScreen::Garage));
	Add(TEXT("pause.photo"), To(EHoamatScreen::Photo));
	Add(TEXT("pause.save"), To(EHoamatScreen::Save), 14);
	Add(TEXT("pause.load"), To(EHoamatScreen::Load));
	Add(TEXT("title.settings"), To(EHoamatScreen::Settings));
	Add(TEXT("title.help"), To(EHoamatScreen::Help));
	Add(TEXT("pause.to_title"), Do([this] { AskLeave(false); }), 14);

	const FHoamatDrive& Drive = Owner->GetDrive();
	FText Street, Second;
	FHoamatMap& Data = FHoamatMap::Get();
	Data.RoadNames(Data.Nearest(FHoamatMap::FromWorld(Drive.Location)).Road, Street, Second);
	if (Street.IsEmpty() && Progress())
	{
		Street = Data.PlaceName(Progress()->NearestPlace(Drive.Location));
	}
	TArray<TPair<FText, FText>> List = { Fact(TEXT("load.altitude"), HeightAboveSea(Drive.Location.Z / 100)),
		Fact(TEXT("load.time"), Duration(Progress() ? Progress()->GetState().PlaytimeSeconds : 0)) };
	if (Drive.Vehicle)
	{
		List.Add(Fact(TEXT("load.vehicle"), Drive.Vehicle->DisplayName));
	}
	if (Owner->Hud.Money >= 0)
	{
		List.Add(Fact(TEXT("hud.money"), Money(Owner->Hud.Money)));
	}
	FHoamatSlotInfo Last;
	const bool bSaved = Saves() && Saves()->GetContinueSlot(Last);
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHoamatPaint).OnDraw_Lambda([](FHoamatPainter& P)
			{
				const FLinearColor Dark = Hex(TEXT("0E0D0C"));
				P.Box(FVector2f(0), P.Size, Dark.CopyWithNewOpacity(0.5f), false);
				P.Fade(FVector2f(0), FVector2f(P.Size.X * 0.55f, P.Size.Y), { FSlateGradientStop(FVector2D(0, 0), Dark.CopyWithNewOpacity(0.75f)),
					FSlateGradientStop(FVector2D(P.Size.X * 0.55, 0), Dark.CopyWithNewOpacity(0)) }, false);
				P.Fade(FVector2f(0, P.Size.Y - 150), FVector2f(P.Size.X, 150), { FSlateGradientStop(FVector2D(0, 0), Dark.CopyWithNewOpacity(0)),
					FSlateGradientStop(FVector2D(0, 150), Dark.CopyWithNewOpacity(0.7f)) }, true);
			})
		]
		+ SOverlay::Slot().Padding(88, 52, 88, 90)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)[Words(T(TEXT("pause.title")), Size::Heading, C().Text, "Light")]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(-29, 0, 0, 0)[SNew(SBox).WidthOverride(560)[Scrolled(Menu)]]
				+ SHorizontalBox::Slot().FillWidth(1)[SNew(SSpacer)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
				[
					SNew(SBox).WidthOverride(660)
					[
						Panel(SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(FMath::Clamp(float(Virtual.Y) - 790, 130.f, 290.f))[MapPicture([this] { return AroundPlayer(3.4); })]]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 0)[Words(Street, Size::Menu, C().Text, "Regular", true)]
							+ SVerticalBox::Slot().AutoHeight()[Words(Second, Size::Medium, C().Muted)]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 0)[Facts(List)]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 0)[Words(bSaved ? T(TEXT("pause.last_save"), Date(Last.Saved)) : FText(), Size::Small, C().Muted)])
					]
				]
			]
		]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			Foot({ SelectHint(T(TEXT("common.select"))), BackHint(T(TEXT("pause.resume"))) }, SNullWidget::NullWidget, false)
		];
}

// --- settings

FText SHoamatUiRoot::SettingValue(const FHoamatSetting& Setting) const
{
	const FString Value = Settings()->GetValue(Setting.Id);
	if (Setting.Type == EHoamatSettingType::Switch)
	{
		return T(Settings()->IsOn(Setting.Id) ? TEXT("common.on") : TEXT("common.off"));
	}
	if (Setting.Type == EHoamatSettingType::Choice)
	{
		const FString Key = FString::Printf(TEXT("option.%s.%s"), *Setting.Id.ToString(), *Value);
		if (HasText(Key))
		{
			return T(Key);
		}
		return Value.IsNumeric() ? T(TEXT("unit.fps"), FText::AsNumber(FCString::Atoi(*Value))) : FText::AsCultureInvariant(Value.Replace(TEXT("x"), TEXT(" × ")));
	}
	const bool bPercent = Setting.Unit == TEXT("percent");
	const float Step = Setting.Step * (bPercent ? 100 : 1);
	const FText Shown = Number(Settings()->GetNumber(Setting.Id) * (bPercent ? 100 : 1), Step >= 1 || Step <= 0 ? 0 : Step >= 0.1f ? 1 : 2);
	return T(TEXT("unit.") + Setting.Unit.ToString(), Shown);
}

void SHoamatUiRoot::StepSetting(FName Id, int32 By)
{
	const FHoamatSetting* Setting = Settings()->Find(Id);
	if (!Setting)
	{
		return;
	}
	if (Setting->Type == EHoamatSettingType::Slider)
	{
		Settings()->SetNumber(Id, Settings()->GetNumber(Id) + By * Setting->Step);
	}
	else if (Setting->Type == EHoamatSettingType::Switch)
	{
		Settings()->SetValue(Id, Settings()->IsOn(Id) ? TEXT("0") : TEXT("1"));
	}
	else if (Setting->Options.Num())
	{
		const int32 Now1 = Setting->Options.Find(Settings()->GetValue(Id));
		Settings()->SetValue(Id, Setting->Options[(Now1 + By + Setting->Options.Num()) % Setting->Options.Num()]);
	}
	ShowAbout(Id.ToString());
}

TSharedRef<SWidget> SHoamatUiRoot::SettingRow(const FHoamatSetting& Setting, int32 Row)
{
	const FName Id = Setting.Id;
	const auto IsOn = TAttribute<bool>::CreateLambda([this, Id] { return Settings()->IsEnabled(Id); });
	const auto Colour = [this, Id](const FLinearColor& Usual, bool bValue)
	{
		return TAttribute<FSlateColor>::CreateLambda([this, Id, Usual, bValue]
		{
			return FSlateColor(!Settings()->IsEnabled(Id) ? C().Muted.CopyWithNewOpacity(0.7f) : bValue && !Settings()->IsDefault(Id) && FocusId != TEXT("set.") + Id.ToString() ? C().Accent : Usual);
		});
	};
	const TSharedRef<STextBlock> Value = SNew(STextBlock).Text_Lambda([this, Setting] { return SettingValue(Setting); })
		.Font(Font(Size::Body)).ColorAndOpacity(Colour(C().Text, true)).Justification(Setting.Type == EHoamatSettingType::Slider ? ETextJustify::Right : ETextJustify::Center)
		.AutoWrapText(Setting.Type != EHoamatSettingType::Slider);
	TSharedRef<SHorizontalBox> Control = SNew(SHorizontalBox);
	if (Setting.Type == EHoamatSettingType::Slider)
	{
		Control->AddSlot().FillWidth(1).VAlign(VAlign_Center)
		[
			SNew(SHoamatTrack)
			.Value_Lambda([this, Setting] { return (Settings()->GetNumber(Setting.Id) - Setting.Min) / FMath::Max(Setting.Max - Setting.Min, 0.001f); })
			.OnValue_Lambda([this, Setting](float Part)
			{
				const float Raw = Setting.Min + Part * (Setting.Max - Setting.Min);
				Settings()->SetNumber(Setting.Id, Setting.Step > 0 ? Setting.Min + FMath::RoundToFloat((Raw - Setting.Min) / Setting.Step) * Setting.Step : Raw);
			})
		];
		Control->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(110)[Value]];
	}
	else
	{
		const auto Arrow = [this, Id](int32 By)
		{
			return SNew(SBorder).BorderImage(FStyleDefaults::GetNoBrush()).Padding(0).OnMouseButtonDown_Lambda([this, Id, By](const FGeometry&, const FPointerEvent& Event)
			{
				if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !Settings()->IsEnabled(Id))
				{
					return FReply::Unhandled();
				}
				FocusItem(TEXT("set.") + Id.ToString());
				StepSetting(Id, By);
				return FReply::Handled();
			})
			[
				SNew(SHoamatPaint).Size(FVector2D(44, 40)).OnDraw_Lambda([this, By, Id](FHoamatPainter& P)
				{
					const FVector2f M = P.Size / 2;
					P.Lines({ M + FVector2f(-3 * By, -7), M + FVector2f(4 * By, 0), M + FVector2f(-3 * By, 7) }, C().Soft.CopyWithNewOpacity(Settings()->IsEnabled(Id) ? 1 : 0.5f), 2.5f);
				})
			];
		};
		Control->AddSlot().AutoWidth().VAlign(VAlign_Center)[Arrow(-1)];
		Control->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Value];
		Control->AddSlot().AutoWidth().VAlign(VAlign_Center)[Arrow(1)];
	}
	const TSharedRef<SWidget> Inner = SNew(SBox).MinDesiredHeight(62).VAlign(VAlign_Center).Padding(20, 4)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 16, 0)
		[
			SNew(STextBlock).Text(T(TEXT("setting.") + Id.ToString())).Font(Font(Size::Body)).ColorAndOpacity(Colour(C().Text, false)).AutoWrapText(true)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(IsNarrow() ? 340 : 430)[Control]]
	];
	const FSimpleDelegate Pick = Do([this, Setting]
	{
		if (Setting.bDisplay && Settings()->IsDisplayPending())
		{
			ApplyDisplay();
		}
		else if (Setting.Type != EHoamatSettingType::Slider)
		{
			StepSetting(Setting.Id, 1);
		}
	});
	return Item(TEXT("set.") + Id.ToString(), { 0, Row, 0 }, EHoamatUiLook::Plain, Inner, Pick, false,
		FHoamatStep::CreateLambda([this, Id](int32 By) { StepSetting(Id, By); }), Do([this, Id] { ShowAbout(Id.ToString()); }), IsOn);
}

TSharedRef<SWidget> SHoamatUiRoot::BuildSettings()
{
	const TArray<FName> Pages = Settings()->GetPages();
	Tab = FMath::Clamp(Tab, 0, FMath::Max(0, Pages.Num() - 1));
	const FName PageName = Pages.IsValidIndex(Tab) ? Pages[Tab] : NAME_None;
	TArray<FText> Names;
	for (const FName& One : Pages)
	{
		Names.Add(T(TEXT("settings.") + One.ToString()));
	}
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	const auto Rule = [&]
	{
		List->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Muted.CopyWithNewOpacity(0.22f))]];
	};
	int32 Row = 0;
	for (const FHoamatSetting& Setting : Settings()->GetSettings(PageName))
	{
		if (Row)
		{
			Rule();
		}
		List->AddSlot().AutoHeight()[SettingRow(Setting, Row++)];
	}
	if (PageName == TEXT("controls"))
	{
		// narrower on a large scale, so that the names keep their room
		const float Wide = Virtual.X < 1700 ? 150 : 200;
		const auto Column = [this, Wide](const TCHAR* Key) { return SNew(SBox).WidthOverride(Wide).HAlign(HAlign_Center)[Words(T(Key), Size::Small, C().Muted)]; };
		List->AddSlot().AutoHeight().Padding(20, 30, 0, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)[Words(T(TEXT("bind.action")), Size::Small, C().Muted)]
			+ SHorizontalBox::Slot().AutoWidth()[Column(TEXT("bind.keyboard"))]
			+ SHorizontalBox::Slot().AutoWidth()[Column(TEXT("bind.keyboard2"))]
			+ SHorizontalBox::Slot().AutoWidth()[Column(TEXT("bind.gamepad"))]
		];
		FName Group;
		const TArray<FHoamatControl> Controls = Settings()->GetControls();
		TSet<FName> Shown;
		for (const FHoamatControl& Control : Controls)
		{
			if (Shown.Contains(Control.What))
			{
				continue;
			}
			Shown.Add(Control.What);
			if (Control.Group != Group)
			{
				Group = Control.Group;
				List->AddSlot().AutoHeight().Padding(20, 20, 0, 6)
				[
					SNew(STextBlock).Text(T(TEXT("controls.") + Group.ToString()).ToUpper()).Font(Spaced(Size::Tiny, "Bold", 140)).ColorAndOpacity(C().Accent)
				];
			}
			else
			{
				Rule();
			}
			const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(20, 0, 10, 0)[Words(T(TEXT("control.") + Control.What.ToString()), Size::Body, C().Text, "Regular", true)];
			static const FName Columns[] = { TEXT("key1"), TEXT("key2"), TEXT("pad") };
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const FHoamatControl* Cell = Controls.FindByPredicate([&](const FHoamatControl& Other) { return Other.What == Control.What && Other.Column == Columns[Index]; });
				TSharedRef<SWidget> Inner = SNew(SSpacer);
				if (Cell)
				{
					const FKey Key = Settings()->GetKey(Cell->Id);
					const TSharedRef<SWidget> Sign = Key.IsValid() ? HoamatKeys::Make(Key) : Words(T(TEXT("bind.empty")), Size::Body, C().Muted);
					Inner = Item(TEXT("bind.") + Cell->Id.ToString(), { 0, Row, Index }, EHoamatUiLook::Plain,
						SNew(SBox).MinDesiredHeight(54).HAlign(HAlign_Center).VAlign(VAlign_Center)[Sign], Do([this, Id = Cell->Id] { Listen(Id); }), false, FHoamatStep(),
						Do([this] { ShowAbout(FString()); }));
				}
				Line->AddSlot().AutoWidth()[SNew(SBox).WidthOverride(Wide).Padding(4, 2)[Inner]];
			}
			List->AddSlot().AutoHeight()[Line];
			++Row;
		}
	}
	TArray<TSharedRef<SWidget>> Hints;
	const TSharedRef<SWidget> Apply = SelectHint(T(TEXT("settings.apply")));
	Apply->SetVisibility(TAttribute<EVisibility>::CreateLambda([this] { return Settings()->IsDisplayPending() ? EVisibility::Visible : EVisibility::Collapsed; }));
	Hints.Add(Apply);
	Hints.Add(Hint({ EKeys::Delete }, { EKeys::Gamepad_FaceButton_Left }, T(TEXT("settings.reset")), Do([this] { ResetPage(); })));
	Hints.Add(Hint({ EKeys::Left, EKeys::Right }, { EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right }, T(TEXT("common.change"))));
	Hints.Add(BackHint(T(TEXT("common.back"))));
	return Page(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 40, 0)[Words(T(TEXT("settings.title")), Size::Heading, C().Text, "Light")]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Tabs(Names, Tab, [this](int32 Index) { SelectTab(Index); })],
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.75f).Padding(0, 0, 42, 0)[Scrolled(List)]
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Top)[SAssignNew(AboutBox, SBox)],
		Foot(Hints, SNullWidget::NullWidget));
}

void SHoamatUiRoot::ShowAbout(const FString& Id)
{
	if (!AboutBox)
	{
		return;
	}
	const TSharedRef<SVerticalBox> Out = SNew(SVerticalBox);
	if (Id.IsEmpty())
	{
		Out->AddSlot().AutoHeight()[Words(T(TEXT("settings.controls")), Size::Menu, C().Text, "Regular", true)];
		Out->AddSlot().AutoHeight().Padding(0, 14, 0, 0)[Words(T(TEXT("bind.help")), Size::Body, C().Soft, "Regular", true)];
		AboutBox->SetContent(Panel(Out));
		return;
	}
	Out->AddSlot().AutoHeight()[Words(T(TEXT("setting.") + Id), Size::Menu, C().Text, "Regular", true)];
	Out->AddSlot().AutoHeight().Padding(0, 14, 0, 0)[Words(T(TEXT("setting.") + Id + TEXT(".help")), Size::Body, C().Soft, "Regular", true)];
	const FHoamatSetting* Setting = Settings()->Find(*Id);
	if (Setting && !Settings()->IsEnabled(*Id) && !Setting->NeedsSetting.IsNone())
	{
		Out->AddSlot().AutoHeight().Padding(0, 14, 0, 0)[Words(T(TEXT("settings.needs"), T(TEXT("setting.") + Setting->NeedsSetting.ToString())), Size::Medium, C().Gold, "Regular", true)];
	}
	TSharedPtr<SWidget> Sample;
	if (Id == TEXT("place_names"))
	{
		if (const FHoamatMapPlace* Place = FHoamatMap::Get().FindPlace(TEXT("neumarkt")))
		{
			Sample = Panel(TwoNames(*Place, false, Size::Body), FMargin(20, 14));
		}
	}
	else if (Id == TEXT("minimap"))
	{
		Sample = SNew(SBox).HeightOverride(230)[MapPicture([this]
		{
			FHoamatMapView View = InGame() ? AroundPlayer(3) : AroundPlace(TEXT("auer"), 3, false);
			View.Marker.Reset();
			View.Player = View.Centre;
			View.PlayerYaw = InGame() ? View.PlayerYaw : 2;
			View.Turn = Settings()->GetValue(TEXT("minimap")) == TEXT("turn") ? -View.PlayerYaw : 0;
			View.bNorth = true;
			return View;
		})];
	}
	else if (Id == TEXT("brightness"))
	{
		// three mountains: the left one should only just be visible
		Sample = SNew(SBox).HeightOverride(160)[SNew(SHoamatPaint).OnDraw_Lambda([](FHoamatPainter& P)
		{
			P.Box(FVector2f(0), P.Size, FLinearColor::Black, false);
			float X = P.Size.X / 6;
			for (const uint8 Grey : { 10, 70, 200 })
			{
				P.Below(TArray<FVector2f>{ { X - 75, 160 }, { X - 20, 50 }, { X + 4, 74 }, { X + 18, 58 }, { X + 75, 160 } }, 160, FLinearColor::FromSRGBColor(FColor(Grey, Grey, Grey)),
					FLinearColor::FromSRGBColor(FColor(Grey, Grey, Grey)), 0, 0);
				X += P.Size.X / 3;
			}
		})];
	}
	if (Sample)
	{
		Out->AddSlot().AutoHeight().Padding(0, 26, 0, 0)[Sample.ToSharedRef()];
	}
	AboutBox->SetContent(Panel(Out));
}

void SHoamatUiRoot::ResetPage()
{
	const TArray<FName> Pages = Settings()->GetPages();
	if (!Pages.IsValidIndex(Tab))
	{
		return;
	}
	const FName Name = Pages[Tab];
	Ask(T(TEXT("settings.reset_title")), T(TEXT("settings.reset_text"), T(TEXT("settings.") + Name.ToString())), {
		{ T(TEXT("settings.reset_ok")), Do([this, Name]
		{
			Settings()->ResetPage(Name);
			ApplyDisplay();
			Refresh();
		}), true }, { T(TEXT("common.cancel")), FSimpleDelegate() } });
}

void SHoamatUiRoot::ApplyDisplay()
{
	if (Settings()->IsDisplayPending())
	{
		Settings()->ApplyDisplay();
		if (Settings()->GetConfirmSeconds() > 0)
		{
			AskKeepDisplay(Settings()->GetConfirmSeconds());
		}
	}
}

void SHoamatUiRoot::Listen(FName Control)
{
	const FHoamatControl* Found = nullptr;
	const TArray<FHoamatControl> Controls = Settings()->GetControls();
	Found = Controls.FindByPredicate([Control](const FHoamatControl& One) { return One.Id == Control; });
	if (Found)
	{
		Ask(T(Found->bGamepad ? TEXT("bind.press_button") : TEXT("bind.press_key")), T(bListenRefused ? TEXT("bind.not_usable") : TEXT("bind.cancel_hint")), {});
		bListenRefused = false;
		Listening = Control;
	}
}

bool SHoamatUiRoot::Hear(const FKey& Key)
{
	const FName Control = Listening;
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right)
	{
		CloseQuestion();
		return true;
	}
	if (!Settings()->CanUseKey(Control, Key))
	{
		bListenRefused = true;
		Listen(Control);
		return true;
	}
	const TArray<FName> Others = Settings()->GetConflicts(Control, Key);
	CloseQuestion();
	if (Others.IsEmpty())
	{
		Settings()->SetKey(Control, Key);
		return true;
	}
	FString What;
	Others[0].ToString().Split(TEXT("."), &What, nullptr);
	Ask(T(TEXT("bind.used_title")), T(TEXT("bind.taken"), KeyName(Key), T(TEXT("control.") + What)), {
		{ T(TEXT("bind.take")), Do([this, Control, Key] { Settings()->SetKey(Control, Key); }) }, { T(TEXT("common.cancel")), FSimpleDelegate() } });
	return true;
}

// --- vehicles

TSharedRef<SWidget> SHoamatUiRoot::BuildGarage()
{
	const UHoamatVehicleCatalog* Catalog = Owner->GetCatalog();
	const UHoamatVehicleData* InUse = Owner->GetDrive().Vehicle;
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	const int32 Count = Catalog ? Catalog->Vehicles.Num() : 0;
	if (FocusId.IsEmpty())
	{
		GarageVehicle = FMath::Max(0, Count ? Catalog->Vehicles.IndexOfByKey(InUse) : 0);
		FocusId = FString::Printf(TEXT("vehicle.%d"), GarageVehicle);
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const UHoamatVehicleData* Vehicle = Catalog->Vehicles[Index];
		if (!Vehicle)
		{
			continue;
		}
		const FText Kind = T(TEXT("garage.") + FHoamatUiConfig::Get().KindOf(Vehicle->GetFName()));
		const TSharedRef<SWidget> Inner = SNew(SBox).MinDesiredHeight(84).VAlign(VAlign_Center).Padding(20, 8)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Words(Vehicle->DisplayName, Size::Body, C().Text, "Regular", true)]
			+ SVerticalBox::Slot().AutoHeight()[Words(Vehicle == InUse ? FText::Format(INVTEXT("{0} · {1}"), Kind, T(TEXT("garage.current"))) : Kind, Size::Small, C().Soft)]
		];
		List->AddSlot().AutoHeight().Padding(0, 0, 0, 10)
		[
			Item(FString::Printf(TEXT("vehicle.%d"), Index), { 0, Index, 0 }, EHoamatUiLook::Card, Inner, Do([this, Index]
			{
				Owner->ChooseVehicle(Index);
				CloseAll();
			}), TAttribute<bool>::CreateLambda([this, Index] { return GarageVehicle == Index; }), FHoamatStep(), Do([this, Index]
			{
				if (GarageVehicle != Index)
				{
					GarageVehicle = Index;
					Refresh();
				}
			}))
		];
	}
	const UHoamatVehicleData* Shown = Count && Catalog->Vehicles.IsValidIndex(GarageVehicle) ? Catalog->Vehicles[GarageVehicle].Get() : nullptr;
	TSharedRef<SWidget> Right = SNullWidget::NullWidget;
	if (Shown)
	{
		const double Power = HoamatPictures::PowerKw(*Shown);
		Right = SNew(SBox).WidthOverride(580)[Panel(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Words(Shown->DisplayName, Size::Menu, C().Text, "Regular", true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 0)[Facts({
				Fact(TEXT("garage.power"), T(TEXT("unit.power"), Number(FMath::RoundToDouble(Power)), Number(FMath::RoundToDouble(Power * HpPerKw)))),
				Fact(TEXT("garage.torque"), T(TEXT("unit.nm"), Number(HoamatPictures::TorqueNm(*Shown)))),
				Fact(TEXT("garage.weight"), T(TEXT("unit.kg"), Number(Shown->Mass))),
				Fact(TEXT("garage.gears"), FText::AsNumber(Shown->GearRatios.Num())),
				Fact(TEXT("garage.layout"), T(DriveText(*Shown))),
				Fact(TEXT("garage.limit"), Shown->SpeedLimitKmh > 0 ? Speed(Shown->SpeedLimitKmh) : T(TEXT("garage.free"))) })]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 22, 0, 8)[Words(T(TEXT("garage.curve")), Size::Small, C().Muted)]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHoamatPaint).Size(FVector2D(100, 160)).OnDraw_Lambda([Weak = TWeakObjectPtr<const UHoamatVehicleData>(Shown)](FHoamatPainter& P)
				{
					if (Weak.IsValid())
					{
						HoamatPictures::Engine(P, FVector2f(0), P.Size, *Weak, 0, true);
					}
				})
			])];
	}
	TArray<TSharedRef<SWidget>> Hints;
	if (Count)
	{
		Hints.Add(SelectHint(T(TEXT("garage.drive"))));
	}
	Hints.Add(BackHint(T(TEXT("common.back"))));
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			// the vehicle in use stays in view between the two sides
			SNew(SHoamatPaint).OnDraw_Lambda([](FHoamatPainter& P)
			{
				const FLinearColor Dark = Hex(TEXT("0E0D0C"));
				P.Fade(FVector2f(0), P.Size, { FSlateGradientStop(FVector2D(0, 0), Dark.CopyWithNewOpacity(0.9f)), FSlateGradientStop(FVector2D(P.Size.X * 0.42, 0), Dark.CopyWithNewOpacity(0)),
					FSlateGradientStop(FVector2D(P.Size.X * 0.62, 0), Dark.CopyWithNewOpacity(0)), FSlateGradientStop(FVector2D(P.Size.X, 0), Dark.CopyWithNewOpacity(0.75f)) }, false);
				P.Box(FVector2f(0, P.Size.Y - 84), FVector2f(P.Size.X, 84), Dark.CopyWithNewOpacity(0.85f), false);
			})
		]
		+ SOverlay::Slot().Padding(88, 52, 88, 104)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(500)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 22)[Words(T(TEXT("garage.title")), Size::Heading, C().Text, "Light")]
					+ SVerticalBox::Slot().FillHeight(1)[Count ? Scrolled(List) : Words(T(TEXT("garage.none")), Size::Body, C().Soft, "Regular", true)]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1)[SNew(SSpacer)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)[Right]
		]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)[Foot(Hints, SNullWidget::NullWidget, false)];
}

// --- notebook

void SHoamatUiRoot::TasksChanged()
{
	if (Screen == EHoamatScreen::Notebook && NoteTab == 0)
	{
		Refresh();
	}
}

TSharedRef<SWidget> SHoamatUiRoot::TaskList()
{
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	int32 Row = 0;
	const auto Head = [&](const TCHAR* Key)
	{
		List->AddSlot().AutoHeight().Padding(20, Row ? 26 : 0, 0, 8)
		[
			SNew(STextBlock).Text(T(Key).ToUpper()).Font(Spaced(Size::Tiny, "Bold", 140)).ColorAndOpacity(C().Accent)
		];
	};
	const auto Add = [&](const FHoamatUiTask& Task, const FString& Id, bool bOpen)
	{
		const TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Words(Task.Title, Size::Body, bOpen ? C().Text : C().Soft, bOpen ? "Bold" : "Regular", true)];
		const FText Who = Task.Person.IsEmpty() ? Task.Place : Task.Place.IsEmpty() ? Task.Person : FText::Format(INVTEXT("{0} · {1}"), Task.Person, Task.Place);
		if (!Who.IsEmpty())
		{
			Lines->AddSlot().AutoHeight().Padding(0, 2, 0, 0)[Words(Who, Size::Medium, C().Muted, "Regular", true)];
		}
		if (bOpen && !Task.Step.IsEmpty())
		{
			const FText Step = Task.Needed > 1 ? FText::Format(INVTEXT("{0} ({1} / {2})"), Task.Step, Task.Done, Task.Needed) : Task.Step;
			Lines->AddSlot().AutoHeight().Padding(0, 8, 0, 0)[Words(Step, Size::Body, C().Text, "Regular", true)];
		}
		const TSharedRef<SVerticalBox> Beside = SNew(SVerticalBox);
		const auto Put = [&](const FText& What, const FLinearColor& Colour)
		{
			Beside->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 4)[Words(What, Size::Medium, Colour)];
		};
		if (Task.Euros > 0)
		{
			Put(Money(Task.Euros), bOpen ? C().Text : C().Muted);
		}
		if (bOpen && Task.SecondsLeft >= 0)
		{
			const int32 Left = FMath::CeilToInt32(Task.SecondsLeft);
			Put(T(TEXT("note.task_left"), FText::FromString(FString::Printf(TEXT("%d:%02d"), Left / 60, Left % 60))), Left < 60 ? C().Bad : C().Gold);
		}
		if (bOpen && Task.bTracked)
		{
			Put(T(TEXT("note.task_shown")), C().Accent);
		}
		if (!bOpen)
		{
			Put(FText::AsDate(Task.When, EDateTimeStyle::Medium, FText::GetInvariantTimeZone()), C().Muted);
			if (Task.bFailed)
			{
				Put(T(TEXT("note.task_failed")), C().Bad);
			}
		}
		List->AddSlot().AutoHeight().Padding(0, 0, 0, bOpen ? 10 : 0)
		[
			Item(Id, { 0, Row++, 0 }, bOpen ? EHoamatUiLook::Card : EHoamatUiLook::Plain, SNew(SBox).Padding(20, 14)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Lines]
				+ SHorizontalBox::Slot().AutoWidth().Padding(28, 2, 0, 0)[Beside]
			], bOpen ? Do([this, Which = Task.Id] { Owner->OnTaskPicked.Broadcast(Which); }) : FSimpleDelegate(), bOpen && Task.bTracked)
		];
	};
	if (Owner->GetOpenTasks().Num())
	{
		Head(TEXT("note.tasks_open"));
		for (const FHoamatUiTask& Task : Owner->GetOpenTasks())
		{
			Add(Task, TEXT("task.") + Task.Id.ToString(), true);
		}
	}
	if (Owner->GetFinishedTasks().Num())
	{
		Head(TEXT("note.tasks_finished"));
		int32 Index = 0;
		for (const FHoamatUiTask& Task : Owner->GetFinishedTasks())
		{
			Add(Task, FString::Printf(TEXT("finished.%d"), Index++), false);
		}
	}
	return SNew(SBox).HAlign(HAlign_Left)[SNew(SBox).WidthOverride(FMath::Min(1150.f, float(Virtual.X) - 176))[Scrolled(List)]];
}

TSharedRef<SWidget> SHoamatUiRoot::BuildNotebook()
{
	static const TCHAR* Names[] = { TEXT("tasks"), TEXT("messages"), TEXT("places"), TEXT("numbers") };
	TArray<FText> Titles;
	for (const TCHAR* Name : Names)
	{
		Titles.Add(T(FString(TEXT("note.")) + Name));
	}
	const auto Empty = [this](const TCHAR* Key)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 60, 0, 12)[Words(T(Key), Size::Menu, C().Text)]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[SNew(SBox).WidthOverride(860)[Words(T(FString(Key) + TEXT("_text")), Size::Body, C().Muted, "Regular", true)]];
	};
	TSharedRef<SWidget> Body = SNullWidget::NullWidget;
	const FHoamatMap& Data = FHoamatMap::Get();
	const FHoamatProgressState State = Progress() ? Progress()->GetState() : FHoamatProgressState();
	if (NoteTab == 0)
	{
		if (Owner->GetOpenTasks().IsEmpty() && Owner->GetFinishedTasks().IsEmpty())
		{
			Body = Empty(TEXT("note.no_tasks"));
		}
		else
		{
			Body = TaskList();
		}
	}
	else if (NoteTab == 1)
	{
		const TArray<FHoamatMessage>& Messages = Owner->GetMessages();
		const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
		for (int32 Index = Messages.Num() - 1, Row = 0; Index >= 0; --Index, ++Row)
		{
			const TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Words(Messages[Index].Title, Size::Body, C().Text, "Regular", true)];
			if (!Messages[Index].Body.IsEmpty())
			{
				Lines->AddSlot().AutoHeight().Padding(0, 4, 0, 0)[Words(Messages[Index].Body, Size::Medium, C().Soft, "Regular", true)];
			}
			List->AddSlot().AutoHeight()
			[
				Item(FString::Printf(TEXT("message.%d"), Row), { 0, Row, 0 }, EHoamatUiLook::Plain, SNew(SBox).Padding(20, 16)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(130)[Words(FText::AsTime(Messages[Index].When, EDateTimeStyle::Short), Size::Medium, C().Muted)]]
					+ SHorizontalBox::Slot().FillWidth(1)[Lines]
				], FSimpleDelegate())
			];
		}
		if (Messages.IsEmpty())
		{
			Body = Empty(TEXT("note.no_messages"));
		}
		else
		{
			Body = SNew(SBox).HAlign(HAlign_Left)[SNew(SBox).WidthOverride(1150)[Scrolled(List)]];
		}
	}
	else if (NoteTab == 2)
	{
		const int32 Columns = FMath::Max(1, FMath::FloorToInt32((Virtual.X - 176) / 490));
		const TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(0, 0, 12, 12));
		int32 Index = 0;
		int32 Visited = 0;
		for (const FHoamatMapPlace& Place : Data.GetPlaces())
		{
			const bool bSeen = State.Places.Contains(Place.Id);
			Visited += bSeen;
			const FText Side = bSeen ? HeightAboveSea(Data.HeightAt(Place.At)) : T(TEXT("note.not_yet"));
			Grid->AddSlot(Index % Columns, Index / Columns)
			[
				Item(TEXT("place.") + Place.Id.ToString(), { 0, Index / Columns, Index % Columns }, bSeen ? EHoamatUiLook::Card : EHoamatUiLook::Plain,
					SNew(SBox).MinDesiredHeight(88).VAlign(VAlign_Center).Padding(20, 8)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[TwoNames(Place, true, Size::Body, !bSeen)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)[Words(Side, Size::Small, C().Muted)]
					], Do([this, Id = Place.Id] { Open(EHoamatScreen::Map); PickPlace(Id); FocusItem(TEXT("place.") + Id.ToString()); }))
			];
			++Index;
		}
		Body = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)[Words(T(TEXT("note.visited"), FText::AsNumber(Visited), FText::AsNumber(Index)), Size::Body, C().Muted)]
			+ SVerticalBox::Slot().FillHeight(1)[Scrolled(Grid)];
	}
	else
	{
		const double Metres = Progress() ? Progress()->GetTotalDistance() : 0;
		const TArray<TPair<FText, FText>> Values = {
			Fact(TEXT("load.distance"), Distance(Metres)),
			Fact(TEXT("load.time"), Duration(State.PlaytimeSeconds)),
			Fact(TEXT("garage.limit"), Speed(State.TopSpeedKmh)),
			Fact(TEXT("note.places"), FText::Format(INVTEXT("{0} / {1}"), State.Places.Num(), Data.GetPlaces().Num())) };
		const TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(0, 0, 60, 40)).MinDesiredSlotWidth(420);
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			Grid->AddSlot(Index % 3, Index / 3)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(Values[Index].Key, Size::Medium, C().Muted)]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(Values[Index].Value).Font(Digits(48)).ColorAndOpacity(C().Text)]
			];
		}
		Body = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(0, 20, 0, 0)[Grid];
	}
	return Page(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 40, 0)[Words(T(TEXT("note.title")), Size::Heading, C().Text, "Light")]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Tabs(Titles, NoteTab, [this](int32 Index) { SelectTab(Index); })],
		Body, NoteTab == 0 && Owner->GetOpenTasks().Num() ? Foot({ SelectHint(T(TEXT("note.task_show"))), BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget)
			: Foot({ BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget));
}

// --- help and credits

TSharedRef<SWidget> SHoamatUiRoot::BuildHelp()
{
	TSharedRef<SVerticalBox> Sides[2] = { SNew(SVerticalBox), SNew(SVerticalBox) };
	const TArray<FHoamatControl> Controls = Settings()->GetControls();
	TSet<FName> Shown;
	FName Group;
	int32 Side = -1;
	int32 InGroup = 0;
	int32 Rows[2] = { 0, 0 };
	if (FocusId.IsEmpty())
	{
		FocusId = TEXT("help.switch");
	}
	// a little lower on a large scale. What still does not fit is scrolled to: every row takes the focus.
	const float High = Virtual.Y < 950 ? 41 : 50;
	const auto Line = [&](FName Id, const FText& Name, const TArray<FKey>& Keys)
	{
		const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Words(Name, Size::Body, C().Text)];
		for (const FKey& Key : Keys)
		{
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[HoamatKeys::Make(Key)];
		}
		if (InGroup++)
		{
			Sides[Side]->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Muted.CopyWithNewOpacity(0.22f))]];
		}
		Sides[Side]->AddSlot().AutoHeight()
		[
			Item(TEXT("key.") + Id.ToString(), { 0, Rows[Side]++, Side }, EHoamatUiLook::Plain, SNew(SBox).HeightOverride(High).Padding(10, 0)[Row], FSimpleDelegate())
		];
	};
	for (const FHoamatControl& Control : Controls)
	{
		// the four directions stand in one row
		const auto Walks = [](const FHoamatControl& One) { return One.What.ToString().StartsWith(TEXT("walk_")); };
		const bool bWalk = Walks(Control);
		if (Shown.Contains(Control.What) || (bWalk && Shown.Contains(TEXT("walk_stick"))) || (Control.Group != TEXT("general") && Control.IsOnFoot() != bHelpFoot))
		{
			continue;
		}
		TArray<FKey> Keys;
		if (bWalk && bHelpPad)
		{
			Keys.Add(EKeys::Gamepad_Left2D);
		}
		else if (bWalk)
		{
			for (const TCHAR* Column : { TEXT("key1"), TEXT("key2") })
			{
				for (const FHoamatControl& Other : Controls)
				{
					if (Walks(Other) && Other.Column == Column && Settings()->GetKey(Other.Id).IsValid())
					{
						Keys.Add(Settings()->GetKey(Other.Id));
					}
				}
			}
		}
		for (const FHoamatControl& Other : Controls)
		{
			const FKey Key = !bWalk && Other.What == Control.What && Other.bGamepad == bHelpPad ? Settings()->GetKey(Other.Id) : EKeys::Invalid;
			// on foot a button of walking opens no menu
			const bool bTaken = bHelpFoot && bHelpPad && Control.Group == TEXT("general") && Settings()->IsUsedOnFoot(Key);
			if (Key.IsValid() && !bTaken)
			{
				Keys.Add(Key);
			}
		}
		const FName Id = bWalk ? FName(TEXT("walk_stick")) : Control.What;
		Shown.Add(Id);
		if (Keys.IsEmpty())
		{
			continue;
		}
		if (Control.Group != Group)
		{
			// the first group on the left, the others on the right
			Group = Control.Group;
			Side = FMath::Min(Side + 1, 1);
			InGroup = 0;
			Sides[Side]->AddSlot().AutoHeight().Padding(10, 14, 0, 6)
			[
				SNew(STextBlock).Text(T(TEXT("controls.") + Group.ToString()).ToUpper()).Font(Spaced(Size::Tiny, "Bold", 140)).ColorAndOpacity(C().Accent)
			];
		}
		Line(Id, T(TEXT("control.") + Id.ToString()), Keys);
	}
	Side = FMath::Max(Side, 0);
	Line(TEXT("pause"), T(TEXT("control.pause")), { bHelpPad ? EKeys::Gamepad_Special_Right : EKeys::Escape });
	return Page(Words(T(TEXT("help.title")), Size::Heading, C().Text, "Light"),
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1)
		[
			Scrolled(SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 80, 0)[Sides[0]]
				+ SHorizontalBox::Slot().FillWidth(1)[Sides[1]])
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0).HAlign(HAlign_Left)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).MinDesiredWidth(330)[ButtonItem(TEXT("help.switch"), { 0, 100, 0 }, T(bHelpPad ? TEXT("help.switch_keys") : TEXT("help.switch")),
				Do([this] { bHelpPad = !bHelpPad; Refresh(); }))]]
			+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 0, 0)[SNew(SBox).MinDesiredWidth(330)[ButtonItem(TEXT("help.walk"), { 0, 100, 1 }, T(bHelpFoot ? TEXT("help.drive") : TEXT("help.foot")),
				Do([this] { bHelpFoot = !bHelpFoot; Refresh(); }))]]
			+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 0, 0)[SNew(SBox).MinDesiredWidth(330)[ButtonItem(TEXT("help.change"), { 0, 100, 2 }, T(TEXT("help.change")), Do([this]
			{
				Tab = FMath::Max(0, Settings()->GetPages().Find(TEXT("controls")));
				Open(EHoamatScreen::Settings);
			}))]]
		],
		Foot({ BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget));
}

TArray<TSharedPtr<FJsonObject>> SHoamatUiRoot::Credits() const
{
	TArray<TSharedPtr<FJsonObject>> Out;
	const TArray<TSharedPtr<FJsonValue>>* List;
	const TSharedPtr<FJsonObject> File = LoadJson(TEXT("UI/credits.json"));
	if (File->TryGetArrayField(TEXT("sources"), List))
	{
		for (const TSharedPtr<FJsonValue>& Entry : *List)
		{
			Out.Add(Entry->AsObject());
		}
	}
	return Out;
}

TSharedRef<SWidget> SHoamatUiRoot::BuildCredits()
{
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)[Words(T(TEXT("credits.intro")), Size::Body, C().Muted, "Regular", true)];
	int32 Row = 0;
	for (const TSharedPtr<FJsonObject>& Entry : Credits())
	{
		const auto Line = [&](const TCHAR* Key, const TCHAR* Field)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(220)[Words(T(Key), Size::Medium, C().Muted)]]
				+ SHorizontalBox::Slot().FillWidth(1)[Words(FText::AsCultureInvariant(Entry->GetStringField(Field)), Size::Medium, C().Soft, "Regular", true)];
		};
		List->AddSlot().AutoHeight().Padding(0, 0, 0, 14)
		[
			Item(FString::Printf(TEXT("credit.%d"), Row), { 0, Row, 0 }, EHoamatUiLook::Card, SNew(SBox).Padding(28, 20)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(FText::AsCultureInvariant(Entry->GetStringField(TEXT("source"))), Size::Body, C().Text, "Bold", true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[Line(TEXT("credits.used"), TEXT("used"))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[Line(TEXT("credits.licence"), TEXT("licence"))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[Words(FText::AsCultureInvariant(Links(*Entry)), Size::Small, C().Muted, "Regular", true)]
			], FSimpleDelegate())
		];
		++Row;
	}
	return Page(Words(T(TEXT("credits.title")), Size::Heading, C().Text, "Light"),
		SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).MaxWidth(1500)[Scrolled(List)],
		Foot({ BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget));
}

// --- loading

void SHoamatUiRoot::ShowPhase(EHoamatLoadPhase To)
{
	if (To == EHoamatLoadPhase::None)
	{
		return;
	}
	if (Screen != EHoamatScreen::Loading)
	{
		FHoamatSlotInfo Info;
		if (!SlotName.IsEmpty() && Saves()->FindSlot(SlotName, Info))
		{
			LoadPlace = Info.Place;
		}
		else if (Screen == EHoamatScreen::Title && Saves()->GetContinueSlot(Info))
		{
			LoadPlace = Info.Place;
		}
		Loading = MakeShared<FHoamatLoading>();
		Loading->bStill = IsStill();
		Loading->Tip = T(FString::Printf(TEXT("tip.%d"), FMath::RandRange(1, 4)));
		if (const FHoamatMapPlace* Place = FHoamatMap::Get().FindPlace(LoadPlace))
		{
			FHoamatMap::Get().PlaceNames(*Place, true, Loading->First, Loading->Second);
			const FText Above = HeightAboveSea(FHoamatMap::Get().HeightAt(Place->At));
			Loading->Second = Loading->Second.IsEmpty() ? Above : FText::Format(INVTEXT("{0} · {1}"), Loading->Second, Above);
		}
		Open(EHoamatScreen::Loading, true);
	}
	Loading->SetPhase(To);
}

TSharedRef<SWidget> SHoamatUiRoot::BuildLoading()
{
	if (!Loading)
	{
		Loading = MakeShared<FHoamatLoading>();
	}
	return LoadingView(Loading.ToSharedRef());
}

TSharedPtr<SWidget> SHoamatUiRoot::LoadingForMovie() const
{
	if (Screen != EHoamatScreen::Loading || !Loading)
	{
		return nullptr;
	}
	return SNew(SDPIScaler).DPIScale(Scale())[LoadingView(Loading.ToSharedRef())];
}

// --- after an arrest or an accident

TSharedRef<SWidget> SHoamatUiRoot::BuildEnd()
{
	const FHoamatBill& Bill = Owner->GetBill();
	const FString Kind = Bill.bHospital ? TEXT("end.hospital") : TEXT("end.busted");
	const FLinearColor Ink = Hex(TEXT("1B1917"));
	const FLinearColor Grey = Hex(TEXT("5B554B"));
	constexpr int32 MostLines = 7;
	double Sum = 0;
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)[Words(T(TEXT("end.bill")), Size::Menu, Ink, "Bold")];
	const auto Rule = [&](float Height, const FLinearColor& Colour)
	{
		List->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(Height)[SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(Colour)]];
	};
	const auto Line = [&](const FText& Count, const FText& Text, const FText& Amount, int32 Points, const FLinearColor& Colour, bool bBold, float Height)
	{
		List->AddSlot().AutoHeight()
		[
			SNew(SBox).MinDesiredHeight(Height).VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(Count.IsEmpty() ? 0 : 64)[Words(Count, Points, Grey)]]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Words(Text, Points, Colour, bBold ? "Bold" : "Regular", true)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16, 0, 0, 0)[SNew(STextBlock).Text(Amount).Font(Digits(bBold ? 28 : Points)).ColorAndOpacity(Colour)]
			]
		];
	};
	double Rest = 0;
	for (int32 Index = 0; Index < Bill.Lines.Num(); ++Index)
	{
		const FHoamatBillLine& One = Bill.Lines[Index];
		Sum += One.Euros;
		if (Index >= MostLines && Bill.Lines.Num() > MostLines + 1)
		{
			Rest += One.Euros;
			continue;
		}
		Rule(1, Hex(TEXT("C6BFB2")));
		Line(One.Count > 0 ? T(TEXT("unit.count"), FText::AsNumber(One.Count)) : FText(), T(One.Text), Money(One.Euros), Size::Body, Ink, false, 50);
	}
	if (Rest > 0)
	{
		Rule(1, Hex(TEXT("C6BFB2")));
		Line(FText(), T(TEXT("end.more"), FText::AsNumber(Bill.Lines.Num() - MostLines)), Money(Rest), Size::Body, Grey, false, 50);
	}
	Rule(3, Ink);
	Line(FText(), T(TEXT("end.total")), Money(Sum), Size::Body, Ink, true, 66);
	Line(FText(), T(TEXT("end.left")), Money(Bill.MoneyLeft), Size::Medium, Grey, false, 34);
	if (Bill.Taken.Num())
	{
		TArray<FText> Things;
		for (const FName& Thing : Bill.Taken)
		{
			Things.Add(T(TEXT("item.") + Thing.ToString()));
		}
		Line(FText(), FText::Format(INVTEXT("{0}: {1}"), T(TEXT("end.taken")), FText::Join(INVTEXT(", "), Things)), FText(), Size::Medium, Grey, false, 34);
	}
	return Page(SNew(SSpacer),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, IsNarrow() ? 40 : 90, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Words(T(Kind), IsNarrow() ? 44 : 60, C().Text, "Light", true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0).HAlign(HAlign_Left)[SNew(SBox).WidthOverride(660)[Words(T(Kind + TEXT("_text")), Size::Body, C().Soft, "Regular", true)]]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 30, 0, 24).HAlign(HAlign_Left)[SNew(SBox).WidthOverride(660)
			[
				SNew(SHoamatPaint).Size(FVector2D(100, 120)).OnDraw_Lambda([](FHoamatPainter& P) { HoamatPictures::Ridge(P, 1, 2); })
			]]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[SNew(SBox).WidthOverride(330)[ButtonItem(TEXT("end.continue"), { 0, 0, 0 }, T(TEXT("end.continue")), Do([this]
			{
				CloseAll();
				Owner->OnEndClosed.Broadcast();
			}), EHoamatUiLook::Primary)]]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(IsNarrow() ? 560 : 660)[SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(Hex(TEXT("EDE9E1"))).Padding(44, 38)[List]]
		],
		Foot({ SelectHint(T(TEXT("end.continue"))) }, SNullWidget::NullWidget));
}

// --- talking

TSharedRef<SWidget> SHoamatUiRoot::BuildTalk()
{
	const UHoamatUiSubsystem::FTalk& Talk = Owner->GetTalk();
	const TArray<FText> Answers = Talk.Answers.IsEmpty() ? TArray<FText>{ T(TEXT("talk.continue")) } : Talk.Answers;
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (int32 Index = 0; Index < Answers.Num(); ++Index)
	{
		List->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
		[
			Item(FString::Printf(TEXT("answer.%d"), Index), { 0, Index, 0 }, EHoamatUiLook::Card,
				SNew(SBox).MinDesiredHeight(54).VAlign(VAlign_Center).Padding(20, 8)[Words(Answers[Index], Size::Body, C().Text, "Regular", true)],
				Do([this, Index] { Owner->Answer(Index); }))
		];
	}
	// low and in the middle, so that the person stays in view
	return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 48)
	[
		SNew(SBox).WidthOverride(1080)
		[
			Panel(SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(Talk.Speaker, Size::Medium, C().Accent, "Bold", true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 22)[Words(Talk.Line, Size::Menu, C().Text, "Regular", true)]
				+ SVerticalBox::Slot().AutoHeight()[List]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 10, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 34, 0)[SelectHint(T(TEXT("talk.answer")))]
					+ SHorizontalBox::Slot().AutoWidth()[BackHint(T(TEXT("talk.leave")))]
				], FMargin(36, 28, 36, 20))
		]
	];
}
