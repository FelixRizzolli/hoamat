#include "HoamatUiRoot.h"

#include "Engine/Console.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HoamatProgress.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatSettings.h"
#include "HoamatUiConfig.h"
#include "HoamatUiKeys.h"
#include "HoamatUiLog.h"
#include "HoamatUiPictures.h"
#include "HoamatUiSound.h"
#include "HoamatUiText.h"
#include "Kismet/GameplayStatics.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** The picture the sizes are made for. Narrower ones make everything smaller. */
	constexpr float DesignHeight = 1080;
	constexpr float NarrowestWidth = 1440;
	constexpr float FadeSeconds = 0.14f;
	constexpr float BlackOutSeconds = 0.4f;
	constexpr float BlackInSeconds = 0.6f;
	/** A line on the black can be read for at least so long */
	constexpr float BlackReadSeconds = 1.5f;
	/** Whoever asked for the black has forgotten it */
	constexpr float BlackLongestSeconds = 60;
	/** Over the questions too */
	constexpr int32 BlackOrder = 1000;
	/** The light on the peaks of the title */
	constexpr float DuskDelay = 0.4f;
	constexpr float DuskSeconds = 7;
	/** A stick counts as used from here */
	constexpr float StickUsed = 0.5f;

	/** Something small to click that never has the focus, such as a tab or a hint */
	class SHoamatLink : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SHoamatLink) {}
			SLATE_EVENT(FSimpleDelegate, OnClick)
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			OnClick = Args._OnClick;
			ChildSlot[Args._Content.Widget];
		}
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			return OnClick.IsBound() && Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			if (!OnClick.IsBound() || Event.GetEffectingButton() != EKeys::LeftMouseButton)
			{
				return FReply::Unhandled();
			}
			const TSharedRef<SWidget> Self = AsShared();
			const FSimpleDelegate Do = OnClick;
			Do.Execute();
			return FReply::Handled();
		}
		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			return OnClick.IsBound() ? FCursorReply::Cursor(EMouseCursor::Hand) : FCursorReply::Unhandled();
		}

	private:
		FSimpleDelegate OnClick;
	};
}

void SHoamatUiRoot::Construct(const FArguments& Args, UHoamatUiSubsystem* InOwner)
{
	Owner = InOwner;
	NewPlace = FHoamatUiConfig::Get().StartPlaces.IsEmpty() ? NAME_None : FHoamatUiConfig::Get().StartPlaces[0];
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SDPIScaler).DPIScale_Lambda([this] { return Scale(); })
		[
			SAssignNew(Layers, SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SHoamatPaint).Live(true).OnDraw_Lambda([this](FHoamatPainter& P) { DrawHud(P); })
			]
		]
	];
	AddHud();
	Layers->AddSlot()
	[
		SAssignNew(Content, SBox)
	];
	AddBlack();
}

// --- black

