#include "HoamatCreatorWidget.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Dom/JsonObject.h"
#include "Framework/Application/SlateApplication.h"
#include "HoamatCreatorModel.h"
#include "HoamatCreatorSave.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** Degrees per pixel of dragging and per second of a stick */
	constexpr float DragTurn = 0.45f;
	constexpr float DragTilt = 0.15f;
	constexpr float StickTiltSpeed = 40;
	constexpr float StickTurnSpeed = 150;
	constexpr int32 SliderSteps = 40;
	constexpr float DeadZone = 0.25f;

	DECLARE_DELEGATE_OneParam(FHoamatDrag, float);

	/** The free part of the screen: drag to turn the character, wheel to zoom */
	class SHoamatDragArea : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SHoamatDragArea) {}
			SLATE_EVENT(FHoamatDrag, OnTurn)
			SLATE_EVENT(FHoamatDrag, OnTilt)
			SLATE_EVENT(FHoamatDrag, OnZoom)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			OnTurn = Args._OnTurn;
			OnTilt = Args._OnTilt;
			OnZoom = Args._OnZoom;
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 Layer,
			const FWidgetStyle&, bool) const override { return Layer; }

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			Last = Event.GetScreenSpacePosition();
			return FReply::Handled().CaptureMouse(AsShared());
		}
		virtual FReply OnMouseMove(const FGeometry&, const FPointerEvent& Event) override
		{
			if (!HasMouseCapture())
			{
				return FReply::Unhandled();
			}
			OnTurn.ExecuteIfBound(Event.GetScreenSpacePosition().X - Last.X);
			OnTilt.ExecuteIfBound(Event.GetScreenSpacePosition().Y - Last.Y);
			Last = Event.GetScreenSpacePosition();
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override
		{
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent& Event) override
		{
			OnZoom.ExecuteIfBound(Event.GetWheelDelta());
			return FReply::Handled();
		}
		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			return FCursorReply::Cursor(HasMouseCapture() ? EMouseCursor::GrabHandClosed : EMouseCursor::GrabHand);
		}

	private:
		FHoamatDrag OnTurn;
		FHoamatDrag OnTilt;
		FHoamatDrag OnZoom;
		FVector2D Last = FVector2D::ZeroVector;
	};

	/** The darkening that lifts the menu off the scene: beside the panel and along the bottom */
	class SHoamatShade : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SHoamatShade) {}
			SLATE_ATTRIBUTE(float, Edge)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args) { Edge = Args._Edge; }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
			const FWidgetStyle&, bool) const override
		{
			const FVector2D Size = Geometry.GetLocalSize();
			const float Left = Size.X * Edge.Get(0.33f);
			const FLinearColor Dark = HoamatTheme::Rail().CopyWithNewOpacity(0.75f);
			const FLinearColor Clear = Dark.CopyWithNewOpacity(0);
			HoamatTheme::Fade(Out, Layer, Geometry, FVector2D(Left, 0), FVector2D(Size.X * 0.14f, Size.Y), Dark, Clear, false);
			HoamatTheme::Fade(Out, Layer, Geometry, FVector2D(Left, Size.Y * 0.72f), FVector2D(Size.X - Left, Size.Y * 0.28f), Clear, Dark, true);
			return Layer + 1;
		}

	private:
		TAttribute<float> Edge;
	};

	/** The line of a mountain ridge under the heading, the only ornament */
	class SHoamatRidge : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SHoamatRidge) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&) {}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100, 30); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
			const FWidgetStyle&, bool) const override
		{
			// towers and saddles, from 0 to 1 across and down
			static const FVector2f Ridge[] = { { 0, 0.95f }, { 0.07f, 0.95f }, { 0.13f, 0.55f }, { 0.16f, 0.66f }, { 0.21f, 0.12f },
				{ 0.235f, 0.3f }, { 0.255f, 0.08f }, { 0.3f, 0.62f }, { 0.34f, 0.5f }, { 0.4f, 0.86f }, { 0.47f, 0.72f }, { 0.52f, 0.95f },
				{ 1, 0.95f } };
			const FVector2f Size(Geometry.GetLocalSize());
			TArray<FVector2f> Points;
			for (const FVector2f& Point : Ridge)
			{
				Points.Add(Point * Size);
			}
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None,
				HoamatTheme::Accent().CopyWithNewOpacity(0.75f), true, 1.6f);
			return Layer;
		}
	};

	TSharedRef<STextBlock> Words(const TAttribute<FText>& Text, int32 Size, const FLinearColor& Colour, const char* Weight = "Regular",
		float WrapAt = 0)
	{
		return SNew(STextBlock).Text(Text).Font(HoamatTheme::Font(Size, Weight)).ColorAndOpacity(Colour).WrapTextAt(WrapAt);
	}

	TSharedRef<SWidget> Plate(const FLinearColor& Colour, const FMargin& Padding, const TSharedRef<SWidget>& Content)
	{
		return SNew(SBorder).BorderImage(HoamatTheme::Box()).BorderBackgroundColor(Colour).Padding(Padding)[Content];
	}

	TArray<FString> Strings(const FJsonObject& From, const TCHAR* Field)
	{
		TArray<FString> Out;
		From.TryGetStringArrayField(Field, Out);
		return Out;
	}

	double Number(const FJsonObject& From, const TCHAR* Object, const TCHAR* Field, double Fallback)
	{
		const TSharedPtr<FJsonObject>* Child = nullptr;
		if (From.TryGetObjectField(Object, Child))
		{
			(*Child)->TryGetNumberField(Field, Fallback);
		}
		return Fallback;
	}

	FLinearColor ToHsv(const FLinearColor& Colour)
	{
		const FColor Srgb = Colour.ToFColorSRGB();
		return FLinearColor(Srgb.R / 255.f, Srgb.G / 255.f, Srgb.B / 255.f).LinearRGBToHSV();
	}

	/** Hue in degrees, saturation and value are those of the colour as seen on the screen */
	FLinearColor FromHsv(float Hue, float Saturation, float Value)
	{
		const FLinearColor Srgb = FLinearColor(Hue, Saturation, Value).HSVToLinearRGB();
		return FLinearColor::FromSRGBColor(Srgb.ToFColor(false));
	}
}

