#include "HoamatCreatorTest.h"

#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "HoamatCharacter.h"
#include "HoamatCreatorItems.h"
#include "HoamatCreatorMode.h"
#include "HoamatCreatorModel.h"
#include "HoamatCreatorSave.h"
#include "HoamatCreatorWidget.h"
#include "HoamatSculpt.h"
#include "Misc/App.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	const TCHAR* TestSlot = TEXT("HoamatCharactersTest");
	constexpr int32 Warmup = 420;

	FString TabOf(const FHoamatEntry& Entry) { return TEXT("tab.") + Entry.Page.ToString(); }

	/** The first entry of a kind that the person in use has */
	const FHoamatEntry* FirstOf(const FHoamatCreatorModel& Model, EHoamatEntry Kind)
	{
		for (const FName& Page : Model.Pages())
		{
			for (const FHoamatEntry* Entry : Model.EntriesOf(Page))
			{
				if (Entry->Kind == Kind && (Kind != EHoamatEntry::Choice || Model.OptionsOf(*Entry).Num() > 1))
				{
					return Entry;
				}
			}
		}
		return nullptr;
	}

	/** Every value belongs to an entry of this person and is within its limits */
	bool Valid(const FHoamatCreatorModel& Model)
	{
		const FHoamatCatalog& Catalog = FHoamatCatalog::Get();
		const FHoamatLook& Look = Model.GetLook();
		const FName Person = Model.PersonId();
		for (const auto& Value : Look.Sliders)
		{
			const FHoamatEntry* Entry = Catalog.Find(Value.Key);
			if (!Entry || !FHoamatCreatorModel::Allowed(Entry->People, Person) || Value.Value < Entry->Min - 0.001f || Value.Value > Entry->Max + 0.001f)
			{
				return false;
			}
		}
		for (const auto& Value : Look.Choices)
		{
			const FHoamatEntry* Entry = Catalog.Find(Value.Key);
			if (!Entry || !FHoamatCreatorModel::Allowed(Entry->People, Person)
				|| !Model.OptionsOf(*Entry).ContainsByPredicate([&Value](const FHoamatOption* O) { return O->Id == Value.Value; }))
			{
				return false;
			}
		}
		return true;
	}

	bool Same(const FHoamatLook& A, const FHoamatLook& B)
	{
		return FHoamatLook::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}
}

TSharedPtr<FHoamatCreatorDriver> FHoamatCreatorDriver::FromCommandLine()
{
	TSharedPtr<FHoamatCreatorDriver> Out = MakeShared<FHoamatCreatorDriver>();
	FParse::Value(FCommandLine::Get(), TEXT("HoamatCreatorTest="), Out->ReportFile);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatCreatorShots="), Out->ShotFolder);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatCreatorSculpt="), Out->SculptFolder);
	if (!Out->SculptFolder.IsEmpty() && Out->ReportFile.IsEmpty())
	{
		Out->ReportFile = Out->SculptFolder / TEXT("sculpt.txt");
	}
	return Out->ReportFile.IsEmpty() && Out->ShotFolder.IsEmpty() ? nullptr : Out;
}

FString FHoamatCreatorDriver::FreshSaveSlot()
{
	UGameplayStatics::DeleteGameInSlot(TestSlot, 0);
	return TestSlot;
}

void FHoamatCreatorDriver::Start(AHoamatCreatorMode& InMode, TSharedRef<FHoamatCreatorModel> InModel, TSharedRef<SHoamatCreatorWidget> InWidget)
{
	Mode = &InMode;
	Model = InModel;
	Widget = InWidget;
	Add([] {}, Warmup);
	if (!ShotFolder.IsEmpty())
	{
		BuildShots();
	}
	else
	{
		if (SculptFolder.IsEmpty())
		{
			BuildTest();
		}
		BuildSculpt();
	}
}

void FHoamatCreatorDriver::Tick()
{
	if (Next >= Steps.Num())
	{
		return;
	}
	if (++Frames < Steps[Next].Wait)
	{
		return;
	}
	Frames = 0;
	const TFunction<void()> Do = Steps[Next++].Do;
	Do();
	if (Next >= Steps.Num())
	{
		Finish();
	}
}

void FHoamatCreatorDriver::Finish()
{
	if (!ReportFile.IsEmpty())
	{
		Report.Add(FString::Printf(TEXT("%d checks failed"), Failed));
		FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
	}
	UGameplayStatics::DeleteGameInSlot(TestSlot, 0);
	FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
}

void FHoamatCreatorDriver::Check(bool bOk, const FString& What)
{
	Failed += bOk ? 0 : 1;
	Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
	UE_LOG(LogTemp, Display, TEXT("CREATOR %s %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
}

FVector2D FHoamatCreatorDriver::CentreOf(const FString& Id)
{
	const TSharedPtr<SWidget> Found = Widget->Find(Id);
	if (!Found)
	{
		Check(false, TEXT("there is a widget ") + Id);
		return FVector2D::ZeroVector;
	}
	const FGeometry& Geometry = Found->GetTickSpaceGeometry();
	return Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5f);
}

void FHoamatCreatorDriver::MouseMove(const FVector2D& To)
{
	FSlateApplication& Slate = FSlateApplication::Get();
	Slate.SetCursorPos(To);
	TSet<FKey> Down = Slate.GetPressedMouseButtons();
	Slate.ProcessMouseMoveEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, To, Cursor, Down, EKeys::Invalid, 0, FModifierKeysState()));
	Cursor = To;
}

/**
 * Offscreen, the windows of the editor's own notifications take clicks anywhere in the lower right corner,
 * although nothing of them is to be seen
 */