void SHoamatUiRoot::AddBlack()
{
	Layers->AddSlot(BlackOrder)
	[
		SNew(SOverlay).Visibility_Lambda([this] { return Black > 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		+ SOverlay::Slot()
		[
			SNew(SHoamatPaint).Live(true).OnDraw_Lambda([this](FHoamatPainter& P) { P.Box(FVector2f(0), P.Size, FLinearColor(0, 0, 0, Black), false); })
		]
		+ SOverlay::Slot().VAlign(VAlign_Center).Padding(160, 0)
		[
			SNew(STextBlock).Text_Lambda([this] { return BlackLine; }).Font(HoamatUi::Font(HoamatUi::Size::Heading, "Light")).AutoWrapText(true).Justification(ETextJustify::Center)
			.ColorAndOpacity_Lambda([this] { return FSlateColor(C().Text.CopyWithNewOpacity(Black)); })
		]
	];
}

void SHoamatUiRoot::ShowBlack(const FText& Line, bool bAtOnce)
{
	BlackLine = Line;
	bBlackWanted = true;
	bBlackUnread = !Line.IsEmpty();
	BlackSeconds = 0;
	Black = bAtOnce ? 1 : Black;
}

void SHoamatUiRoot::DropBlack()
{
	bBlackWanted = bBlackUnread = false;
	Black = 0;
}

void SHoamatUiRoot::MoveBlack(float Delta)
{
	if (!bBlackWanted && !bBlackUnread)
	{
		Black = FMath::Max(0.f, Black - Delta / BlackInSeconds);
		return;
	}
	Black = FMath::Min(1.f, Black + Delta / BlackOutSeconds);
	BlackSeconds += Black >= 1 ? Delta : 0;
	bBlackUnread &= BlackSeconds < BlackReadSeconds;
	if (BlackSeconds > BlackLongestSeconds)
	{
		UE_LOG(LogHoamatUi, Warning, TEXT("The picture was black for %.0f s and nobody called HideBlack"), BlackSeconds);
		bBlackWanted = false;
	}
}

// --- the frame

UHoamatSettingsSubsystem* SHoamatUiRoot::Settings() const
{
	return UHoamatSettingsSubsystem::Get(Owner);
}

UHoamatSaveSubsystem* SHoamatUiRoot::Saves() const
{
	return UHoamatSaveSubsystem::Get(Owner);
}

UHoamatProgressSubsystem* SHoamatUiRoot::Progress() const
{
	return UHoamatProgressSubsystem::Get(Owner);
}

bool SHoamatUiRoot::IsWalking() const
{
	return InGame() && Owner->GetDrive().bPlaying && !Owner->GetDrive().Vehicle;
}

bool SHoamatUiRoot::InGame() const
{
	return !Owner->IsTitle();
}

float SHoamatUiRoot::Scale() const
{
	// the size of this widget is in pixels only outside the scaler
	const FVector2D Size = GetTickSpaceGeometry().GetLocalSize();
	const float Fit = Size.X > 0 ? FMath::Min(Size.Y / DesignHeight, Size.X / NarrowestWidth) : 1;
	return FMath::Max(0.2f, Fit * (Settings() ? Settings()->GetNumber(TEXT("ui_scale")) : 1));
}

bool SHoamatUiRoot::IsStill() const
{
	return Settings() && Settings()->IsOn(TEXT("reduce_motion"));
}

void SHoamatUiRoot::Tick(const FGeometry& Geometry, const double InNow, const float Delta)
{
	SCompoundWidget::Tick(Geometry, InNow, Delta);
	const float Step = FMath::Min(Delta, 0.1f);
	Now += Step;
	const FVector2D Size = Geometry.GetLocalSize() / Scale();
	if (!Size.Equals(Virtual, 1))
	{
		Virtual = Size;
		Refresh();
	}
	const bool bStill = IsStill();
	Fade = bStill ? 1 : FMath::Min(1.f, Fade + Step / FadeSeconds);
	Content->SetRenderOpacity(bPhotoHidden ? 0 : Fade);
	Dusk = bStill ? 1 : FMath::Clamp(float(Now - DuskDelay) / DuskSeconds, Dusk, 1.f);
	Flash = FMath::Max(0.f, Flash - Step * 2.5f);
	MoveBlack(Step);
	WatchDrive(Step);
	if (Screen == EHoamatScreen::Map && !Question)
	{
		MoveMap(Step);
	}
	if (Screen == EHoamatScreen::Photo && !Question)
	{
		MovePhoto(Step);
	}
	if (ScrollAgain > 0)
	{
		// texts that wrap get their height only when they are seen for the first time
		--ScrollAgain;
		if (const TSharedPtr<SHoamatUiItem> Item = Find(FocusId))
		{
			ScrollTo(Item.ToSharedRef());
		}
	}
	if (bRefresh)
	{
		Rebuild();
	}
	else if (Screen != EHoamatScreen::None)
	{
		// the game viewport takes the focus back now and then, and a click beside the items gives it to this
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetUserFocusedWidget(0);
		const TSharedPtr<SHoamatUiItem> Item = Find(FocusId) ? Find(FocusId) : FirstFocus();
		if (!Focused || Focused->GetType() == TEXT("SViewport") || (Item && Focused.Get() == this))
		{
			Focus(Item);
		}
	}
}

void SHoamatUiRoot::Open(EHoamatScreen To, bool bReplace)
{
	const EHoamatScreen Old = Screen;
	if (Old == EHoamatScreen::Photo && To != Old)
	{
		EndPhoto();
	}
	if (Old == EHoamatScreen::Settings && Settings() && Settings()->IsDisplayPending())
	{
		Settings()->RevertDisplay();
	}
	Remembered.Add(Old, FocusId);
	if (bReplace)
	{
		Before.Reset();
		Remembered.Reset();
	}
	else if (To != Old)
	{
		Before.Add(Old);
	}
	CloseQuestion();
	Listening = NAME_None;
	Screen = To;
	FocusId.Reset();
	Fade = 0;
	Sticks.Reset();
	Held.Reset();
	SlotName.Reset();

	APlayerController* Player = Owner->Player();
	const bool bMenu = To != EHoamatScreen::None;
	// the character creator sets mouse and focus for its own screens
	if (Player && !Owner->IsCreator())
	{
		if (bMenu)
		{
			Player->FlushPressedKeys();
			// without a widget: it would get the focus later and take it from the item that has it by then
			Player->SetInputMode(FInputModeUIOnly());
		}
		else
		{
			Player->SetInputMode(FInputModeGameOnly());
		}
		Player->SetShowMouseCursor(bMenu && To != EHoamatScreen::Loading);
		if (InGame() && To != EHoamatScreen::Loading)
		{
			UGameplayStatics::SetGamePaused(Player, bMenu && To != EHoamatScreen::Talk);
		}
	}
	if (To == EHoamatScreen::Help && Old != To)
	{
		bHelpFoot = IsWalking();
	}
	if (To == EHoamatScreen::Photo)
	{
		StartPhoto();
	}
	if (To == EHoamatScreen::Garage || To == EHoamatScreen::Loading)
	{
		Remembered.Remove(To);
	}
	Rebuild();
}

void SHoamatUiRoot::CloseAll()
{
	Open(EHoamatScreen::None, true);
}

void SHoamatUiRoot::Back()
{
	Sound(TEXT("back"));
	if (Question)
	{
		if (bAskedKeep)
		{
			Settings()->RevertDisplay();
		}
		CloseQuestion();
		return;
	}
	switch (Screen)
	{
	case EHoamatScreen::None:
		Open(EHoamatScreen::Pause);
		return;
	case EHoamatScreen::Title:
		AskLeave(true);
		return;
	case EHoamatScreen::Loading:
	case EHoamatScreen::End:
		return;
	case EHoamatScreen::Talk:
		Owner->Answer(INDEX_NONE);
		return;
	default:
		break;
	}
	const EHoamatScreen To = Before.IsEmpty() ? (InGame() ? EHoamatScreen::None : EHoamatScreen::Title) : Before.Pop();
	if (To == EHoamatScreen::None)
	{
		CloseAll();
		return;
	}
	const TArray<EHoamatScreen> Rest = Before;
	Open(To);
	Before = Rest;
}

void SHoamatUiRoot::Rebuild()
{
	bRefresh = false;
	FString Wanted = !FocusId.IsEmpty() ? FocusId : Remembered.FindRef(Screen);
	Items.Reset();
	AboutBox.Reset();
	SlotBox.Reset();
	TargetBox.Reset();
	TSharedPtr<SWidget> Built;
	switch (Screen)
	{
	case EHoamatScreen::None: break;
	case EHoamatScreen::Title: Built = BuildTitle(); break;
	case EHoamatScreen::Load: Built = BuildSlots(false); break;
	case EHoamatScreen::Save: Built = BuildSlots(true); break;
	case EHoamatScreen::NewGame: Built = BuildNewGame(); break;
	case EHoamatScreen::Pause: Built = BuildPause(); break;
	case EHoamatScreen::Settings: Built = BuildSettings(); break;
	case EHoamatScreen::Map: Built = BuildMap(); break;
	case EHoamatScreen::Garage: Built = BuildGarage(); break;
	case EHoamatScreen::Notebook: Built = BuildNotebook(); break;
	case EHoamatScreen::Photo: Built = BuildPhoto(); break;
	case EHoamatScreen::Help: Built = BuildHelp(); break;
	case EHoamatScreen::Credits: Built = BuildCredits(); break;
	case EHoamatScreen::Loading: Built = BuildLoading(); break;
	case EHoamatScreen::End: Built = BuildEnd(); break;
	case EHoamatScreen::Talk: Built = BuildTalk(); break;
	}
	if (Wanted.IsEmpty())
	{
		// a page may ask for another item than its first one
		Wanted = FocusId;
	}
	Content->SetContent(Built ? Built.ToSharedRef() : SNullWidget::NullWidget);
	// a screen takes all clicks, the driving display none
	SetVisibility(Screen == EHoamatScreen::None ? EVisibility::HitTestInvisible : EVisibility::Visible);
	if (Screen == EHoamatScreen::None)
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
		return;
	}
	if (!Question)
	{
		const TSharedPtr<SHoamatUiItem> Old = Wanted.IsEmpty() ? nullptr : Find(Wanted);
		Focus(Old ? Old : FirstFocus());
	}
}

// --- focus

TSharedPtr<SHoamatUiItem> SHoamatUiRoot::Find(const FString& Id) const
{
	for (const TArray<TWeakPtr<SHoamatUiItem>>* List : { &QuestionItems, &Items })
	{
		for (const TWeakPtr<SHoamatUiItem>& Weak : *List)
		{
			const TSharedPtr<SHoamatUiItem> Found = Weak.Pin();
			if (Found && Found->GetId() == Id)
			{
				return Found;
			}
		}
	}
	return nullptr;
}

TArray<FString> SHoamatUiRoot::ItemIds() const
{
	TArray<FString> Out;
	for (const TWeakPtr<SHoamatUiItem>& Weak : Question ? QuestionItems : Items)
	{
		if (const TSharedPtr<SHoamatUiItem> Found = Weak.Pin())
		{
			Out.Add(Found->GetId());
		}
	}
	return Out;
}

void SHoamatUiRoot::FocusItem(const FString& Id)
{
	Focus(Find(Id));
}

TSharedPtr<SHoamatUiItem> SHoamatUiRoot::FirstFocus() const
{
	const TArray<TWeakPtr<SHoamatUiItem>>& List = Question ? QuestionItems : Items;
	// a question offers the harmless answer, which is the last one
	return List.IsEmpty() ? nullptr : (Question ? List.Last() : List[0]).Pin();
}

void SHoamatUiRoot::Focus(const TSharedPtr<SWidget>& Item)
{
	FSlateApplication::Get().SetAllUserFocus(Item ? Item.ToSharedRef() : AsShared(), EFocusCause::SetDirectly);
}

void SHoamatUiRoot::Sound(FName Id)
{
	HoamatUi::PlayTone(Owner, Id);
}

void SHoamatUiRoot::ItemFocused(const TSharedRef<SHoamatUiItem>& Item)
{
	FocusId = Item->GetId();
	ScrollAgain = 3;
	ScrollTo(Item);
}

void SHoamatUiRoot::ScrollTo(const TSharedRef<SHoamatUiItem>& Item)
{
	for (TSharedPtr<SWidget> Around = Item->GetParentWidget(); Around; Around = Around->GetParentWidget())
	{
		if (Around->GetType() == TEXT("SScrollBox"))
		{
			StaticCastSharedPtr<SScrollBox>(Around)->ScrollDescendantIntoView(Item, false, EDescendantScrollDestination::IntoView, 24);
			break;
		}
	}
}

TArray<FString> SHoamatUiRoot::CutItems() const
{
	TArray<FString> Out;
	for (const TWeakPtr<SHoamatUiItem>& Weak : Items)
	{
		const TSharedPtr<SHoamatUiItem> Item = Weak.Pin();
		for (TSharedPtr<SWidget> Around = Item ? Item->GetParentWidget() : nullptr; Around; Around = Around->GetParentWidget())
		{
			if (Around->GetType() == TEXT("SScrollBox"))
			{
				const FSlateRect Own = Item->GetTickSpaceGeometry().GetLayoutBoundingRect();
				const FSlateRect Space = Around->GetTickSpaceGeometry().GetLayoutBoundingRect();
				if (Own.Top < Space.Top - 1 || Own.Bottom > Space.Bottom + 1)
				{
					Out.Add(Item->GetId());
				}
				break;
			}
		}
	}
	return Out;
}

TSharedPtr<SWidget> SHoamatUiRoot::Neighbour(const FHoamatNav& From, EUINavigation Direction)
{
	const bool bVertical = Direction == EUINavigation::Up || Direction == EUINavigation::Down;
	const bool bForward = Direction == EUINavigation::Down || Direction == EUINavigation::Right;
	if (!bVertical && Direction != EUINavigation::Left && Direction != EUINavigation::Right)
	{
		return nullptr;
	}
	TSharedPtr<SHoamatUiItem> Best;
	int32 BestCost = MAX_int32;
	TSharedPtr<SHoamatUiItem> Known;
	for (const TWeakPtr<SHoamatUiItem>& Weak : Question ? QuestionItems : Items)
	{
		const TSharedPtr<SHoamatUiItem> Other = Weak.Pin();
		if (!Other)
		{
			continue;
		}
		const FHoamatNav& To = Other->GetNav();
		int32 Cost = MAX_int32;
		if (To.Group == From.Group && bVertical && (To.Row - From.Row) * (bForward ? 1 : -1) > 0)
		{
			Cost = FMath::Abs(To.Row - From.Row) * 100 + FMath::Abs(To.Column - From.Column);
		}
		else if (To.Group == From.Group && !bVertical && To.Row == From.Row && (To.Column - From.Column) * (bForward ? 1 : -1) > 0)
		{
			Cost = FMath::Abs(To.Column - From.Column);
		}
		else if (!bVertical && (To.Group - From.Group) * (bForward ? 1 : -1) > 0)
		{
			// the next group on this side, at about the same row
			Cost = 100000 * FMath::Abs(To.Group - From.Group) + 10 * FMath::Abs(To.Row - From.Row) + To.Column;
		}
		if (Cost < BestCost)
		{
			BestCost = Cost;
			Best = Other;
		}
	}
	return Best;
}

// --- input

bool SHoamatUiRoot::KeyDown(const FKeyEvent& Event)
{
	if (IsBlackShown() && !Event.IsAltDown())
	{
		return true;
	}
	const FKey Key = Event.GetKey();
	bMouse = false;
	if (bPad != Key.IsGamepadKey())
	{
		bPad = Key.IsGamepadKey();
		SetPrompt(PromptControl, PromptText);
	ShowTargets();
		if (Screen != EHoamatScreen::None)
		{
			Refresh();
		}
	}
	if (IsListening())
	{
		return Event.IsRepeat() || Hear(Key);
	}
	static const TSet<FKey> StickKeys = { EKeys::Gamepad_LeftStick_Up, EKeys::Gamepad_LeftStick_Down, EKeys::Gamepad_LeftStick_Left, EKeys::Gamepad_LeftStick_Right,
		EKeys::Gamepad_RightStick_Up, EKeys::Gamepad_RightStick_Down, EKeys::Gamepad_RightStick_Left, EKeys::Gamepad_RightStick_Right };
	if ((Screen == EHoamatScreen::Map || Screen == EHoamatScreen::Photo) && !Question && StickKeys.Contains(Key))
	{
		return true;
	}
	if (Screen != EHoamatScreen::None)
	{
		Held.Add(Key);
		return false;
	}
	const UGameViewportClient* Viewport = Owner->GetWorld() ? Owner->GetWorld()->GetGameViewport() : nullptr;
	if (Event.IsRepeat() || !InGame() || (Viewport && Viewport->ViewportConsole && Viewport->ViewportConsole->ConsoleActive()))
	{
		return false;
	}
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right)
	{
		Open(EHoamatScreen::Pause);
		return true;
	}
	// on foot a gamepad has no button to spare; the menus stay in the pause menu then
	if (Key.IsGamepadKey() && IsWalking() && Settings() && Settings()->IsUsedOnFoot(Key))
	{
		return false;
	}
	static const TPair<const TCHAR*, EHoamatScreen> Doors[] = { { TEXT("map"), EHoamatScreen::Map }, { TEXT("notebook"), EHoamatScreen::Notebook },
		{ TEXT("help"), EHoamatScreen::Help }, { TEXT("photo"), EHoamatScreen::Photo } };
	for (const TPair<const TCHAR*, EHoamatScreen>& Door : Doors)
	{
		for (const TCHAR* Column : { TEXT("key1"), TEXT("key2"), TEXT("pad") })
		{
			if (Settings() && Settings()->GetKey(*FString::Printf(TEXT("%s.%s"), Door.Key, Column)) == Key)
			{
				Open(Door.Value);
				return true;
			}
		}
	}
	return false;
}