void SHoamatCreatorWidget::Construct(const FArguments& Args, TSharedRef<FHoamatCreatorModel> InModel)
{
	Model = InModel;
	OnView = Args._OnView;
	Light = Args._Light;
	OnNextLight = Args._OnNextLight;
	const float PanelWidth = Number(Model->Settings(), TEXT("ui"), TEXT("panelWidth"), 660);

	const auto Scaler = [this](const TSharedRef<SWidget>& Content) -> TSharedRef<SWidget>
	{
		return SNew(SDPIScaler).DPIScale_Lambda([this] { return Scale; }).Visibility(EVisibility::SelfHitTestInvisible)[Content];
	};

	Panel =
		SNew(SBox).WidthOverride(PanelWidth)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Plate(HoamatTheme::Rail(), FMargin(10, 24, 10, 16),
					SNew(SBox).WidthOverride(176)
					[
						SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(TabBox, SVerticalBox)]
					])
			]
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				Plate(HoamatTheme::Panel(), FMargin(20, 22, 14, 14),
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(HeaderBox, SVerticalBox)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 8, 4)[SNew(SHoamatRidge)]
					+ SVerticalBox::Slot().FillHeight(1)
					[
						SAssignNew(ContentBox, SScrollBox).AnimateWheelScrolling(true)
					])
			]
		];

	TSharedRef<SWidget> Screen =
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot().HAlign(HAlign_Left)[Panel.ToSharedRef()]
		+ SOverlay::Slot().VAlign(VAlign_Bottom).Padding(PanelWidth + 16, 0, 16, 12)
		[
			SAssignNew(ToolArea, SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(ToolBox, SWrapBox).UseAllottedSize(true).HAlign(HAlign_Right).InnerSlotPadding(FVector2D(16, 8))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
			[
				SAssignNew(HintBox, SWrapBox).UseAllottedSize(true).HAlign(HAlign_Right).InnerSlotPadding(FVector2D(20, 6))
				.Visibility(EVisibility::HitTestInvisible)
			]
		]
		// comparing: what is seen is not what the panel changes, so it has to be said loud. In the corner, off the head.
		+ SOverlay::Slot().VAlign(VAlign_Top).HAlign(HAlign_Right).Padding(0, 16, 16, 0)
		[
			SNew(SBorder).BorderImage(HoamatTheme::Box()).BorderBackgroundColor(HoamatTheme::Accent()).Padding(FMargin(3))
			.Visibility_Lambda([this] { return Model->IsComparing() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			[
				Plate(HoamatTheme::Rail(), FMargin(20, 10),
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(STextBlock).Font(HoamatTheme::Spaced(28, "Bold", 200)).ColorAndOpacity(HoamatTheme::Accent())
						.Text_Lambda([this] { return FText::FromString(Model->T(TEXT("before")).ToUpper()); })
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 4, 0, 0)
					[
						SNew(STextBlock).Font(HoamatTheme::Font(14)).ColorAndOpacity(HoamatTheme::Text()).Justification(ETextJustify::Center)
						.WrapTextAt(230).Text_Lambda([this] { return T(TEXT("before_detail")); })
					])
			]
		]
		+ SOverlay::Slot().VAlign(VAlign_Top).HAlign(HAlign_Center).Padding(PanelWidth / 2, 28, 0, 0)
		[
			SNew(SBorder).BorderImage(HoamatTheme::Box()).BorderBackgroundColor(HoamatTheme::Panel()).Padding(FMargin(24, 10))
			.Visibility_Lambda([this]
			{
				return !Model->IsComparing() && FPlatformTime::Seconds() < StatusUntil ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			[
				SNew(STextBlock).Font(HoamatTheme::Font(17, "Bold")).ColorAndOpacity(HoamatTheme::Text()).Text_Lambda([this] { return Status; })
			]
		];

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHoamatDragArea)
			.OnTurn_Lambda([this](float Pixel) { PendingTurn += Pixel * DragTurn; })
			.OnTilt_Lambda([this](float Pixel) { PendingTilt += Pixel * DragTilt; })
			.OnZoom_Lambda([this](float Steps) { PendingZoom += Steps; })
		]
		+ SOverlay::Slot()[SNew(SHoamatShade).Visibility(EVisibility::HitTestInvisible).Edge_Lambda([this] { return Fraction; })]
		+ SOverlay::Slot()[Scaler(Screen)]
		+ SOverlay::Slot()[Scaler(SAssignNew(DialogBox, SBox).Visibility(EVisibility::Collapsed))]
	];
}

FText SHoamatCreatorWidget::T(const TCHAR* Key) const
{
	return FText::FromString(Model->T(Key));
}

void SHoamatCreatorWidget::Register(const TSharedRef<SWidget>& Widget, const FString& Id, ERegion Region, int32 InRow, int32 Col,
	const FHoamatEntry* Entry)
{
	Items.Add({ Widget, Id, Region, InRow, Col, Entry });
}

TSharedRef<SHoamatItem> SHoamatCreatorWidget::Item(const FString& Id, ERegion Region, int32 InRow, int32 Col,
	const SHoamatItem::FArguments& Args, const FHoamatEntry* Entry)
{
	TSharedRef<SHoamatItem> Out = SNew(SHoamatItem, static_cast<IHoamatItemHost*>(this))
		.Kind(Args._Kind).FontSize(Args._FontSize).Focusable(Args._Focusable).Text(Args._Text).Selected(Args._Selected)
		.Active(Args._Active).Swatch(Args._Swatch).Picture(Args._Picture).OnPicked(Args._OnPicked);
	Register(Out, Id, Region, InRow, Col, Entry);
	return Out;
}

const SHoamatCreatorWidget::FNavItem* SHoamatCreatorWidget::FindItem(const SWidget* Widget) const
{
	return Items.FindByPredicate([Widget](const FNavItem& It) { return It.Widget.Pin().Get() == Widget; });
}

TSharedPtr<SWidget> SHoamatCreatorWidget::Find(const FString& Id) const
{
	const FNavItem* Found = Items.FindByPredicate([&Id](const FNavItem& It) { return It.Id == Id; });
	return Found ? Found->Widget.Pin() : nullptr;
}

TArray<FString> SHoamatCreatorWidget::Ids() const
{
	TArray<FString> Out;
	for (const FNavItem& It : Items)
	{
		Out.Add(It.Id);
	}
	return Out;
}

void SHoamatCreatorWidget::ScrollTo(const FString& Id)
{
	const TSharedPtr<SWidget> Widget = Find(Id);
	const FNavItem* Found = Widget ? FindItem(Widget.Get()) : nullptr;
	if (Found && Found->Region == Content)
	{
		ContentBox->ScrollDescendantIntoView(Widget, false, EDescendantScrollDestination::Center);
	}
	else if (Found && Found->Region == Modal && DialogScroll)
	{
		DialogScroll->ScrollDescendantIntoView(Widget, false, EDescendantScrollDestination::Center);
	}
}

void SHoamatCreatorWidget::FocusItem(const FString& Id)
{
	if (const TSharedPtr<SWidget> Widget = Find(Id))
	{
		FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::Navigation);
		FocusId = Id;
	}
}

void SHoamatCreatorWidget::Focused(const TSharedRef<SWidget>& Widget)
{
	const FNavItem* Found = FindItem(&Widget.Get());
	if (!Found)
	{
		return;
	}
	FocusId = Found->Id;
	if (Found->Region == Content)
	{
		LastContentFocus = Found->Id;
		ContentBox->ScrollDescendantIntoView(Widget, false, EDescendantScrollDestination::IntoView, 36);
		if (Found->Entry)
		{
			OnView.ExecuteIfBound(Found->Entry->View);
		}
	}
	else if (Found->Region == Modal && DialogScroll)
	{
		DialogScroll->ScrollDescendantIntoView(Widget, false);
	}
}