static void HideToasts()
{
	TArray<TSharedRef<SWindow>> Windows;
	FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
	for (const TSharedRef<SWindow>& Window : Windows)
	{
		if (Window->GetType() == EWindowType::Notification)
		{
			Window->HideWindow();
		}
	}
}

void FHoamatCreatorDriver::MouseDown(const FVector2D& At, const FKey& Button)
{
	MouseMove(At);
	HideToasts();
	FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, FPointerEvent(FSlateApplication::CursorPointerIndex, At, At,
		{ Button }, Button, 0, FModifierKeysState()));
}

void FHoamatCreatorDriver::MouseUp(const FVector2D& At, const FKey& Button)
{
	MouseMove(At);
	FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At,
		TSet<FKey>(), Button, 0, FModifierKeysState()));
}

void FHoamatCreatorDriver::Wheel(const FVector2D& At, float Delta)
{
	MouseMove(At);
	FSlateApplication::Get().ProcessMouseWheelOrGestureEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At,
		TSet<FKey>(), EKeys::Invalid, Delta, FModifierKeysState()), nullptr);
}

/** Scrolls to the widget, then presses and releases the left button on it in the frames after */
void FHoamatCreatorDriver::Click(const FString& Id)
{
	Add([this, Id] { Widget->ScrollTo(Id); });
	Add([this, Id] { MouseDown(CentreOf(Id)); }, 3);
	Add([this] { MouseUp(Cursor); }, 2);
}

void FHoamatCreatorDriver::Press(const FKey& Key, bool bControl)
{
	const FModifierKeysState Modifiers(false, false, bControl, false, false, false, false, false, false);
	const FKeyEvent Event(Key, Modifiers, 0, false, 0, 0);
	FSlateApplication::Get().ProcessKeyDownEvent(Event);
	FSlateApplication::Get().ProcessKeyUpEvent(Event);
}

void FHoamatCreatorDriver::Analog(const FKey& Key, float Value)
{
	FSlateApplication::Get().ProcessAnalogInputEvent(FAnalogInputEvent(Key, FModifierKeysState(), 0, false, 0, 0, Value));
}