bool SHoamatUiRoot::KeyUp(const FKeyEvent& Event)
{
	Held.Remove(Event.GetKey());
	return false;
}

bool SHoamatUiRoot::Analog(const FAnalogInputEvent& Event)
{
	const FKey Key = Event.GetKey();
	const float Value = Event.GetAnalogValue();
	if (IsBlackShown() && Value != 0)
	{
		return true;
	}
	if (FMath::Abs(Value) > StickUsed && Key.IsGamepadKey())
	{
		if (!bPad)
		{
			bPad = true;
			if (Screen != EHoamatScreen::None)
			{
				Refresh();
			}
		}
		if (IsListening())
		{
			Hear(Key);
			return true;
		}
	}
	if (IsListening())
	{
		return true;
	}
	if ((Screen == EHoamatScreen::Map || Screen == EHoamatScreen::Photo) && !Question)
	{
		// the sticks move the map or the camera instead of the focus
		Sticks.Add(Key, Value);
		return true;
	}
	return false;
}

bool SHoamatUiRoot::MouseDown(const FPointerEvent& Event)
{
	return IsBlackShown() || (IsListening() && Hear(Event.GetEffectingButton()));
}

void SHoamatUiRoot::MouseMoved(const FPointerEvent& Event)
{
	bMouse |= Event.GetCursorDelta().SizeSquared() > 4;
	if (bPad && Event.GetCursorDelta().SizeSquared() > 4)
	{
		bPad = false;
		if (Screen != EHoamatScreen::None)
		{
			Refresh();
		}
	}
}