TSharedPtr<SWidget> SHoamatCreatorWidget::Neighbour(const SWidget* From, EUINavigation Direction)
{
	const bool bModal = Dialog != EHoamatDialog::None;
	const FNavItem* Current = FindItem(From);
	const FString TabId = TEXT("tab.") + Page.ToString();

	// the items a direction can reach: those of the dialog, or all others
	TArray<const FNavItem*> All;
	for (const FNavItem& It : Items)
	{
		if ((It.Region == Modal) == bModal && It.Widget.IsValid() && It.Widget.Pin()->SupportsKeyboardFocus())
		{
			All.Add(&It);
		}
	}
	if (!All.Num())
	{
		return nullptr;
	}
	if (!Current)
	{
		return bModal ? All[0]->Widget.Pin() : Find(TabId);
	}
	if (Direction == EUINavigation::Next || Direction == EUINavigation::Previous)
	{
		const int32 At = All.IndexOfByKey(Current);
		return All[(At + (Direction == EUINavigation::Next ? 1 : All.Num() - 1)) % All.Num()]->Widget.Pin();
	}

	const auto First = [&All](int32 Region) -> TSharedPtr<SWidget>
	{
		const FNavItem* const* Found = All.FindByPredicate([Region](const FNavItem* It) { return It->Region == Region; });
		return Found ? (*Found)->Widget.Pin() : nullptr;
	};
	const auto BackToContent = [this, &First, &All]() -> TSharedPtr<SWidget>
	{
		if (const TSharedPtr<SWidget> Last = Find(LastContentFocus))
		{
			return Last;
		}
		const FNavItem* const* Value = All.FindByPredicate([](const FNavItem* It) { return It->Region == Content && !It->Id.StartsWith(TEXT("reset.")); });
		return Value ? (*Value)->Widget.Pin() : First(Content);
	};

	if (Direction == EUINavigation::Left || Direction == EUINavigation::Right)
	{
		const int32 Side = Direction == EUINavigation::Left ? -1 : 1;
		for (const FNavItem* It : All)
		{
			if (It->Region == Current->Region && It->Row == Current->Row && It->Col == Current->Col + Side)
			{
				return It->Widget.Pin();
			}
		}
		if (!bModal)
		{
			if (Current->Region == Tabs && Side > 0) { return BackToContent(); }
			if (Current->Region == Content) { return Side < 0 ? Find(TabId) : First(Tools); }
			if (Current->Region == Tools && Side < 0) { return BackToContent(); }
			if (Current->Region == Header && Side < 0) { return Find(TabId); }
		}
		return nullptr;
	}

	const int32 Side = Direction == EUINavigation::Up ? -1 : 1;
	// the nearest row in that direction, and in it the column closest to the current one
	const FNavItem* Best = nullptr;
	for (const FNavItem* It : All)
	{
		if (It->Region != Current->Region || (It->Row - Current->Row) * Side <= 0)
		{
			continue;
		}
		const int32 Distance = (It->Row - Current->Row) * Side;
		const int32 BestDistance = Best ? (Best->Row - Current->Row) * Side : MAX_int32;
		if (Distance < BestDistance || (Distance == BestDistance && FMath::Abs(It->Col - Current->Col) < FMath::Abs(Best->Col - Current->Col)))
		{
			Best = It;
		}
	}
	if (Best)
	{
		return Best->Widget.Pin();
	}
	if (!bModal)
	{
		if (Current->Region == Tabs && Side < 0) { return First(Header); }
		if (Current->Region == Header && Side > 0) { return Current->Col == 0 ? Find(TabId) : First(Content); }
		if (Current->Region == Content) { return Side < 0 ? First(Header) : First(Tools); }
		if (Current->Region == Tools && Side < 0) { return BackToContent(); }
	}
	return nullptr;
}

void SHoamatCreatorWidget::Rebuild()
{
	bDirty = false;
	BuiltPerson = Model->GetLook().Person;
	BuiltLanguage = Model->GetLanguage();
	const TArray<FName> Pages = Model->Pages();
	if (!Pages.Contains(Page))
	{
		Page = Pages.Num() ? Pages[0] : FName();
	}
	const float Offset = ContentBox->GetScrollOffset();
	const float DialogOffset = DialogScroll ? DialogScroll->GetScrollOffset() : 0;
	Items.Reset();
	NameBox.Reset();
	DialogScroll.Reset();
	BuildHeader();
	BuildTabs();
	BuildContent();
	BuildTools();
	BuildHints();
	BuildDialog();
	ContentBox->SetScrollOffset(Offset);
	if (DialogScroll)
	{
		DialogScroll->SetScrollOffset(DialogOffset);
	}

	// the widget with the focus is gone, put it on its successor
	if (Dialog == EHoamatDialog::Name && !bGamepad && FocusId == TEXT("name.box"))
	{
		FSlateApplication::Get().SetKeyboardFocus(NameBox, EFocusCause::SetDirectly);
		return;
	}
	TSharedPtr<SWidget> Wanted = Find(FocusId);
	const FNavItem* Found = Wanted ? FindItem(Wanted.Get()) : nullptr;
	if (!Found || (Found->Region == Modal) != (Dialog != EHoamatDialog::None) || !Wanted->SupportsKeyboardFocus())
	{
		Wanted = Neighbour(nullptr, EUINavigation::Down);
	}
	if (Wanted)
	{
		FSlateApplication::Get().SetKeyboardFocus(Wanted, EFocusCause::Navigation);
	}
}

void SHoamatCreatorWidget::BuildHeader()
{
	HeaderBox->ClearChildren();
	HeaderBox->AddSlot().AutoHeight().Padding(0, 0, 0, 2)
	[
		SNew(STextBlock).Text(FText::FromString(Model->T(TEXT("title")).ToUpper()))
		.Font(HoamatTheme::Spaced(13, "Bold", 260)).ColorAndOpacity(HoamatTheme::Accent())
	];
	HeaderBox->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 10)
	[
		Item(TEXT("name"), Header, 0, 0, SHoamatItem::FArguments().FontSize(28)
			.Text_Lambda([this] { return Model->GetName().IsEmpty() ? T(TEXT("unnamed")) : FText::FromString(Model->GetName()); })
			.OnPicked_Lambda([this] { Open(EHoamatDialog::Name); }))
	];
	TSharedRef<SHorizontalBox> Persons = SNew(SHorizontalBox);
	for (int32 Person = 0; Person < Model->NumPeople(); ++Person)
	{
		const FName Id = Model->PersonIdOf(Person);
		Persons->AddSlot().FillWidth(1).Padding(0, 0, 6, 0)
		[
			Item(TEXT("person.") + Id.ToString(), Header, 1, Person, SHoamatItem::FArguments().FontSize(16)
				.Text(FText::FromString(Model->Label(TEXT("people"), Id)))
				.Selected_Lambda([this, Person] { return Model->ShownPerson() == Person; })
				.OnPicked_Lambda([this, Person]
				{
					Model->SetPerson(Person);
					MarkDirty();
				}))
		];
	}
	HeaderBox->AddSlot().AutoHeight()[Persons];
}

void SHoamatCreatorWidget::BuildTabs()
{
	TabBox->ClearChildren();
	int32 Index = 0;
	for (const FName& Id : Model->Pages())
	{
		TabBox->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
		[
			Item(TEXT("tab.") + Id.ToString(), Tabs, Index++, 0, SHoamatItem::FArguments().Kind(EHoamatItem::Tab).FontSize(18)
				.Text(FText::FromString(Model->Label(TEXT("pages"), Id)))
				.Selected_Lambda([this, Id] { return Page == Id; })
				.OnPicked_Lambda([this, Id] { SetPage(Id); }))
		];
	}
}

void SHoamatCreatorWidget::BuildContent()
{
	ContentBox->ClearChildren();
	Row = 0;
	ContentBox->AddSlot().Padding(4, 2, 10, 0)
	[
		Words(FText::FromString(Model->Label(TEXT("pages"), Page)), 28, HoamatTheme::Text(), "Light")
	];
	const TArray<const FHoamatEntry*> Entries = Model->EntriesOf(Page);
	if (!Entries.Num())
	{
		ContentBox->AddSlot()[Words(T(TEXT("empty_page")), 13, HoamatTheme::Muted(), "Regular", 400)];
		return;
	}
	TArray<FName> Groups;
	for (const FHoamatEntry* Entry : Entries)
	{
		Groups.AddUnique(Entry->Group);
	}
	for (const FName& Group : Groups)
	{
		ContentBox->AddSlot().Padding(4, 20, 10, 8)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(FText::FromString(Model->Label(TEXT("groups"), Group).ToUpper()))
				.Font(HoamatTheme::Spaced(13)).ColorAndOpacity(HoamatTheme::Accent())
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
			[
				SNew(SBox).HeightOverride(1)[Plate(HoamatTheme::Hover(), FMargin(0), SNullWidget::NullWidget)]
			]
		];
		for (const FHoamatEntry* Entry : Entries)
		{
			if (Entry->Group != Group)
			{
				continue;
			}
			switch (Entry->Kind)
			{
			case EHoamatEntry::Slider: BuildSlider(*Entry); break;
			case EHoamatEntry::Choice: BuildChoice(*Entry); break;
			default: BuildColour(*Entry); break;
			}
		}
	}
}