void FHoamatCreatorDriver::BuildTest()
{
	const TSharedPtr<FHoamatCreatorModel> M = Model;
	const FHoamatEntry* Slider = FirstOf(*M, EHoamatEntry::Slider);
	if (!Slider)
	{
		Add([this] { Check(false, TEXT("the catalog has a slider")); });
		return;
	}
	const FString SliderId = TEXT("slider.") + Slider->Id.ToString();
	const float Range = Slider->Max - Slider->Min;
	const auto Value = [M, Slider] { return M->GetSlider(*Slider); };
	const auto SliderAt = [this, SliderId](float At)
	{
		const TSharedPtr<SWidget> Found = Widget->Find(SliderId);
		return Found ? StaticCastSharedPtr<SHoamatSlider>(Found)->ScreenAt(At) : FVector2D::ZeroVector;
	};

	// --- mouse: tabs, sliders, undo, reset
	Click(TabOf(*Slider));
	Add([this, SliderId] { Widget->ScrollTo(SliderId); });
	Add([this, SliderAt] { MouseDown(SliderAt(0.8f)); });
	Add([this] { MouseUp(Cursor); });
	Add([this, Value, Slider, Range]
	{
		Check(FMath::IsNearlyEqual(Value(), Slider->Min + 0.8f * Range, 0.03f * Range), FString::Printf(TEXT("click on a slider sets %.2f"), Value()));
		Check(Model->GetCharacter()->GetLook().Sliders.Contains(Slider->Id), TEXT("the character has the new value"));
	});
	TSharedRef<float> Held = MakeShared<float>(0.f);
	Add([this, Held, Value, SliderAt]
	{
		*Held = Value();
		MouseDown(SliderAt(0.8f));
	}, 60);
	for (const float At : { 0.65f, 0.5f, 0.35f, 0.2f })
	{
		Add([this, SliderAt, At] { MouseMove(SliderAt(At)); }, 2);
	}
	Add([this] { MouseUp(Cursor); });
	Add([this, Value, Slider, Range] { Check(FMath::IsNearlyEqual(Value(), Slider->Min + 0.2f * Range, 0.03f * Range), TEXT("dragging a slider")); });
	Click(TEXT("btn.undo"));
	Add([this, Value, Held] { Check(FMath::IsNearlyEqual(Value(), *Held, 0.001f), TEXT("one undo takes back a whole drag")); });
	Click(TEXT("btn.redo"));
	Add([this, Value, Held] { Check(!FMath::IsNearlyEqual(Value(), *Held, 0.001f), TEXT("redo")); });
	Click(TEXT("reset.") + Slider->Id.ToString());
	Add([this, Value, Slider] { Check(FMath::IsNearlyEqual(Value(), Slider->Default), TEXT("reset of a slider")); });

	// --- keyboard
	Add([this, SliderId] { Widget->FocusItem(SliderId); });
	Add([this] { Press(EKeys::Right); });
	Add([this] { Press(EKeys::Right); });
	Add([this, Value, Slider, SliderId]
	{
		Check(Value() > Slider->Default, TEXT("arrow right raises a slider"));
		Check(Widget->FocusedId() == SliderId, TEXT("arrow keys keep the focus on the slider"));
		Press(EKeys::Down);
	});
	Add([this, SliderId]
	{
		Check(Widget->FocusedId() != SliderId, TEXT("arrow down moves the focus to ") + Widget->FocusedId());
		Press(EKeys::Up);
	});
	Add([this, SliderId]
	{
		Check(Widget->FocusedId() == SliderId, TEXT("arrow up moves it back"));
		Press(EKeys::R);
	});
	Add([this, Value, Slider]
	{
		Check(FMath::IsNearlyEqual(Value(), Slider->Default), TEXT("key R resets the slider"));
		Press(EKeys::Z, true);
	});
	Add([this, Value, Slider] { Check(!FMath::IsNearlyEqual(Value(), Slider->Default), TEXT("Ctrl+Z")); });
	Add([this] { Press(EKeys::Y, true); });
	Add([this, Value, Slider] { Check(FMath::IsNearlyEqual(Value(), Slider->Default), TEXT("Ctrl+Y")); });

	// --- tiles
	if (const FHoamatEntry* Choice = FirstOf(*M, EHoamatEntry::Choice))
	{
		const TArray<const FHoamatOption*> Options = M->OptionsOf(*Choice);
		const FName Other = Options[Options[0]->Id == Choice->DefaultOption ? 1 : 0]->Id;
		Click(TabOf(*Choice));
		Click(TEXT("tile.") + Choice->Id.ToString() + TEXT(".") + Other.ToString());
		Add([this, Choice, Other] { Check(Model->GetCharacter()->GetChoice(Choice->Id) == Other, TEXT("click on a tile")); });
	}
	else
	{
		Add([this] { Note(TEXT("SKIPPED tiles: no choice with two options in the catalog")); });
	}

	// --- colours
	if (const FHoamatEntry* Colour = FirstOf(*M, EHoamatEntry::Colour))
	{
		const FString Id = Colour->Id.ToString();
		Click(TabOf(*Colour));
		Click(TEXT("swatch.") + Id + TEXT(".1"));
		Add([this, Colour] { Check(Model->IsChanged(*Colour), TEXT("click on a colour swatch")); });
		Click(TEXT("custom.") + Id);
		TSharedRef<FLinearColor> Was = MakeShared<FLinearColor>();
		Add([this, Id] { Widget->ScrollTo(TEXT("hsv.") + Id + TEXT(".2")); }, 10);
		Add([this, Id, Was, Colour]
		{
			Widget->ScrollTo(TEXT("hsv.") + Id + TEXT(".0"));
			*Was = Model->GetColour(*Colour);
		});
		for (int32 Channel : { 1, 2, 0 })
		{
			const float To = Channel == 0 ? 0.6f : 0.75f;
			Add([this, Id, Channel] { Widget->ScrollTo(FString::Printf(TEXT("hsv.%s.%d"), *Id, Channel)); });
			Add([this, Id, Channel, To]
			{
				if (const TSharedPtr<SWidget> Found = Widget->Find(FString::Printf(TEXT("hsv.%s.%d"), *Id, Channel)))
				{
					MouseDown(StaticCastSharedPtr<SHoamatSlider>(Found)->ScreenAt(To));
				}
			});
			Add([this] { MouseUp(Cursor); });
		}
		Add([this, Was, Colour] { Check(!Model->GetColour(*Colour).Equals(*Was, 0.01f), TEXT("custom colour: hue, saturation, brightness")); });
	}
	else
	{
		Add([this] { Note(TEXT("SKIPPED colours: no colour entry in the catalog")); });
	}

	// --- random, compare, presets, page and total reset
	TSharedRef<FHoamatLook> Kept = MakeShared<FHoamatLook>();
	Add([this, Kept] { *Kept = Model->GetLook(); }, 60);
	Click(TEXT("btn.random"));
	Add([this, Kept]
	{
		Check(!Same(Model->GetLook(), *Kept), TEXT("random look"));
		Check(Valid(*Model), TEXT("random look stays within the catalog"));
		bool bAll = true;
		const FHoamatLook Before = Model->GetLook();
		for (int32 Seed = 0; Seed < 200; ++Seed)
		{
			Model->Randomise(Seed);
			bAll &= Valid(*Model);
		}
		Check(bAll, TEXT("200 random looks stay within the catalog"));
	});
	Add([this, Kept]
	{
		*Kept = Model->GetLook();
		Press(EKeys::C);
	});
	Add([this, Kept]
	{
		Check(Model->IsComparing() && !Same(Model->GetCharacter()->GetLook(), *Kept), TEXT("compare shows the look from before"));
		Check(Same(Model->GetLook(), *Kept), TEXT("compare keeps the changes"));
		Press(EKeys::C);
	});
	Add([this, Kept] { Check(Same(Model->GetCharacter()->GetLook(), *Kept), TEXT("compare off shows the changes again")); });
	Click(TEXT("btn.reset_all"));
	Add([this] { Check(Model->GetLook().Sliders.Num() + Model->GetLook().Choices.Num() + Model->GetLook().Colours.Num() == 0, TEXT("reset of everything")); });
	Click(TEXT("btn.presets"));
	Click(TEXT("preset.1"));
	Add([this]
	{
		Check(Model->GetLook().Sliders.Num() > 0 && Widget->GetDialog() == EHoamatDialog::None, TEXT("a preset changes the look and closes"));
	});
	Click(TabOf(*Slider));
	Click(TEXT("btn.reset_page"));
	Add([this, Slider]
	{
		bool bDefault = true;
		for (const FHoamatEntry* Entry : Model->EntriesOf(Slider->Page))
		{
			bDefault &= !Model->IsChanged(*Entry);
		}
		Check(bDefault, TEXT("reset of a page"));
	});

	// --- person
	if (M->NumPeople() > 1)
	{
		Click(TEXT("person.") + M->PersonIdOf(1).ToString());
		Add([this]
		{
			Check(Model->GetLook().Person == 1, TEXT("choosing the second person"));
			Check(Valid(*Model), TEXT("no value of the other person is left"));
			bool bHidden = true;
			for (const FHoamatEntry& Entry : FHoamatCatalog::Get().GetEntries())
			{
				if (!FHoamatCreatorModel::Allowed(Entry.People, Model->PersonId()))
				{
					bHidden &= !Widget->Find(TEXT("slider.") + Entry.Id.ToString()) && !Widget->Find(TEXT("reset.") + Entry.Id.ToString());
				}
			}
			Check(bHidden, TEXT("entries of the other person are hidden"));
		}, 20);
		Click(TEXT("person.") + M->PersonIdOf(0).ToString());
		Add([this] { Check(Model->GetLook().Person == 0, TEXT("back to the first person")); }, 20);
	}

	if (M->NumPeople() > 1)
	{
		// the earlier look may be of the other person, the screen has to show that it is the earlier one
		Add([this]
		{
			Model->SetPerson(1);
			Model->SetCompare(true);
		}, 10);
		Add([this]
		{
			Check(Model->ShownPerson() == 0 && Model->GetLook().Person == 1 && Model->GetCharacter()->GetLook().Person == 0,
				TEXT("compare shows the earlier person and keeps the chosen one"));
			Model->SetCompare(false);
		}, 20);
		Add([this]
		{
			Check(Model->ShownPerson() == 1 && Model->GetCharacter()->GetLook().Person == 1, TEXT("after comparing the chosen person is back"));
			Model->SetPerson(0);
		}, 20);
	}

	// --- name, with mouse and keyboard
	Click(TEXT("name"));
	Add([this] { Check(Widget->GetDialog() == EHoamatDialog::Name, TEXT("name dialog")); });
	Add([this]
	{
		for (const TCHAR Letter : FString(TEXT("Sepp")))
		{
			FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false));
		}
	}, 10);
	Add([this] { Press(EKeys::Enter); });
	Add([this] { Check(Model->GetName() == TEXT("Sepp") && Widget->GetDialog() == EHoamatDialog::None, TEXT("typed name: ") + Model->GetName()); });

	// --- save, load, overwrite, delete
	TSharedRef<FHoamatLook> First = MakeShared<FHoamatLook>();
	TSharedRef<FHoamatLook> Second = MakeShared<FHoamatLook>();
	Add([this, First, Slider]
	{
		Model->SetSlider(*Slider, FMath::Lerp(Slider->Min, Slider->Max, 0.9f));
		*First = Model->GetLook();
	});
	Click(TEXT("btn.characters"));
	Click(TEXT("save.new"));
	Add([this] { Check(Model->Saved().Num() == 1 && Model->Saved()[0].Name == TEXT("Sepp"), TEXT("save as new")); });
	Click(TEXT("close"));
	Click(TEXT("btn.random"));
	Add([this, Second] { *Second = Model->GetLook(); });
	Click(TEXT("btn.characters"));
	Click(TEXT("save.new"));
	Add([this]
	{
		Check(Model->Saved().Num() == 2, TEXT("a second character"));
		const UHoamatCreatorSave* File = Cast<UHoamatCreatorSave>(UGameplayStatics::LoadGameFromSlot(TestSlot, 0));
		Check(File && File->Version == UHoamatCreatorSave::CurrentVersion && File->Characters.Num() == 2, TEXT("both are in the file, with a version number"));
	});
	Click(TEXT("save.load.0"));
	Add([this, First]
	{
		Check(Same(Model->GetLook(), *First) && Same(Model->GetCharacter()->GetLook(), *First), TEXT("load"));
		Check(Widget->GetDialog() == EHoamatDialog::None, TEXT("load closes the dialog"));
	});
	Click(TEXT("btn.characters"));
	Click(TEXT("save.over.1"));
	Add([this] { Check(Widget->GetDialog() == EHoamatDialog::Confirm, TEXT("overwrite asks first")); });
	Click(TEXT("confirm.no"));
	Add([this, Second]
	{
		Check(Widget->GetDialog() == EHoamatDialog::Characters && Model->Saved().Num() > 1 && Same(Model->Saved()[1].Look, *Second), TEXT("cancel keeps the saved character"));
	});
	Click(TEXT("save.over.1"));
	Click(TEXT("confirm.yes"));
	Add([this, First] { Check(Model->Saved().Num() > 1 && Same(Model->Saved()[1].Look, *First), TEXT("overwrite after confirming")); });
	Click(TEXT("save.del.1"));
	Add([this] { Check(Widget->GetDialog() == EHoamatDialog::Confirm && Model->Saved().Num() == 2, TEXT("delete asks first")); });
	Click(TEXT("confirm.yes"));
	Add([this] { Check(Model->Saved().Num() == 1, TEXT("delete after confirming")); });
	Click(TEXT("close"));
	Add([this, Slider]
	{
		// a file of another version of the catalog
		UHoamatCreatorSave* File = Cast<UHoamatCreatorSave>(UGameplayStatics::LoadGameFromSlot(TestSlot, 0));
		if (!File || !File->Characters.Num())
		{
			Check(false, TEXT("the save file can be read"));
			return;
		}
		FHoamatSavedCharacter& Old = File->Characters[0];
		Old.Look.Sliders.Add(TEXT("gone_slider"), 0.5f);
		Old.Look.Choices.Add(TEXT("gone_choice"), TEXT("x"));
		Old.Look.Sliders.Add(Slider->Id, 99);
		if (const FHoamatEntry* Choice = FirstOf(*Model, EHoamatEntry::Choice))
		{
			Old.Look.Choices.Add(Choice->Id, TEXT("gone_option"));
		}
		UGameplayStatics::SaveGameToSlot(File, TestSlot, 0);
		FHoamatCreatorModel Fresh;
		Fresh.Init(Model->GetCharacter(), TestSlot);
		const FHoamatLook Before = Model->GetCharacter()->GetLook();
		Check(Fresh.Load(0) && Valid(Fresh) && Fresh.GetSlider(*Slider) == Slider->Max, TEXT("unknown ids are ignored and values clamped on load"));
		Model->GetCharacter()->SetLook(Before);
	});

	// --- gamepad
	Add([this] { Widget->FocusItem(TEXT("tab.") + Widget->GetPage().ToString()); });
	TSharedRef<FName> Page = MakeShared<FName>();
	Add([this, Page]
	{
		*Page = Widget->GetPage();
		Press(EKeys::Gamepad_RightShoulder);
	});
	Add([this, Page]
	{
		Check(Widget->GetPage() != *Page, TEXT("RB goes to the next page"));
		Press(EKeys::Gamepad_LeftShoulder);
	}, 10);
	Add([this, Page]
	{
		Check(Widget->GetPage() == *Page, TEXT("LB goes back"));
		Widget->FocusItem(TEXT("tab.") + Model->Pages()[0].ToString());
	}, 10);
	Add([this] { Press(EKeys::Gamepad_DPad_Down); });
	Add([this]
	{
		Check(Widget->FocusedId() == TEXT("tab.") + Model->Pages()[1].ToString(), TEXT("D-pad down over the tabs: ") + Widget->FocusedId());
		Press(EKeys::Gamepad_FaceButton_Bottom);
	});
	Add([this] { Check(Widget->GetPage() == Model->Pages()[1], TEXT("A opens a page")); }, 10);
	Add([this] { Press(EKeys::Gamepad_DPad_Right); });
	Add([this]
	{
		Check(!Widget->FocusedId().StartsWith(TEXT("tab.")), TEXT("D-pad right goes into the page: ") + Widget->FocusedId());
		Press(EKeys::Gamepad_FaceButton_Right);
	});
	Add([this] { Check(Widget->FocusedId().StartsWith(TEXT("tab.")), TEXT("B goes back to the tabs")); });
	// every item of every page can be reached with the D-pad alone
	for (const FName& Id : M->Pages())
	{
		Add([this, Id] { Widget->SetPage(Id); });
		Add([this, Id]
		{
			TArray<FString> Seen;
			TArray<TSharedPtr<SWidget>> Open = { Widget->Find(TEXT("tab.") + Id.ToString()) };
			for (int32 At = 0; At < Open.Num(); ++At)
			{
				for (const EUINavigation Direction : { EUINavigation::Up, EUINavigation::Down, EUINavigation::Left, EUINavigation::Right })
				{
					// sliders take left and right for themselves
					const bool bSlider = Open[At]->GetType() == TEXT("SHoamatSlider");
					if (bSlider && (Direction == EUINavigation::Left || Direction == EUINavigation::Right))
					{
						continue;
					}
					const TSharedPtr<SWidget> To = Widget->Neighbour(Open[At].Get(), Direction);
					if (To)
					{
						Open.AddUnique(To);
					}
				}
			}
			TArray<FString> Missed;
			for (const FString& Item : Widget->Ids())
			{
				const TSharedPtr<SWidget> Found = Widget->Find(Item);
				// other tabs are reached over the tab column, the reset of a slider by its key
				if (Found->SupportsKeyboardFocus() && !Open.Contains(Found))
				{
					Missed.Add(Item);
				}
			}
			Check(Missed.IsEmpty(), FString::Printf(TEXT("page %s: everything reachable %s"), *Id.ToString(), *FString::Join(Missed, TEXT(" "))));
		}, 10);
	}
	Add([this, Slider, SliderId]
	{
		Widget->SetPage(Slider->Page);
	});
	Add([this, SliderId] { Widget->FocusItem(SliderId); }, 10);
	Add([this, Slider]
	{
		Model->Reset(*Slider);
		Press(EKeys::Gamepad_DPad_Right);
	});
	Add([this, Value, Slider]
	{
		Check(Value() > Slider->Default, TEXT("D-pad moves a slider"));
		Press(EKeys::Gamepad_FaceButton_Left);
	}, 60);
	Add([this, Value, Slider] { Check(FMath::IsNearlyEqual(Value(), Slider->Default), TEXT("X resets it")); });
	Add([this] { Analog(EKeys::Gamepad_LeftX, -0.9f); });
	Add([this] { Analog(EKeys::Gamepad_LeftX, 0); });
	Add([this, Value, Slider] { Check(Value() < Slider->Default, TEXT("the left stick moves it too")); }, 30);
	TSharedRef<FHoamatLook> Before = MakeShared<FHoamatLook>();
	Add([this, Before]
	{
		*Before = Model->GetLook();
		Press(EKeys::Gamepad_FaceButton_Top);
	});
	Add([this, Before]
	{
		Check(!Same(*Before, Model->GetLook()), TEXT("Y gives a random look"));
		Press(EKeys::Gamepad_LeftThumbstick);
	});
	Add([this, Before]
	{
		Check(Same(*Before, Model->GetLook()), TEXT("L3 undoes it"));
		Press(EKeys::Gamepad_Special_Right);
	});
	Add([this]
	{
		Check(Widget->GetDialog() == EHoamatDialog::Characters, TEXT("Menu opens save and load"));
		for (int32 Time = 0; Time < 12; ++Time)
		{
			Press(EKeys::Gamepad_DPad_Down);
		}
	}, 10);
	Add([this]
	{
		Check(Widget->FocusedId() == TEXT("close"), TEXT("the focus stays in the dialog: ") + Widget->FocusedId());
		Press(EKeys::Gamepad_FaceButton_Right);
	});
	Add([this] { Check(Widget->GetDialog() == EHoamatDialog::None, TEXT("B closes a dialog")); });
	Add([this] { Widget->FocusItem(TEXT("name")); }, 10);
	Add([this] { Press(EKeys::Gamepad_FaceButton_Bottom); });
	Add([this]
	{
		Check(Widget->FocusedId() == TEXT("key.a"), TEXT("name dialog by gamepad starts on the letters: ") + Widget->FocusedId());
		Model->SetName(TEXT(""));
	}, 10);
	Add([this] { Widget->Open(EHoamatDialog::Name); });
	Add([this] { Press(EKeys::Gamepad_FaceButton_Bottom); }, 10);
	Add([this] { Press(EKeys::Gamepad_DPad_Right); });
	Add([this] { Press(EKeys::Gamepad_FaceButton_Bottom); });
	Add([this] { Widget->FocusItem(TEXT("name.ok")); });
	Add([this] { Press(EKeys::Gamepad_FaceButton_Bottom); });
	Add([this] { Check(Model->GetName() == TEXT("Ab"), TEXT("name typed with the gamepad: ") + Model->GetName()); }, 10);

	// --- turning and zooming
	TSharedRef<float> Turned = MakeShared<float>(0.f);
	const auto Free = [this]
	{
		const FGeometry& Geometry = Widget->GetTickSpaceGeometry();
		return Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(0.93, 0.45));
	};
	Add([this, Turned, Free]
	{
		*Turned = Mode->GetTurn();
		MouseDown(Free());
	}, 10);
	Add([this] { MouseMove(Cursor + FVector2D(100, 0)); });
	Add([this] { MouseUp(Cursor); });
	Add([this, Turned]
	{
		Check(FMath::Abs(Mode->GetTurn() - *Turned) > 20, FString::Printf(TEXT("dragging turns the character by %.0f degrees"), Mode->GetTurn() - *Turned));
		*Turned = Mode->GetTurn();
	});
	TSharedRef<float> Zoomed = MakeShared<float>(1.f);
	Add([this, Zoomed, Free]
	{
		*Zoomed = Mode->GetZoom();
		Wheel(Free(), 2);
	});
	Add([this, Zoomed] { Check(Mode->GetZoom() > *Zoomed, TEXT("the wheel zooms")); });
	Add([this, Turned] { *Turned = Mode->GetTurn(); Analog(EKeys::Gamepad_RightX, 0.9f); });
	Add([this] { Analog(EKeys::Gamepad_RightX, 0); }, 20);
	Add([this, Turned] { Check(Mode->GetTurn() != *Turned, TEXT("the right stick turns")); });

	// --- camera delegate, language, size
	TSharedRef<FName> Told = MakeShared<FName>();
	Add([this, Told, Slider, SliderId]
	{
		AHoamatCreatorMode::OnView().AddLambda([Told](FName View, float) { *Told = View; });
		Widget->SetPage(Slider->Page);
	});
	Add([this, SliderId] { Widget->FocusItem(TEXT("tab.") + Widget->GetPage().ToString()); Widget->FocusItem(SliderId); }, 10);
	Add([this] { Press(EKeys::Right); });
	Add([this, Told, Slider]
	{
		// the view is only reported when it changes
		Check(*Told == Slider->View || Told->IsNone(), TEXT("view reported: ") + Told->ToString());
	}, 10);
	Click(TEXT("btn.settings"));
	Click(TEXT("lang.de"));
	Add([this] { Check(Model->T(TEXT("undo")) == TEXT("Rückgängig"), TEXT("German")); }, 10);
	Click(TEXT("lang.it"));
	Add([this] { Check(Model->T(TEXT("undo")) == TEXT("Annulla"), TEXT("Italian")); }, 10);
	Click(TEXT("scale.3"));
	Add([this] { Check(Model->GetUiScale() > 1.2f, TEXT("interface size")); }, 10);
	Click(TEXT("scale.1"));
	Click(TEXT("lang.en"));
	Click(TEXT("close"));
	Add([this]
	{
		Check(Widget->GetDialog() == EHoamatDialog::None, TEXT("settings closed"));
		AHoamatCreatorMode::OnView().Clear();
	});
}