void SHoamatUiRoot::PadLost()
{
	if (!bPad || !InGame() || Screen == EHoamatScreen::Loading)
	{
		return;
	}
	bPad = false;
	if (Screen == EHoamatScreen::None)
	{
		Open(EHoamatScreen::Pause);
	}
	Ask(HoamatUi::T(TEXT("msg.gamepad_lost")), HoamatUi::T(TEXT("msg.gamepad_lost_text")), TArray<FButton>{ FButton{ HoamatUi::T(TEXT("common.close")), FSimpleDelegate() } });
}

FReply SHoamatUiRoot::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Screen == EHoamatScreen::None)
	{
		return FReply::Unhandled();
	}
	// a menu key closes its own screen
	const auto Is = [this, &Key](const TCHAR* What)
	{
		return Settings() && (Settings()->GetKey(*FString::Printf(TEXT("%s.key1"), What)) == Key || Settings()->GetKey(*FString::Printf(TEXT("%s.pad"), What)) == Key);
	};
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right
		|| (Key == EKeys::Gamepad_Special_Right && Screen == EHoamatScreen::Pause)
		|| (Screen == EHoamatScreen::Map && Key == Settings()->GetKey(TEXT("map.key1"))) || (Screen == EHoamatScreen::Map && Key == EKeys::Gamepad_Special_Left)
		|| (Screen == EHoamatScreen::Notebook && !Key.IsGamepadKey() && Is(TEXT("notebook"))) || (Screen == EHoamatScreen::Help && !Key.IsGamepadKey() && Is(TEXT("help"))))
	{
		if (!Event.IsRepeat())
		{
			Back();
		}
		return FReply::Handled();
	}
	if (!Question)
	{
		const int32 Turn = Key == EKeys::E || Key == EKeys::Gamepad_RightShoulder ? 1 : Key == EKeys::Q || Key == EKeys::Gamepad_LeftShoulder ? -1 : 0;
		if (Turn && (Screen == EHoamatScreen::Settings || Screen == EHoamatScreen::Notebook))
		{
			const int32 Count = Screen == EHoamatScreen::Settings ? Settings()->GetPages().Num() : 4;
			SelectTab(((Screen == EHoamatScreen::Settings ? Tab : NoteTab) + Turn + Count) % Count);
			return FReply::Handled();
		}
		if (Key == EKeys::Delete || Key == EKeys::Gamepad_FaceButton_Left)
		{
			if (Screen == EHoamatScreen::Load)
			{
				DeleteSlot();
				return FReply::Handled();
			}
			if (Screen == EHoamatScreen::Settings)
			{
				ResetPage();
				return FReply::Handled();
			}
		}
		if (Screen == EHoamatScreen::Map && (Key == EKeys::H || Key == EKeys::Gamepad_FaceButton_Top))
		{
			Map.Centre = FHoamatMap::FromWorld(Owner->GetDrive().Location);
			KeepMapInside();
			return FReply::Handled();
		}
		if (Screen == EHoamatScreen::Photo && (Key == EKeys::H || Key == EKeys::Gamepad_FaceButton_Top))
		{
			bPhotoHidden = !bPhotoHidden;
			return FReply::Handled();
		}
		if (Screen == EHoamatScreen::Photo && (Key == EKeys::F || Key == EKeys::Gamepad_FaceButton_Left))
		{
			TakePhoto();
			return FReply::Handled();
		}
	}
	const FReply Reply = SCompoundWidget::OnKeyDown(Geometry, Event);
	// no key may reach the game behind the screen
	return Reply.IsEventHandled() ? Reply : FReply::Handled();
}