void SHoamatCreatorWidget::BuildSlider(const FHoamatEntry& Entry)
{
	const FHoamatEntry* E = &Entry;
	const float Range = FMath::Max(Entry.Max - Entry.Min, KINDA_SMALL_NUMBER);
	const float Mark = (Entry.Default - Entry.Min) / Range;
	TSharedRef<SHoamatSlider> Slider = SNew(SHoamatSlider, static_cast<IHoamatItemHost*>(this))
		.Label(FText::FromString(FHoamatCatalog::Text(Entry.Label, Model->GetLanguage())))
		.Value_Lambda([this, E, Range] { return (Model->GetSlider(*E) - E->Min) / Range; })
		.ValueText_Lambda([this, E, Range]
		{
			// -100 to 100 for sliders with a middle, 0 to 100 for amounts
			const float Value = Model->GetSlider(*E);
			const int32 Shown = E->Min < 0 ? FMath::RoundToInt32(100 * Value / FMath::Max(Value < 0 ? -E->Min : E->Max, KINDA_SMALL_NUMBER))
				: FMath::RoundToInt32(100 * (Value - E->Min) / Range);
			return FText::FromString(E->Min < 0 && Shown > 0 ? FString::Printf(TEXT("+%d"), Shown) : FString::FromInt(Shown));
		})
		.Mark(Mark)
		.OnValue_Lambda([this, E, Range, Mark](float At)
		{
			Model->SetSlider(*E, FMath::Abs(At - Mark) < 0.015f ? E->Default : E->Min + At * Range);
			OnView.ExecuteIfBound(E->View);
		})
		.OnStep_Lambda([this, E, Range](int32 Direction)
		{
			// steps counted from the default, so that it can always be hit again
			const float Step = Range / SliderSteps;
			const int32 At = FMath::RoundToInt32((Model->GetSlider(*E) - E->Default) / Step);
			Model->SetSlider(*E, E->Default + (At + Direction) * Step);
			OnView.ExecuteIfBound(E->View);
		})
		.OnBegin_Lambda([this] { Model->BeginGesture(); })
		.OnEnd_Lambda([this] { Model->EndGesture(); });

	const FString Id = Entry.Id.ToString();
	Register(Slider, TEXT("slider.") + Id, Content, Row, 0, E);
	ContentBox->AddSlot().Padding(0, 1, 10, 1)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)[Slider]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(6, 0, 0, 2)
		[
			SNew(SBox).WidthOverride(96)
			[
				Item(TEXT("reset.") + Id, Content, Row, 1, SHoamatItem::FArguments().FontSize(13).Focusable(false)
					.Text(T(TEXT("reset")))
					.Active_Lambda([this, E] { return Model->IsChanged(*E); })
					.OnPicked_Lambda([this, E] { Model->Reset(*E); }), E)
			]
		]
	];
	++Row;
}

void SHoamatCreatorWidget::BuildEntryTitle(const FHoamatEntry& Entry)
{
	const FHoamatEntry* E = &Entry;
	const FString Id = Entry.Id.ToString();
	ContentBox->AddSlot().Padding(12, 8, 10, 4)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
		[
			Words(FText::FromString(FHoamatCatalog::Text(Entry.Label, Model->GetLanguage())), 16, HoamatTheme::Text())
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(96)
			[
				Item(TEXT("reset.") + Id, Content, Row, 0, SHoamatItem::FArguments().FontSize(13)
					.Text(T(TEXT("reset")))
					.Active_Lambda([this, E] { return Model->IsChanged(*E); })
					.OnPicked_Lambda([this, E] { Model->Reset(*E); }), E)
			]
		]
	];
	++Row;
}

TSharedPtr<FSlateBrush> SHoamatCreatorWidget::Thumb(FName Entry, FName Option)
{
	const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Characters/Catalog/Thumbs")
		/ Entry.ToString() / Option.ToString() + TEXT(".png");
	if (const TSharedPtr<FSlateBrush>* Known = Thumbs.Find(File))
	{
		return *Known;
	}
	// the pictures are made on every computer, so they may be missing: then the tile has only its name
	return Thumbs.Add(File, FPaths::FileExists(File)
		? MakeShared<FSlateDynamicImageBrush>(FName(*File), FVector2f(128, 128)).ToSharedPtr() : nullptr);
}

void SHoamatCreatorWidget::BuildChoice(const FHoamatEntry& Entry)
{
	BuildEntryTitle(Entry);
	const FHoamatEntry* E = &Entry;
	const int32 Columns = FMath::Max<int32>(Number(Model->Settings(), TEXT("ui"), TEXT("tileColumns"), 3), 1);
	const TArray<const FHoamatOption*> Options = Model->OptionsOf(Entry);
	for (int32 First = 0; First < Options.Num(); First += Columns)
	{
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < Columns; ++Col)
		{
			if (!Options.IsValidIndex(First + Col))
			{
				Line->AddSlot().FillWidth(1)[SNew(SSpacer)];
				continue;
			}
			const FHoamatOption& Option = *Options[First + Col];
			const FName Id = Option.Id;
			Line->AddSlot().FillWidth(1).Padding(3)
			[
				Item(TEXT("tile.") + Entry.Id.ToString() + TEXT(".") + Id.ToString(), Content, Row, Col, SHoamatItem::FArguments()
					.Kind(EHoamatItem::Tile).FontSize(15)
					.Text(FText::FromString(FHoamatCatalog::Text(Option.Label, Model->GetLanguage())))
					.Swatch(Option.Swatch)
					.Picture(Thumb(Entry.Id, Id))
					.Selected_Lambda([this, E, Id] { return Model->GetChoice(*E) == Id; })
					.OnPicked_Lambda([this, E, Id]
					{
						Model->SetChoice(*E, Id);
						OnView.ExecuteIfBound(E->View);
					}), E)
			];
		}
		ContentBox->AddSlot().Padding(5, 0, 7, 0)[Line];
		++Row;
	}
}

void SHoamatCreatorWidget::BuildColour(const FHoamatEntry& Entry)
{
	BuildEntryTitle(Entry);
	const FHoamatEntry* E = &Entry;
	TArray<FLinearColor> Colours;
	for (const FHoamatOption* Option : Model->OptionsOf(Entry))
	{
		if (Option->Swatch)
		{
			Colours.Add(*Option->Swatch);
		}
	}
	if (!Colours.Num())
	{
		Colours = Model->Palette();
	}
	const int32 Columns = FMath::Max<int32>(Number(Model->Settings(), TEXT("ui"), TEXT("swatchColumns"), 8), 1);
	for (int32 First = 0; First < Colours.Num(); First += Columns)
	{
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < Columns && Colours.IsValidIndex(First + Col); ++Col)
		{
			const FLinearColor Colour = Colours[First + Col];
			Line->AddSlot().AutoWidth().Padding(2)
			[
				Item(FString::Printf(TEXT("swatch.%s.%d"), *Entry.Id.ToString(), First + Col), Content, Row, Col, SHoamatItem::FArguments()
					.Kind(EHoamatItem::Swatch).Swatch(Colour)
					.Selected_Lambda([this, E, Colour] { return Model->GetColour(*E).Equals(Colour, 0.004f); })
					.OnPicked_Lambda([this, E, Colour]
					{
						Model->SetColour(*E, Colour);
						OnView.ExecuteIfBound(E->View);
					}), E)
			];
		}
		ContentBox->AddSlot().Padding(8, 0, 10, 0)[Line];
		++Row;
	}

	const FName Id = Entry.Id;
	ContentBox->AddSlot().Padding(10, 4, 10, 4).HAlign(HAlign_Left)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			Item(TEXT("custom.") + Id.ToString(), Content, Row, 0, SHoamatItem::FArguments().FontSize(15)
				.Text(T(TEXT("custom_colour")))
				.Selected_Lambda([this, Id] { return CustomOpen.Contains(Id); })
				.OnPicked_Lambda([this, Id]
				{
					if (!CustomOpen.Remove(Id))
					{
						CustomOpen.Add(Id);
					}
					MarkDirty();
				}), E)
		]
		// the colour in use, also when it is none of the swatches
		+ SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 0, 0).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(70).HeightOverride(28)
			[
				SNew(SBorder).BorderImage(HoamatTheme::Box()).BorderBackgroundColor_Lambda([this, E] { return FSlateColor(Model->GetColour(*E)); })
			]
		]
	];
	++Row;
	if (CustomOpen.Contains(Id))
	{
		BuildHsv(Entry);
	}
}