void FHoamatCreatorDriver::BuildSculpt()
{
	const auto Area = [this]() -> SHoamatSculptArea& { return Widget->GetSculptArea(); };
	const auto Entry = [](const TCHAR* Id) { return FHoamatCatalog::Get().Find(Id); };
	const auto Value = [this, Entry](const TCHAR* Id, bool bRight = false) { return Model->GetSide(*Entry(Id), bRight); };
	const auto Take = [this](const FString& Name)
	{
		if (!SculptFolder.IsEmpty())
		{
			Add([this, Name] { FScreenshotRequest::RequestScreenshot(SculptFolder / Name + TEXT(".png"), true, false); }, 40);
			Add([] {}, 6);
		}
	};
	/** The screen place of a bone, Over pixels of the viewport further up on the screen */
	const auto At = [this, Area](const TCHAR* Bone, FVector2D Over = FVector2D::ZeroVector)
	{
		FVector2D Pixel = FVector2D::ZeroVector;
		Check(Area().GetSculptor().ScreenOfBone(Bone, Pixel), FString::Printf(TEXT("%s is on the screen"), Bone));
		return Area().ToScreen(Pixel + Over);
	};
	const auto Hover = [this, Area, At](const TCHAR* Bone, const TCHAR* Region)
	{
		Add([this, At, Bone] { MouseMove(At(Bone)); }, 3);
		Add([this, Area, Region]
		{
			const FHoamatSculptor::FHit Hit = Area().GetHover();
			const FName Found = Area().GetSculptor().RegionOf(Hit);
			UE_LOG(LogTemp, Display, TEXT("Creator: hover %s, mesh %d, triangle %d, %.1f cm away"), *Found.ToString(), Hit.Mesh, Hit.Triangle, Hit.Distance);
			Check(Found == Region, FString::Printf(TEXT("hover finds %s (got %s, %.2f ms)"), Region, *Found.ToString(), Area().GetSculptor().LastPickMs));
			const float Stretch = Area().GetSculptor().Stretch();
			Check(Stretch < 4, FString::Printf(TEXT("the skin under the mouse is where it is drawn: longest edge grew %.1f cm"), Stretch));
		}, 3);
	};

	// one drag as a player does it, with the time each frame of it takes
	TSharedRef<TArray<float>> Times = MakeShared<TArray<float>>();
	TSharedRef<FVector2D> From = MakeShared<FVector2D>();
	const auto Drag = [this, From, Times, Take](TFunction<FVector2D()> Start, TFunction<FVector2D()> By, const FString& Name)
	{
		Add([this, From, Start] { *From = Start(); MouseMove(*From); }, 6);
		Take(Name + TEXT("_1_before"));
		Add([this, From] { MouseDown(*From); }, 2);
		constexpr int32 Count = 30;
		for (int32 Step = 1; Step <= Count; ++Step)
		{
			Add([this, From, By, Times, Step]
			{
				MouseMove(*From + By() * (float(Step) / Count));
				Times->Add(FApp::GetDeltaTime() * 1000);
			}, 1);
			if (Step == Count / 2)
			{
				Take(Name + TEXT("_2_during"));
			}
		}
		Add([this] { MouseUp(Cursor); }, 3);
		Take(Name + TEXT("_3_after"));
	};

	Add([this]
	{
		Model->ResetAll();
		Model->SetSymmetric(true);
		Widget->SetPage(TEXT("skin"));
		Widget->SetPage(TEXT("face"));
	}, 10);
	Add([] {}, 150);

	// --- from the front: the tip of the nose up
	Hover(TEXT("FACIAL_C_12IPV_NoseTip2"), TEXT("nose_tip"));
	Take(TEXT("hover_nose"));
	Drag([At] { return At(TEXT("FACIAL_C_12IPV_NoseTip2")); }, [] { return FVector2D(0, -30); }, TEXT("front_nose"));
	Add([this, Value]
	{
		Check(Value(TEXT("face_nose_tip_up")) > 0.2f, FString::Printf(TEXT("dragging the nose tip up from the front: tip up %.2f, forward %.2f"),
			Value(TEXT("face_nose_tip_up")), Value(TEXT("face_nose_tip"))));
		Check(Widget->GetPage() == TEXT("face"), TEXT("the panel shows the page of the dragged slider"));
		Model->Undo();
	});
	Add([this, Value]
	{
		Check(FMath::IsNearlyZero(Value(TEXT("face_nose_tip_up"))) && FMath::IsNearlyZero(Value(TEXT("face_nose_tip"))),
			TEXT("one undo takes the whole drag back"));
	});

	// --- the belly and the empty space
	Add([this] { Widget->SetPage(TEXT("body")); }, 10);
	Add([] {}, 150);
	Hover(TEXT("spine_02"), TEXT("belly"));
	Take(TEXT("hover_belly"));
	Drag([At] { return At(TEXT("spine_02")); }, [] { return FVector2D(0, -110); }, TEXT("front_belly"));
	Add([this, Value]
	{
		Check(Value(TEXT("body_belly")) > 0.2f, FString::Printf(TEXT("dragging the belly up makes it grow: %.2f"), Value(TEXT("body_belly"))));
		Model->Undo();
	});
	Drag([At] { return At(TEXT("upperarm_l"), FVector2D(8, 40)); }, [] { return FVector2D(60, 0); }, TEXT("front_arm"));
	Add([this, Value]
	{
		Check(Value(TEXT("body_arms")) > 0.1f, FString::Printf(TEXT("dragging an arm outward makes it thicker: %.2f"), Value(TEXT("body_arms"))));
		Model->Undo();
	});

	// --- one side only
	Add([this] { Widget->SetPage(TEXT("face")); }, 10);
	Add([this] { Model->SetSymmetric(false); }, 320);
	Hover(TEXT("FACIAL_L_LipCorner1"), TEXT("mouth_corner"));
	Drag([At] { return At(TEXT("FACIAL_L_LipCorner1")); }, [] { return FVector2D(0, -30); }, TEXT("front_corner"));
	Add([this, Value]
	{
		const float Left = Value(TEXT("face_mouth_corners"));
		const float Right = Value(TEXT("face_mouth_corners"), true);
		Check(Left > 0.2f && FMath::IsNearlyZero(Right), FString::Printf(TEXT("symmetry off: left corner %.2f, right %.2f"), Left, Right));
		Model->Undo();
		Model->SetSymmetric(true);
	}, 6);

	// --- from the side: the person is turned with the right button, then the nose tip forward
	TSharedRef<float> Turned = MakeShared<float>(0.f);
	Add([this, Turned]
	{
		const FGeometry& Geometry = Widget->GetTickSpaceGeometry();
		*Turned = Mode->GetTurn();
		MouseDown(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(0.93, 0.45)), EKeys::RightMouseButton);
	}, 10);
	Add([this] { MouseMove(Cursor - FVector2D(200, 0)); });
	Add([this] { MouseUp(Cursor, EKeys::RightMouseButton); });
	Add([this, Turned] { Check(FMath::Abs(Mode->GetTurn() - *Turned) > 60, FString::Printf(TEXT("the right button turns, by %.0f degrees"), Mode->GetTurn() - *Turned)); });
	Add([] {}, 150);
	Hover(TEXT("FACIAL_C_12IPV_NoseTip2"), TEXT("nose_tip"));
	Drag([At] { return At(TEXT("FACIAL_C_12IPV_NoseTip2")); }, [At]
	{
		// forward is where the nose is seen from the head
		const float Way = FMath::Sign(At(TEXT("FACIAL_C_12IPV_NoseTip2")).X - At(TEXT("head")).X);
		return FVector2D(Way * 25, 0);
	}, TEXT("side_nose"));
	Add([this, Value]
	{
		Check(Value(TEXT("face_nose_tip")) + Value(TEXT("face_nose_size")) > 0.2f, FString::Printf(
			TEXT("dragging the nose tip forward from the side: forward %.2f, size %.2f, up %.2f"), Value(TEXT("face_nose_tip")),
			Value(TEXT("face_nose_size")), Value(TEXT("face_nose_tip_up"))));
		Model->Undo();
	});
	Add([this, Value] { Check(FMath::IsNearlyZero(Value(TEXT("face_nose_tip"))), TEXT("one undo takes it back")); });

	Add([this, Times]
	{
		float Sum = 0;
		float Longest = 0;
		int32 Slow = 0;
		for (const float Frame : *Times)
		{
			Sum += Frame;
			Longest = FMath::Max(Longest, Frame);
			Slow += Frame > 16.7f;
		}
		Note(FString::Printf(TEXT("frames while dragging: %d, mean %.1f ms, longest %.1f ms, %d over 16.7 ms"), Times->Num(),
			Sum / FMath::Max(Times->Num(), 1), Longest, Slow));
		Model->ResetAll();
	});
}