FReply SHoamatUiRoot::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return Screen == EHoamatScreen::None ? FReply::Unhandled() : FReply::Handled();
}

FCursorReply SHoamatUiRoot::OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const
{
	return Screen == EHoamatScreen::None ? FCursorReply::Unhandled() : FCursorReply::Cursor(bPad || Screen == EHoamatScreen::Loading ? EMouseCursor::None : EMouseCursor::Default);
}

void SHoamatUiRoot::SelectTab(int32 Index)
{
	if (Screen == EHoamatScreen::Settings && Settings()->IsDisplayPending())
	{
		Settings()->RevertDisplay();
	}
	(Screen == EHoamatScreen::Settings ? Tab : NoteTab) = Index;
	FocusId.Reset();
	Remembered.Remove(Screen);
	Rebuild();
}

// --- questions

void SHoamatUiRoot::Ask(const FText& Title, const FText& Body, const TArray<FButton>& Buttons, bool bKeep)
{
	CloseQuestion();
	FocusBeforeQuestion = FocusId;
	bAskedKeep = bKeep;
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	TArray<TWeakPtr<SHoamatUiItem>> Background = MoveTemp(Items);
	Items.Reset();
	for (int32 Index = 0; Index < Buttons.Num(); ++Index)
	{
		const FSimpleDelegate Do = Buttons[Index].Do;
		Row->AddSlot().FillWidth(1).Padding(Index ? 12 : 0, 0, 0, 0)
		[
			ButtonItem(FString::Printf(TEXT("ask.%d"), Index), { 0, 0, Index }, Buttons[Index].Text, FSimpleDelegate::CreateLambda([this, Do]
			{
				CloseQuestion();
				Do.ExecuteIfBound();
			}), EHoamatUiLook::Button, Buttons[Index].bDangerous)
		];
	}
	QuestionItems = MoveTemp(Items);
	Items = MoveTemp(Background);
	const TAttribute<FText> Words1 = bKeep
		? TAttribute<FText>::CreateLambda([this] { return HoamatUi::T(TEXT("settings.keep_text"), FText::AsNumber(FMath::CeilToInt32(KeepSeconds))); }) : TAttribute<FText>(Body);
	Layers->AddSlot()
	[
		SAssignNew(Question, SBorder).BorderImage(HoamatUi::Box()).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.62f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		[
			SNew(SBox).WidthOverride(880)
			[
				Panel(SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Words(Title, HoamatUi::Size::Menu, C().Text, "Medium", true)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
					[
						SNew(STextBlock).Text(Words1).Font(HoamatUi::Font(HoamatUi::Size::Body)).ColorAndOpacity(C().Soft).AutoWrapText(true)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, Buttons.Num() ? 32 : 0, 0, 0)[Row], FMargin(44, 38))
			]
		]
	];
	Focus(FirstFocus());
}