void SHoamatCreatorWidget::BuildHsv(const FHoamatEntry& Entry)
{
	const FHoamatEntry* E = &Entry;
	// the kept hue counts as long as it still gives the colour in use
	const auto Current = [this, E]
	{
		const FLinearColor Colour = Model->GetColour(*E);
		const FLinearColor* Kept = Hsv.Find(E->Id);
		if (Kept && FromHsv(Kept->R, Kept->G, Kept->B).Equals(Colour, 0.004f))
		{
			return *Kept;
		}
		return ToHsv(Colour);
	};
	const TCHAR* Names[] = { TEXT("hue"), TEXT("saturation"), TEXT("brightness") };
	for (int32 Channel = 0; Channel < 3; ++Channel)
	{
		const float Full = Channel == 0 ? 359.9f : 1;
		const auto Set = [this, E, Current, Channel](float Value)
		{
			FLinearColor New = Current();
			New.Component(Channel) = Value;
			Hsv.Add(E->Id, New);
			Model->SetColour(*E, FromHsv(New.R, New.G, New.B));
			OnView.ExecuteIfBound(E->View);
		};
		TSharedRef<SHoamatSlider> Slider = SNew(SHoamatSlider, static_cast<IHoamatItemHost*>(this))
			.Label(T(Names[Channel]))
			.Value_Lambda([Current, Channel, Full] { return Current().Component(Channel) / Full; })
			.ValueText_Lambda([Current, Channel] { return FText::AsNumber(FMath::RoundToInt32(Current().Component(Channel) * (Channel == 0 ? 1 : 100))); })
			.Gradient_Lambda([Current, Channel]
			{
				const FLinearColor Now = Current();
				TArray<FLinearColor> Out;
				for (int32 Step = 0; Step <= 6; ++Step)
				{
					const float At = Step / 6.f;
					Out.Add(Channel == 0 ? FromHsv(At * 359.9f, FMath::Max(Now.G, 0.5f), FMath::Max(Now.B, 0.6f))
						: Channel == 1 ? FromHsv(Now.R, At, FMath::Max(Now.B, 0.3f)) : FromHsv(Now.R, Now.G, At));
				}
				return Out;
			})
			.OnValue_Lambda([Set, Full](float At) { Set(At * Full); })
			.OnStep_Lambda([Set, Current, Channel, Full](int32 Direction)
			{
				Set(FMath::Clamp(Current().Component(Channel) + Direction * Full / SliderSteps, 0.f, Full));
			})
			.OnBegin_Lambda([this] { Model->BeginGesture(); })
			.OnEnd_Lambda([this] { Model->EndGesture(); });
		Register(Slider, FString::Printf(TEXT("hsv.%s.%d"), *Entry.Id.ToString(), Channel), Content, Row++, 0, E);
		ContentBox->AddSlot().Padding(0, 1, 10, 1)[Slider];
	}
}

void SHoamatCreatorWidget::BuildTools()
{
	ToolBox->ClearChildren();
	int32 Col = 0;
	TSharedPtr<SHorizontalBox> Group;
	const auto Start = [this, &Group] { ToolBox->AddSlot()[SAssignNew(Group, SHorizontalBox)]; };
	const auto Add = [this, &Col, &Group](const TCHAR* Key, TFunction<void()> Do, TAttribute<bool> Active = true,
		TAttribute<bool> Selected = false, bool bPrimary = false)
	{
		Group->AddSlot().AutoWidth().Padding(3, 0)
		[
			Item(FString(TEXT("btn.")) + Key, Tools, 0, Col++, SHoamatItem::FArguments().FontSize(15).Primary(bPrimary)
				.Text(T(Key)).Active(Active).Selected(Selected).OnPicked_Lambda([Do] { Do(); }))
		];
	};
	Start();
	Add(TEXT("undo"), [this] { Model->Undo(); }, TAttribute<bool>::CreateLambda([this] { return Model->CanUndo(); }));
	Add(TEXT("redo"), [this] { Model->Redo(); }, TAttribute<bool>::CreateLambda([this] { return Model->CanRedo(); }));
	Add(TEXT("compare"), [this] { Model->SetCompare(!Model->IsComparing()); }, true,
		TAttribute<bool>::CreateLambda([this] { return Model->IsComparing(); }));
	Start();
	Add(TEXT("random"), [this] { Model->Randomise(FMath::Rand()); });
	Add(TEXT("presets"), [this] { Open(EHoamatDialog::Presets); });
	Start();
	Add(TEXT("reset_page"), [this] { Model->ResetPage(Page); });
	Add(TEXT("reset_all"), [this] { Model->ResetAll(); });
	Start();
	if (!Light.Get(NAME_None).IsNone())
	{
		Group->AddSlot().AutoWidth().Padding(3, 0)
		[
			Item(TEXT("btn.light"), Tools, 0, Col++, SHoamatItem::FArguments().FontSize(15)
				.Text_Lambda([this] { return T(*(TEXT("light_") + Light.Get(NAME_None).ToString())); })
				.OnPicked_Lambda([this] { OnNextLight.ExecuteIfBound(); }))
		];
	}
	Add(TEXT("settings"), [this] { Open(EHoamatDialog::Settings); });
	Add(TEXT("characters"), [this] { Open(EHoamatDialog::Characters); }, true, false, true);
}

/** The keys or buttons of the input in use, each as a cap with what it does */
void SHoamatCreatorWidget::BuildHints()
{
	HintBox->ClearChildren();
	bBuiltGamepad = bGamepad;
	const TArray<TSharedPtr<FJsonValue>>* Hints = nullptr;
	if (!Model->Settings().TryGetArrayField(bGamepad ? TEXT("hintsPad") : TEXT("hintsMouse"), Hints))
	{
		return;
	}
	for (const TSharedPtr<FJsonValue>& Hint : *Hints)
	{
		const auto Read = [this, &Hint](const TCHAR* Field)
		{
			TMap<FString, FString> Label;
			const TSharedPtr<FJsonObject>* Texts = nullptr;
			if (Hint->AsObject()->TryGetObjectField(Field, Texts))
			{
				for (const auto& Value : (*Texts)->Values)
				{
					Label.Add(FString(*Value.Key), Value.Value->AsString());
				}
			}
			return FText::FromString(FHoamatCatalog::Text(Label, Model->GetLanguage()));
		};
		HintBox->AddSlot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Plate(HoamatTheme::Text(), FMargin(8, 2), Words(Read(TEXT("key")), 12, HoamatTheme::Rail().CopyWithNewOpacity(1), "Bold"))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(7, 0, 0, 0)
			[
				Words(Read(TEXT("text")), 13, HoamatTheme::Text())
			]
		];
	}
}