void FHoamatCreatorDriver::BuildShots()
{
	const auto Take = [this](const FString& Name)
	{
		Add([this, Name] { FScreenshotRequest::RequestScreenshot(ShotFolder / Name + TEXT(".png"), true, false); }, 75);
		Add([] {}, 8);
	};
	const TSharedPtr<FHoamatCreatorModel> M = Model;

	for (const FName& Page : M->Pages())
	{
		Add([this, Page]
		{
			Widget->SetPage(Page);
		});
		Add([this, Page] { Widget->FocusItem(TEXT("tab.") + Page.ToString()); }, 10);
		Add([this] { Press(EKeys::Right); }, 10);
		Take(TEXT("page_") + Page.ToString());
	}
	if (const FHoamatEntry* Colour = FirstOf(*M, EHoamatEntry::Colour))
	{
		Click(TabOf(*Colour));
		Click(TEXT("custom.") + Colour->Id.ToString());
		Add([this, Colour] { Widget->FocusItem(FString::Printf(TEXT("hsv.%s.2"), *Colour->Id.ToString())); }, 10);
		Take(TEXT("colour_picker"));
	}
	if (const FHoamatEntry* Slider = FirstOf(*M, EHoamatEntry::Slider))
	{
		Add([this, Slider] { Widget->SetPage(TEXT("face")); });
		Take(TEXT("face"));
	}
	// every preset on both people, and some people by chance, whole and close
	for (int32 Person = 0; Person < M->NumPeople(); ++Person)
	{
		for (int32 Index = 0; Index < M->NumPresets() + 4; ++Index)
		{
			Add([this, Person, Index]
			{
				Model->SetPerson(Person);
				if (Index < Model->NumPresets()) { Model->ApplyPreset(Index); }
				else { Model->Randomise(100 + Index); }
				Widget->SetPage(TEXT("body"));
				Widget->FocusItem(TEXT("tab.body"));
			});
			Take(FString::Printf(TEXT("look_%d_%02d_full"), Person, Index));
			Add([this] { Widget->SetPage(TEXT("face")); Widget->FocusItem(TEXT("tab.face")); });
			Add([this] { Press(EKeys::Right); }, 10);
			Take(FString::Printf(TEXT("look_%d_%02d_face"), Person, Index));
		}
	}
	Add([this] { Model->SetPerson(1); Model->Randomise(7); Widget->SetPage(TEXT("body")); });
	Add([this] { Widget->FocusItem(TEXT("tab.body")); }, 10);
	Take(TEXT("woman_body"));
	Add([this] { Press(EKeys::C); });
	Take(TEXT("compare"));
	Add([this] { Press(EKeys::C); });
	Add([this] { Model->SetName(TEXT("Sepp Gruber")); Model->SaveAsNew(); Model->SetPerson(0); Model->SetName(TEXT("Maria")); Model->SaveAsNew(); });
	Add([this] { Widget->Open(EHoamatDialog::Presets); });
	Take(TEXT("dialog_presets"));
	Add([this] { Press(EKeys::Escape); });
	Add([this] { Widget->Open(EHoamatDialog::Characters); });
	Take(TEXT("dialog_characters"));
	Click(TEXT("save.del.0"));
	Take(TEXT("dialog_confirm"));
	Add([this] { Press(EKeys::Escape); });
	Add([this] { Press(EKeys::Escape); });
	Add([this] { Widget->Open(EHoamatDialog::Name); });
	Take(TEXT("dialog_name"));
	Add([this] { Press(EKeys::Escape); });
	Add([this] { Widget->Open(EHoamatDialog::Settings); });
	Take(TEXT("dialog_settings"));
	Add([this] { Press(EKeys::Escape); });
	for (const TCHAR* Language : { TEXT("de"), TEXT("it") })
	{
		Add([this, Language] { Model->SetLanguage(Language); Model->SetPerson(0); Widget->SetPage(TEXT("hair")); Widget->SetPage(TEXT("body")); });
		// a gamepad press shows the gamepad hints
		Add([this] { Press(EKeys::Gamepad_DPad_Down); }, 10);
		Take(FString(TEXT("language_")) + Language);
	}
	Add([this] { Model->SetLanguage(TEXT("de")); Model->SetUiScale(1.3f); });
	Take(TEXT("large_de"));
}