void SHoamatUiRoot::CloseQuestion()
{
	if (!Question)
	{
		return;
	}
	Layers->RemoveSlot(Question.ToSharedRef());
	Question.Reset();
	QuestionItems.Reset();
	bAskedKeep = false;
	Listening = NAME_None;
	FocusId = FocusBeforeQuestion;
	Focus(Find(FocusId) ? Find(FocusId) : FirstFocus());
}

void SHoamatUiRoot::AskKeepDisplay(float SecondsLeft)
{
	KeepSeconds = SecondsLeft;
	if (SecondsLeft <= 0)
	{
		if (bAskedKeep)
		{
			CloseQuestion();
			Refresh();
		}
	}
	else if (!bAskedKeep)
	{
		Ask(HoamatUi::T(TEXT("settings.keep_title")), FText(), {
			{ HoamatUi::T(TEXT("settings.keep")), FSimpleDelegate::CreateLambda([this] { Settings()->ConfirmDisplay(); Refresh(); }) },
			{ HoamatUi::T(TEXT("settings.revert")), FSimpleDelegate::CreateLambda([this] { Settings()->RevertDisplay(); Refresh(); }) } }, true);
	}
}

void SHoamatUiRoot::ShowProblem(const FText& What)
{
	Ask(What, FText(), TArray<FButton>{ FButton{ HoamatUi::T(TEXT("common.close")), FSimpleDelegate() } });
}

// --- building blocks

TSharedRef<SWidget> SHoamatUiRoot::Words(const FText& Text, int32 Size, const FLinearColor& Colour, const char* Weight, bool bWrap) const
{
	return SNew(STextBlock).Text(Text).Font(HoamatUi::Font(Size, Weight)).ColorAndOpacity(Colour).AutoWrapText(bWrap);
}

TSharedRef<SHoamatUiItem> SHoamatUiRoot::Item(const FString& Id, FHoamatNav Nav, EHoamatUiLook Look, const TSharedRef<SWidget>& Inner, FSimpleDelegate OnPick,
	TAttribute<bool> Selected, FHoamatStep OnStep, FSimpleDelegate OnFocus, TAttribute<bool> Enabled, bool bDangerous)
{
	const bool bHold = bDangerous && Settings() && Settings()->IsOn(TEXT("hold_to_confirm"));
	const TSharedRef<SHoamatUiItem> Out = SNew(SHoamatUiItem, this).Id(Id).Nav(Nav).Look(Look).Selected(Selected).Enabled(Enabled)
		.Hold(bHold ? FHoamatUiConfig::Get().HoldSeconds : 0).OnPick(OnPick).OnStep(OnStep).OnFocus(OnFocus)[Inner];
	Items.Add(Out);
	return Out;
}