void SHoamatCreatorWidget::BuildDialog()
{
	if (Dialog == EHoamatDialog::None)
	{
		DialogBox->SetContent(SNullWidget::NullWidget);
		DialogBox->SetVisibility(EVisibility::Collapsed);
		return;
	}
	Row = 0;
	TSharedRef<SWidget> Body = Dialog == EHoamatDialog::Presets ? BuildPresets()
		: Dialog == EHoamatDialog::Characters ? BuildCharacters()
		: Dialog == EHoamatDialog::Name ? BuildNameDialog()
		: Dialog == EHoamatDialog::Settings ? BuildSettings() : BuildConfirm();
	static const FSlateRoundedBoxBrush Frame(FLinearColor::White, 8);
	static const FSlateRoundedBoxBrush Scrim(FLinearColor::White, 0);
	DialogBox->SetVisibility(EVisibility::Visible);
	DialogBox->SetContent(
		// takes every click, so nothing behind the dialog can be used
		SNew(SBorder).BorderImage(&Scrim).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.6f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
		.Padding(24)
		[
			SNew(SBorder).BorderImage(&Frame).BorderBackgroundColor(HoamatTheme::Hex(TEXT("1F1D1A"))).Padding(32)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
				[
					SNew(SBox).HeightOverride(3).WidthOverride(64).HAlign(HAlign_Left)
					[
						SNew(SBox).WidthOverride(64)[Plate(HoamatTheme::Accent(), FMargin(0), SNullWidget::NullWidget)]
					]
				]
				+ SVerticalBox::Slot().AutoHeight()[Body]
			]
		]);
}

TSharedRef<SWidget> SHoamatCreatorWidget::BuildPresets()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 14)[Words(T(TEXT("presets")), 26, HoamatTheme::Text(), "Light")];
	for (int32 First = 0; First < Model->NumPresets(); First += 3)
	{
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Index = First; Index < First + 3; ++Index)
		{
			if (Index >= Model->NumPresets())
			{
				Line->AddSlot().FillWidth(1)[SNew(SSpacer)];
				continue;
			}
			Line->AddSlot().FillWidth(1).Padding(4)
			[
				Item(FString::Printf(TEXT("preset.%d"), Index), Modal, Row, Index - First, SHoamatItem::FArguments().Kind(EHoamatItem::Tile)
					.Text(FText::FromString(Model->PresetLabel(Index)))
					.OnPicked_Lambda([this, Index]
					{
						Model->ApplyPreset(Index);
						CloseDialog();
					}))
			];
		}
		Box->AddSlot().AutoHeight()[Line];
		++Row;
	}
	Box->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 14, 0, 0)
	[
		Item(TEXT("close"), Modal, Row, 0, SHoamatItem::FArguments().Text(T(TEXT("close"))).OnPicked_Lambda([this] { CloseDialog(); }))
	];
	return SNew(SBox).WidthOverride(520)[Box];
}

TSharedRef<SWidget> SHoamatCreatorWidget::BuildCharacters()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 14)[Words(T(TEXT("characters")), 26, HoamatTheme::Text(), "Light")];
	Box->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 10)
	[
		Item(TEXT("save.new"), Modal, Row++, 0, SHoamatItem::FArguments().Text(T(TEXT("save_new"))).OnPicked_Lambda([this]
		{
			Say(Model->SaveAsNew() ? TEXT("saved") : TEXT("save_failed"), Model->GetName());
			MarkDirty();
		}))
	];
	SAssignNew(DialogScroll, SScrollBox);
	const TArray<FHoamatSavedCharacter>& Saved = Model->Saved();
	if (!Saved.Num())
	{
		DialogScroll->AddSlot().Padding(0, 8)[Words(T(TEXT("no_saves")), 15, HoamatTheme::Muted())];
	}
	for (int32 Index = 0; Index < Saved.Num(); ++Index)
	{
		const FString Name = Saved[Index].Name;
		const FString Detail = Model->Label(TEXT("people"), Saved[Index].Person) + TEXT("  ·  ") + Saved[Index].Saved.ToString(TEXT("%d.%m.%Y %H:%M"));
		const auto Button = [this, Index](const TCHAR* Kind, const TCHAR* Key, int32 Col, TFunction<void()> Do)
		{
			return Item(FString::Printf(TEXT("save.%s.%d"), Kind, Index), Modal, Row, Col, SHoamatItem::FArguments().FontSize(14)
				.Text(T(Key)).OnPicked_Lambda([Do] { Do(); }));
		};
		DialogScroll->AddSlot().Padding(0, 3, 10, 3)
		[
			Plate(HoamatTheme::Rail(), FMargin(12, 8),
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Words(FText::FromString(Name), 17, HoamatTheme::Text(), "Bold")]
					+ SVerticalBox::Slot().AutoHeight()[Words(FText::FromString(Detail), 13, HoamatTheme::Muted())]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
				[
					Button(TEXT("load"), TEXT("load"), 0, [this, Index, Name]
					{
						if (Model->Load(Index))
						{
							Say(TEXT("loaded"), Name);
							CloseDialog();
						}
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
				[
					Button(TEXT("over"), TEXT("overwrite"), 1, [this, Index, Name]
					{
						Confirm(FText::FromString(Model->T(TEXT("confirm_overwrite")).Replace(TEXT("{0}"), *Name)), TEXT("yes_overwrite"),
							[this, Index]
							{
								Say(Model->Overwrite(Index) ? TEXT("saved") : TEXT("save_failed"), Model->GetName());
							});
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
				[
					Button(TEXT("del"), TEXT("delete"), 2, [this, Index, Name]
					{
						Confirm(FText::FromString(Model->T(TEXT("confirm_delete")).Replace(TEXT("{0}"), *Name)), TEXT("yes_delete"),
							[this, Index, Name]
							{
								Say(Model->Delete(Index) ? TEXT("deleted") : TEXT("save_failed"), Name);
							});
					})
				])
		];
		++Row;
	}
	Box->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(380)[DialogScroll.ToSharedRef()]];
	Box->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 14, 0, 0)
	[
		Item(TEXT("close"), Modal, Row, 0, SHoamatItem::FArguments().Text(T(TEXT("close"))).OnPicked_Lambda([this] { CloseDialog(); }))
	];
	return SNew(SBox).WidthOverride(640)[Box];
}

TSharedRef<SWidget> SHoamatCreatorWidget::BuildConfirm()
{
	const auto Button = [this](const TCHAR* Id, const FString& Key, int32 Col, TFunction<void()> Do)
	{
		return Item(Id, Modal, 0, Col, SHoamatItem::FArguments().Text(FText::FromString(Model->T(*Key))).OnPicked_Lambda([Do] { Do(); }));
	};
	return SNew(SBox).WidthOverride(440)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)[Words(ConfirmText, 17, HoamatTheme::Text(), "Regular", 430)]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[Button(TEXT("confirm.no"), TEXT("cancel"), 0, [this] { CloseDialog(); })]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
			[
				Button(TEXT("confirm.yes"), ConfirmYes, 1, [this]
				{
					const TFunction<void()> Action = ConfirmAction;
					CloseDialog();
					if (Action)
					{
						Action();
					}
				})
			]
		]
	];
}