TSharedRef<SWidget> SHoamatUiRoot::MenuItem(const FString& Id, int32 Row, const FText& Text, FSimpleDelegate OnPick, const FText& Below)
{
	const TSharedRef<SVerticalBox> Inner = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Words(Text, HoamatUi::Size::Menu, C().Text)];
	if (!Below.IsEmpty())
	{
		Inner->AddSlot().AutoHeight()[Words(Below, HoamatUi::Size::Small, C().Soft)];
	}
	// eleven rows and two gaps have to fit under the heading
	const float Height = FMath::Clamp((Virtual.Y - 250) / 10.6f, 46., 62.);
	return Item(Id, { 0, Row, 0 }, EHoamatUiLook::Menu, SNew(SBox).MinDesiredHeight(Height).VAlign(VAlign_Center).Padding(26, 4)[Inner], OnPick);
}

TSharedRef<SWidget> SHoamatUiRoot::ButtonItem(const FString& Id, FHoamatNav Nav, const FText& Text, FSimpleDelegate OnPick, EHoamatUiLook Look, bool bDangerous)
{
	const bool bPrimary = Look == EHoamatUiLook::Primary;
	return Item(Id, Nav, Look, SNew(SBox).MinDesiredHeight(bPrimary ? 70 : 60).MinDesiredWidth(200).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(20, 8)
	[
		SNew(STextBlock).Text(Text).Font(HoamatUi::Font(HoamatUi::Size::Body, bPrimary ? "Bold" : "Regular")).Justification(ETextJustify::Center)
		.ColorAndOpacity(bPrimary ? C().Ink : C().Text)
	], OnPick, false, FHoamatStep(), FSimpleDelegate(), true, bDangerous);
}

TSharedRef<SWidget> SHoamatUiRoot::Facts(const TArray<TPair<FText, FText>>& List) const
{
	const TSharedRef<SVerticalBox> Out = SNew(SVerticalBox);
	for (int32 Index = 0; Index < List.Num(); Index += 2)
	{
		const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 Column = 0; Column < 2; ++Column)
		{
			if (!List.IsValidIndex(Index + Column))
			{
				Row->AddSlot().FillWidth(1)[SNew(SSpacer)];
				continue;
			}
			Row->AddSlot().FillWidth(1).Padding(0, 0, Column ? 0 : 20, 0)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(List[Index + Column].Key, HoamatUi::Size::Small, C().Muted)]
				+ SVerticalBox::Slot().AutoHeight()[Words(List[Index + Column].Value, HoamatUi::Size::Body, C().Text, "Regular", true)]
			];
		}
		Out->AddSlot().AutoHeight().Padding(0, Index ? 14 : 0, 0, 0)[Row];
	}
	return Out;
}

TSharedRef<SWidget> SHoamatUiRoot::Tabs(const TArray<FText>& Names, int32 On, TFunction<void(int32)> OnTab)
{
	const TSharedRef<SHorizontalBox> Out = SNew(SHorizontalBox);
	Out->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[HoamatKeys::Make(bPad ? EKeys::Gamepad_LeftShoulder : EKeys::Q)];
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		const bool bOn = Index == On;
		Out->AddSlot().AutoWidth()
		[
			SNew(SHoamatLink).OnClick_Lambda([OnTab, Index] { OnTab(Index); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(14, 8, 14, 6)[Words(Names[Index], HoamatUi::Size::Medium, bOn ? C().Text : C().Muted)]
				+ SVerticalBox::Slot().AutoHeight().Padding(14, 0)
				[
					SNew(SBox).HeightOverride(3)[SNew(SBorder).BorderImage(HoamatUi::Box()).BorderBackgroundColor(bOn ? C().Accent : FLinearColor::Transparent)]
				]
			]
		];
	}
	Out->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[HoamatKeys::Make(bPad ? EKeys::Gamepad_RightShoulder : EKeys::E)];
	return Out;
}

TSharedRef<SWidget> SHoamatUiRoot::Hint(const TArray<FKey>& Keys, const TArray<FKey>& Pad, const FText& Text, FSimpleDelegate Do)
{
	const TSharedRef<SHorizontalBox> Out = SNew(SHorizontalBox);
	for (const FKey& Key : bPad ? Pad : Keys)
	{
		Out->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[HoamatKeys::Make(Key)];
	}
	Out->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 0, 0)[Words(Text, HoamatUi::Size::Medium, C().Soft)];
	return SNew(SHoamatLink).OnClick(Do)[Out];
}

TSharedRef<SWidget> SHoamatUiRoot::BackHint(const FText& Text)
{
	return Hint({ EKeys::Escape }, { EKeys::Gamepad_FaceButton_Right }, Text, FSimpleDelegate::CreateLambda([this] { Back(); }));
}

TSharedRef<SWidget> SHoamatUiRoot::SelectHint(const FText& Text)
{
	return Hint({ EKeys::Enter }, { EKeys::Gamepad_FaceButton_Bottom }, Text);
}