TSharedRef<SWidget> SHoamatCreatorWidget::BuildNameDialog()
{
	// letters on screen, so that a name can be typed with a gamepad too
	static const TCHAR* Lines[] = { TEXT("abcdefghij"), TEXT("klmnopqrst"), TEXT("uvwxyzäöüß"), TEXT("àèéìòù'-.") };
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 14)[Words(T(TEXT("name")), 26, HoamatTheme::Text(), "Light")];
	const FString Before = NameBox ? NameBox->GetText().ToString() : Model->GetName();
	static const FEditableTextBoxStyle Field = []
	{
		FEditableTextBoxStyle Style = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		const FSlateRoundedBoxBrush Plain(HoamatTheme::Rail(), 4, HoamatTheme::Muted(), 1);
		const FSlateRoundedBoxBrush Lit(HoamatTheme::Rail(), 4, HoamatTheme::Accent(), 2);
		Style.SetBackgroundImageNormal(Plain).SetBackgroundImageHovered(Plain).SetBackgroundImageFocused(Lit);
		Style.SetForegroundColor(HoamatTheme::Text()).SetFocusedForegroundColor(HoamatTheme::Text());
		return Style;
	}();
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
	[
		SAssignNew(NameBox, SEditableTextBox)
		.Style(&Field)
		.Text(FText::FromString(Model->GetName()))
		.Font(HoamatTheme::Font(16))
		.OnTextChanged_Lambda([this](const FText& Text) { Model->SetName(Text.ToString()); })
		.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How)
		{
			if (How == ETextCommit::OnEnter)
			{
				AcceptName();
			}
		})
	];
	const auto Type = [this](const FString& Letter)
	{
		const FString Name = Model->GetName();
		const FString Added = bShift || Name.IsEmpty() || Name.EndsWith(TEXT(" ")) ? Letter.ToUpper() : Letter;
		NameBox->SetText(FText::FromString((NameBox->GetText().ToString() + Added).Left(32)));
		if (bShift)
		{
			bShift = false;
		}
	};
	for (const TCHAR* Letters : Lines)
	{
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Col = 0; Letters[Col]; ++Col)
		{
			const FString Letter = FString::Chr(Letters[Col]);
			Line->AddSlot().AutoWidth().Padding(2)
			[
				SNew(SBox).WidthOverride(44)
				[
					Item(TEXT("key.") + Letter, Modal, Row, Col, SHoamatItem::FArguments().FontSize(14)
						.Text_Lambda([this, Letter] { return FText::FromString(bShift ? Letter.ToUpper() : Letter); })
						.OnPicked_Lambda([Type, Letter] { Type(Letter); }))
				]
			];
		}
		Box->AddSlot().AutoHeight()[Line];
		++Row;
	}
	const auto Button = [this](const TCHAR* Id, const TCHAR* Key, int32 Col, TFunction<void()> Do, TAttribute<bool> Selected = false)
	{
		return Item(Id, Modal, Row, Col, SHoamatItem::FArguments().FontSize(14).Text(T(Key)).Selected(Selected).OnPicked_Lambda([Do] { Do(); }));
	};
	Box->AddSlot().AutoHeight().Padding(0, 6, 0, 0)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(2)
		[
			Button(TEXT("key.shift"), TEXT("shift"), 0, [this] { bShift = !bShift; }, TAttribute<bool>::CreateLambda([this] { return bShift; }))
		]
		+ SHorizontalBox::Slot().FillWidth(1).Padding(2)
		[
			Button(TEXT("key.space"), TEXT("space"), 1, [this] { NameBox->SetText(FText::FromString((NameBox->GetText().ToString() + TEXT(" ")).Left(32))); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2)
		[
			Button(TEXT("key.backspace"), TEXT("backspace"), 2, [this] { NameBox->SetText(FText::FromString(NameBox->GetText().ToString().LeftChop(1))); })
		]
	];
	++Row;
	Box->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 14, 0, 0)
	[
		Button(TEXT("name.ok"), TEXT("ok"), 0, [this] { AcceptName(); })
	];
	return Box;
}

TSharedRef<SWidget> SHoamatCreatorWidget::BuildSettings()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 14)[Words(T(TEXT("settings")), 26, HoamatTheme::Text(), "Light")];
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[Words(T(TEXT("language")), 14, HoamatTheme::Muted())];
	TSharedRef<SHorizontalBox> Languages = SNew(SHorizontalBox);
	const TCHAR* Codes[] = { TEXT("en"), TEXT("de"), TEXT("it") };
	for (int32 Col = 0; Col < 3; ++Col)
	{
		const FString Code = Codes[Col];
		Languages->AddSlot().FillWidth(1).Padding(3)
		[
			Item(TEXT("lang.") + Code, Modal, Row, Col, SHoamatItem::FArguments()
				.Text(FText::FromString(Model->Label(TEXT("languages"), *Code)))
				.Selected_Lambda([this, Code] { return Model->GetLanguage() == Code; })
				.OnPicked_Lambda([this, Code]
				{
					Model->SetLanguage(Code);
					MarkDirty();
				}))
		];
	}
	Box->AddSlot().AutoHeight()[Languages];
	++Row;
	Box->AddSlot().AutoHeight().Padding(0, 14, 0, 6)[Words(T(TEXT("ui_scale")), 14, HoamatTheme::Muted())];
	TSharedRef<SHorizontalBox> Sizes = SNew(SHorizontalBox);
	const TSharedPtr<FJsonObject>* Ui = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Scales = nullptr;
	if (Model->Settings().TryGetObjectField(TEXT("ui"), Ui) && (*Ui)->TryGetArrayField(TEXT("scales"), Scales))
	{
		for (int32 Col = 0; Col < Scales->Num(); ++Col)
		{
			const float Value = (*Scales)[Col]->AsNumber();
			Sizes->AddSlot().FillWidth(1).Padding(3)
			[
				Item(FString::Printf(TEXT("scale.%d"), Col), Modal, Row, Col, SHoamatItem::FArguments()
					.Text(FText::FromString(FString::Printf(TEXT("%d %%"), FMath::RoundToInt32(Value * 100))))
					.Selected_Lambda([this, Value] { return FMath::IsNearlyEqual(Model->GetUiScale(), Value, 0.01f); })
					.OnPicked_Lambda([this, Value] { Model->SetUiScale(Value); }))
			];
		}
	}
	Box->AddSlot().AutoHeight()[Sizes];
	++Row;
	Box->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0, 16, 0, 0)
	[
		Item(TEXT("close"), Modal, Row, 0, SHoamatItem::FArguments().Text(T(TEXT("close"))).OnPicked_Lambda([this] { CloseDialog(); }))
	];
	return SNew(SBox).WidthOverride(460)[Box];
}

void SHoamatCreatorWidget::SetPage(FName NewPage)
{
	if (Page != NewPage)
	{
		Page = NewPage;
		LastContentFocus.Reset();
		ContentBox->SetScrollOffset(0);
		PageShown = 0;
		MarkDirty();
		const TArray<const FHoamatEntry*> Entries = Model->EntriesOf(Page);
		OnView.ExecuteIfBound(Entries.Num() ? Entries[0]->View : FName(TEXT("full")));
	}
}

void SHoamatCreatorWidget::StepPage(int32 Direction)
{
	const TArray<FName> Pages = Model->Pages();
	if (Pages.Num())
	{
		SetPage(Pages[(Pages.Find(Page) + Direction + Pages.Num()) % Pages.Num()]);
		FocusId = TEXT("tab.") + Page.ToString();
	}
}

void SHoamatCreatorWidget::Open(EHoamatDialog NewDialog)
{
	if (Dialog == EHoamatDialog::None)
	{
		ReturnFocus = FocusId;
	}
	Model->EndGesture();
	Dialog = NewDialog;
	FocusId = NewDialog == EHoamatDialog::Characters ? TEXT("save.new")
		: NewDialog == EHoamatDialog::Confirm ? TEXT("confirm.no")
		: NewDialog == EHoamatDialog::Name ? (bGamepad ? TEXT("key.a") : TEXT("name.box"))
		: NewDialog == EHoamatDialog::Presets ? TEXT("preset.0") : TEXT("lang.") + Model->GetLanguage();
	bShift = Model->GetName().IsEmpty();
	NameBox.Reset();
	MarkDirty();
}