TSharedRef<SWidget> SHoamatUiRoot::Foot(const TArray<TSharedRef<SWidget>>& Hints, const TSharedRef<SWidget>& Left, bool bLine) const
{
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const TSharedRef<SWidget>& One : Hints)
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(34, 0, 0, 0)[One];
	}
	const TSharedRef<SBox> Whole = SNew(SBox).HeightOverride(84);
	Whole->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(HoamatUi::Box()).BorderBackgroundColor(C().Muted.CopyWithNewOpacity(bLine ? 0.3f : 0))]
		]
		+ SVerticalBox::Slot().FillHeight(1).Padding(88, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Left]
			+ SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right).VAlign(VAlign_Center)
			[
				// smaller instead of cut off, with a long language on a large scale
				SNew(SScaleBox).Stretch(EStretch::UserSpecified).UserSpecifiedScale_Lambda([Room = TWeakPtr<SWidget>(Whole), Beside = TWeakPtr<SWidget>(Left), All = TWeakPtr<SWidget>(Row)]
				{
					const TSharedPtr<SWidget> In = Room.Pin(), Other = Beside.Pin(), Shown = All.Pin();
					const float Width = In ? In->GetTickSpaceGeometry().GetLocalSize().X : 0;
					const float Wants = Shown ? Shown->GetDesiredSize().X : 0;
					// no size yet in the first frame
					return Width > 0 && Wants > 0 ? FMath::Clamp(float(Width - 176 - (Other ? Other->GetDesiredSize().X : 0)) / Wants, 0.5f, 1.f) : 1.f;
				})[Row]
			]
		]
	);
	return Whole;
}

TSharedRef<SWidget> SHoamatUiRoot::Page(const TSharedRef<SWidget>& Head, const TSharedRef<SWidget>& Body, const TSharedRef<SWidget>& Footer) const
{
	return SNew(SOverlay)
		+ SOverlay::Slot()[Ground(true)]
		+ SOverlay::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(88, 52, 88, 26)[Head]
			+ SVerticalBox::Slot().FillHeight(1).Padding(88, 0, 88, 18)[Body]
			+ SVerticalBox::Slot().AutoHeight()[Footer]
		];
}

TSharedRef<SWidget> SHoamatUiRoot::Panel(const TSharedRef<SWidget>& Inner, FMargin Padding) const
{
	return SNew(SBorder).BorderImage(HoamatUi::Box()).BorderBackgroundColor(C().Panel).Padding(Padding)[Inner];
}

TSharedRef<SWidget> SHoamatUiRoot::Scrolled(const TSharedRef<SWidget>& Inner) const
{
	// the padding leaves room for the focus ring, which the box would cut off
	return SNew(SScrollBox).ScrollBarVisibility(EVisibility::Collapsed).ScrollWhenFocusChanges(EScrollWhenFocusChanges::NoScroll).AnimateWheelScrolling(true)
		+ SScrollBox::Slot().Padding(3)[Inner];
}

TSharedRef<SWidget> SHoamatUiRoot::Ground(bool bVeil) const
{
	return SNew(SHoamatPaint).OnDraw_Lambda([this, bVeil](FHoamatPainter& P)
	{
		const FLinearColor Dark = HoamatUi::Hex(TEXT("0E0D0C"));
		if (!InGame())
		{
			HoamatPictures::Sky(P, 1, false, 0, 0);
		}
		if (bVeil)
		{
			P.Box(FVector2f(0), P.Size, Dark.CopyWithNewOpacity(InGame() ? 0.88f : 0.84f), false);
		}
	});
}

TSharedRef<SWidget> SHoamatUiRoot::MapPicture(TFunction<FHoamatMapView()> View, FVector2D Size, bool bLive) const
{
	return SNew(SHoamatPaint).Size(Size).Live(bLive).OnDraw_Lambda([View](FHoamatPainter& P) { FHoamatMap::Get().Draw(P, View()); });
}

TSharedRef<SWidget> SHoamatUiRoot::TwoNames(const FHoamatMapPlace& Place, bool bShort, int32 Size, bool bDim) const
{
	FText First, Second;
	FHoamatMap::Get().PlaceNames(Place, bShort, First, Second);
	const TSharedRef<SVerticalBox> Out = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Words(First, Size, bDim ? C().Muted : C().Text)];
	if (!Second.IsEmpty())
	{
		Out->AddSlot().AutoHeight()[Words(Second, HoamatUi::Size::Small, C().Muted)];
	}
	return Out;
}

FHoamatMapView SHoamatUiRoot::AroundPlayer(double MetresPerUnit) const
{
	const FHoamatDrive& Drive = Owner->GetDrive();
	FHoamatMapView Out;
	Out.Centre = FHoamatMap::FromWorld(Drive.Location);
	Out.MetresPerUnit = MetresPerUnit;
	Out.Player = Out.Centre;
	// the world counts from east to south, the map from north to east
	Out.PlayerYaw = FMath::DegreesToRadians(Drive.Yaw + 90);
	Out.Route = Route.GetPtrOrNull();
	Out.Targets = TargetPoints();
	return Out;
}

FHoamatMapView SHoamatUiRoot::AroundPlace(FName Place, double MetresPerUnit, bool bLabels) const
{
	FHoamatMapView Out;
	Out.MetresPerUnit = MetresPerUnit;
	Out.bLabels = bLabels;
	const FHoamatMapPlace* Found = FHoamatMap::Get().FindPlace(Place);
	Out.Centre = Found ? Found->At : FHoamatMap::Get().GetBounds().GetCenter();
	if (Found)
	{
		Out.Marker = Found->At;
	}
	return Out;
}