void SHoamatCreatorWidget::Confirm(const FText& Text, const FString& Yes, TFunction<void()> Action)
{
	ConfirmText = Text;
	ConfirmYes = Yes;
	ConfirmAction = MoveTemp(Action);
	ReturnDialog = Dialog;
	const FString Return = FocusId;
	Open(EHoamatDialog::Confirm);
	// back to the button that asked
	ConfirmReturnFocus = Return;
}

void SHoamatCreatorWidget::CloseDialog()
{
	if (Dialog == EHoamatDialog::Confirm)
	{
		Dialog = ReturnDialog;
		FocusId = ConfirmReturnFocus;
		ConfirmAction = nullptr;
	}
	else
	{
		Dialog = EHoamatDialog::None;
		FocusId = ReturnFocus;
	}
	MarkDirty();
}

void SHoamatCreatorWidget::AcceptName()
{
	CloseDialog();
}

void SHoamatCreatorWidget::Say(const TCHAR* Key, const FString& Argument)
{
	Status = FText::FromString(Model->T(Key).Replace(TEXT("{0}"), *Argument));
	StatusUntil = FPlatformTime::Seconds() + 3;
}

void SHoamatCreatorWidget::Tick(const FGeometry& Geometry, const double Time, const float DeltaTime)
{
	// our own scale: by the height of the screen and the choice of the player, whatever the engine applies
	Pixels = Geometry.GetAbsoluteSize();
	if (Pixels.X > 0 && Pixels.Y > 0 && Geometry.Scale > 0)
	{
		const float PanelWidth = Number(Model->Settings(), TEXT("ui"), TEXT("panelWidth"), 660);
		const float MinScale = Number(Model->Settings(), TEXT("ui"), TEXT("minScale"), 0.8);
		float Wanted = FMath::Max<float>(Pixels.Y / 1080, MinScale) * Model->GetUiScale();
		// the character must stay visible
		Wanted = FMath::Min<float>(Wanted, 0.52f * Pixels.X / PanelWidth);
		Scale = Wanted / Geometry.Scale;
		Fraction = PanelWidth * Wanted / Pixels.X;
	}
	if (bDirty || Model->GetLook().Person != BuiltPerson || Model->GetLanguage() != BuiltLanguage)
	{
		Rebuild();
	}
	else if (bGamepad != bBuiltGamepad)
	{
		BuildHints();
	}
	PageShown = FMath::Min(PageShown + DeltaTime * 6, 1.f);
	ContentBox->SetRenderOpacity(PageShown);
	ContentBox->SetRenderTransform(FSlateRenderTransform(FVector2D((1 - PageShown) * -18, 0)));
	Panel->SetRenderOpacity(Model->IsComparing() ? 0.4f : 1);
}

FReply SHoamatCreatorWidget::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	// a click beside the buttons must not take the focus away from the screen
	return FReply::Handled();
}

FReply SHoamatCreatorWidget::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	bGamepad = Event.GetKey().IsGamepadKey();
	return FReply::Unhandled();
}

FNavigationReply SHoamatCreatorWidget::OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event)
{
	// from the text box or from nowhere
	const TSharedPtr<SWidget> Next = Neighbour(nullptr, Event.GetNavigationType());
	return Next ? FNavigationReply::Explicit(Next) : FNavigationReply::Stop();
}

FReply SHoamatCreatorWidget::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	const bool bBack = Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right;
	if (Dialog != EHoamatDialog::None)
	{
		if (bBack)
		{
			CloseDialog();
			return FReply::Handled();
		}
		// arrows and D-pad go on to become navigation, the shortcuts of the screen behind do not work
		return FSlateApplication::Get().GetNavigationDirectionFromKey(Event) == EUINavigation::Invalid ? FReply::Handled() : FReply::Unhandled();
	}
	if (bBack)
	{
		FocusItem(TEXT("tab.") + Page.ToString());
	}
	else if (Key == EKeys::Q || Key == EKeys::PageUp || Key == EKeys::Gamepad_LeftShoulder)
	{
		StepPage(-1);
	}
	else if (Key == EKeys::E || Key == EKeys::PageDown || Key == EKeys::Gamepad_RightShoulder)
	{
		StepPage(1);
	}
	else if ((Event.IsControlDown() && Key == EKeys::Y) || (Event.IsControlDown() && Event.IsShiftDown() && Key == EKeys::Z)
		|| Key == EKeys::Gamepad_RightThumbstick)
	{
		Model->Redo();
	}
	else if ((Event.IsControlDown() && Key == EKeys::Z) || Key == EKeys::Gamepad_LeftThumbstick)
	{
		Model->Undo();
	}
	else if (Key == EKeys::R || Key == EKeys::Delete || Key == EKeys::Gamepad_FaceButton_Left)
	{
		const TSharedPtr<SWidget> Widget = Find(FocusId);
		const FNavItem* Found = Widget ? FindItem(Widget.Get()) : nullptr;
		if (Found && Found->Entry)
		{
			Model->Reset(*Found->Entry);
		}
	}
	else if (Key == EKeys::C || Key == EKeys::Gamepad_Special_Left)
	{
		Model->SetCompare(!Model->IsComparing());
	}
	else if (Key == EKeys::Gamepad_FaceButton_Top)
	{
		Model->Randomise(FMath::Rand());
	}
	else if (Key == EKeys::Gamepad_Special_Right || (Event.IsControlDown() && Key == EKeys::S))
	{
		Open(EHoamatDialog::Characters);
	}
	else if (Key == EKeys::Add || Key == EKeys::Equals)
	{
		PendingZoom += 1;
	}
	else if (Key == EKeys::Subtract || Key == EKeys::Hyphen)
	{
		PendingZoom -= 1;
	}
	else if (Key == EKeys::Comma)
	{
		PendingTurn -= 15;
	}
	else if (Key == EKeys::Period)
	{
		PendingTurn += 15;
	}
	else
	{
		return FReply::Unhandled();
	}
	return FReply::Handled();
}

FReply SHoamatCreatorWidget::OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event)
{
	const FKey Key = Event.GetKey();
	const float Value = FMath::Abs(Event.GetAnalogValue()) < DeadZone ? 0 : Event.GetAnalogValue();
	if (Value != 0)
	{
		bGamepad = true;
	}
	if (Key == EKeys::Gamepad_RightX)
	{
		StickTurn = Value;
	}
	else if (Key == EKeys::Gamepad_RightY)
	{
		StickTilt = Value;
	}
	else if (Key == EKeys::Gamepad_RightTriggerAxis)
	{
		StickZoomIn = Value;
	}
	else if (Key == EKeys::Gamepad_LeftTriggerAxis)
	{
		StickZoomOut = Value;
	}
	else
	{
		return FReply::Unhandled();
	}
	return FReply::Handled();
}

float SHoamatCreatorWidget::ToolFraction() const
{
	const float Screen = GetTickSpaceGeometry().GetAbsoluteSize().Y;
	const float Margin = 12 * Scale;
	return Screen > 0 ? FMath::Min((ToolArea->GetTickSpaceGeometry().GetAbsoluteSize().Y + Margin) / Screen, 0.38f) : 0;
}

void SHoamatCreatorWidget::TakeCameraInput(float DeltaTime, float& Turn, float& Tilt, float& Zoom)
{
	Turn = PendingTurn + StickTurn * StickTurnSpeed * DeltaTime;
	Zoom = PendingZoom + (StickZoomIn - StickZoomOut) * 6 * DeltaTime;
	Tilt = PendingTilt + StickTilt * StickTiltSpeed * DeltaTime;
	PendingTurn = 0;
	PendingTilt = 0;
	PendingZoom = 0;
}
