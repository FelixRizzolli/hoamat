#include "HoamatCreatorItems.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr float Corner = 4;
	/** Height and side margin of the track of a slider */
	constexpr float TrackBottom = 17;
	constexpr float TrackSide = 14;

	void Fill(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2D& At, const FVector2D& Size,
		const FSlateBrush* Brush, const FLinearColor& Colour)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(At))), Brush,
			ESlateDrawEffect::None, Colour);
	}
}

const FSlateBrush* HoamatTheme::Box()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, Corner);
	return &Brush;
}

const FSlateBrush* HoamatTheme::Dot()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 11);
	return &Brush;
}

void HoamatTheme::Fade(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2D& At, const FVector2D& Size,
	const FLinearColor& From, const FLinearColor& To, bool bDown)
{
	TArray<FSlateGradientStop> Stops;
	Stops.Emplace(FVector2D::ZeroVector, From);
	Stops.Emplace(bDown ? FVector2D(0, Size.Y) : FVector2D(Size.X, 0), To);
	// the orientation is that of the lines between the colours, not the direction they run in
	FSlateDrawElement::MakeGradient(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(At))), Stops,
		bDown ? Orient_Horizontal : Orient_Vertical);
}

const FSlateBrush* HoamatTheme::FocusRing()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, Corner + 2, Text(), 2.5f);
	return &Brush;
}

const FSlateBrush* HoamatTheme::ChosenRing()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, Corner + 2, Accent(), 2.5f);
	return &Brush;
}

FReply SHoamatFocusable::OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event)
{
	Host->Focused(AsShared());
	return FReply::Unhandled();
}

FNavigationReply SHoamatFocusable::OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event)
{
	const TSharedPtr<SWidget> Next = Host->Neighbour(this, Event.GetNavigationType());
	return Next ? FNavigationReply::Explicit(Next) : FNavigationReply::Explicit(AsShared());
}

void SHoamatFocusable::OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	SCompoundWidget::OnMouseEnter(Geometry, Event);
	Host->Hovered(AsShared());
}

FCursorReply SHoamatFocusable::OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const
{
	return FCursorReply::Cursor(EMouseCursor::Hand);
}

void SHoamatItem::Construct(const FArguments& Args, IHoamatItemHost* InHost)
{
	Host = InHost;
	Kind = Args._Kind;
	Selected = Args._Selected;
	Active = Args._Active;
	Swatch = Args._Swatch;
	Picture = Args._Picture;
	OnPicked = Args._OnPicked;
	bFocusable = Args._Focusable;
	bPrimary = Args._Primary;
	const bool bTab = Kind == EHoamatItem::Tab;
	if (Kind == EHoamatItem::Swatch)
	{
		ChildSlot[SNew(SBox).WidthOverride(52).HeightOverride(46)];
		return;
	}
	TSharedRef<SVerticalBox> Inside = SNew(SVerticalBox);
	if (Picture)
	{
		Inside->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 2, 0, 6)
		[
			SNew(SBox).WidthOverride(112).HeightOverride(112)[SNew(SImage).Image(Picture.Get())]
		];
	}
	ChildSlot
	[
		SNew(SBox)
		.MinDesiredHeight(bTab ? 58 : Kind == EHoamatItem::Tile ? 76 : 44)
		.VAlign(VAlign_Center)
		.HAlign(bTab ? HAlign_Left : HAlign_Center)
		.Padding(FMargin(bTab ? 18 : 12, 6, 10, Kind == EHoamatItem::Tile && Swatch ? 16 : 6))
		[
			Inside
		]
	];
	Inside->AddSlot().AutoHeight()
	[
			SNew(STextBlock)
			.Text(Args._Text)
			.Font(HoamatTheme::Font(Args._FontSize, bTab ? "Bold" : "Regular"))
			.Justification(bTab ? ETextJustify::Left : ETextJustify::Center)
			.WrapTextAt(Kind == EHoamatItem::Tile ? 138 : 0)
			.ColorAndOpacity_Lambda([this]
			{
				if (!Active.Get(true))
				{
					return FSlateColor(HoamatTheme::Muted().CopyWithNewOpacity(0.45f));
				}
				const bool bLit = Selected.Get(false) || HasKeyboardFocus() || IsHovered();
				if (bPrimary)
				{
					return FSlateColor(HoamatTheme::Rail().CopyWithNewOpacity(1));
				}
				return FSlateColor(bLit || Kind != EHoamatItem::Tab ? HoamatTheme::Text() : HoamatTheme::Muted());
			})
	];
}

void SHoamatItem::Pick()
{
	if (Active.Get(true))
	{
		// picking may rebuild the screen and drop the last reference to this
		const TSharedRef<SWidget> Self = AsShared();
		const FSimpleDelegate Picked = OnPicked;
		Picked.ExecuteIfBound();
	}
}

FReply SHoamatItem::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (FSlateApplication::Get().GetNavigationActionFromKey(Event) == EUINavigationAction::Accept)
	{
		if (!Event.IsRepeat())
		{
			Pick();
		}
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SHoamatItem::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Handled();
	}
	bPressed = true;
	FReply Reply = FReply::Handled().CaptureMouse(AsShared());
	return bFocusable ? Reply.SetUserFocus(AsShared(), EFocusCause::Mouse) : Reply;
}

FReply SHoamatItem::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bPressed && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bPressed = false;
		const FReply Reply = FReply::Handled().ReleaseMouseCapture();
		if (Geometry.IsUnderLocation(Event.GetScreenSpacePosition()))
		{
			Pick();
		}
		return Reply;
	}
	return FReply::Handled();
}

int32 SHoamatItem::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	const bool bFocus = HasKeyboardFocus();
	const bool bHover = IsHovered() && Active.Get(true);
	const bool bSelected = Selected.Get(false);

	if (Kind == EHoamatItem::Swatch)
	{
		const float Inset = bFocus || bSelected ? 5 : bHover ? 3 : 4;
		// a thin edge, or the darkest colours would vanish in the panel
		Fill(Out, Layer, Geometry, FVector2D(Inset - 1), Size - FVector2D(2 * Inset - 2), HoamatTheme::Box(), HoamatTheme::Muted().CopyWithNewOpacity(0.5f));
		Fill(Out, Layer + 1, Geometry, FVector2D(Inset), Size - FVector2D(2 * Inset), HoamatTheme::Box(), Swatch.Get(FLinearColor::White));
		if (bSelected)
		{
			Fill(Out, Layer + 2, Geometry, FVector2D(1), Size - FVector2D(2), HoamatTheme::ChosenRing(), FLinearColor::Transparent);
		}
		if (bFocus)
		{
			Fill(Out, Layer + 3, Geometry, FVector2D(-2), Size + FVector2D(4), HoamatTheme::FocusRing(), FLinearColor::Transparent);
		}
		return SHoamatFocusable::OnPaint(Args, Geometry, Culling, Out, Layer + 4, Style, bParentEnabled);
	}

	const FLinearColor Back = bPrimary ? HoamatTheme::Accent() * (bFocus || bHover ? 1.2f : 1.f)
		: bFocus || bHover ? HoamatTheme::Hover() : HoamatTheme::Card();
	const FLinearColor Glow = HoamatTheme::Accent().CopyWithNewOpacity(0.34f);
	const FLinearColor NoGlow = HoamatTheme::Accent().CopyWithNewOpacity(0);
	if (Kind == EHoamatItem::Tab)
	{
		if (bFocus || bHover)
		{
			Fill(Out, Layer, Geometry, FVector2D::ZeroVector, Size, HoamatTheme::Box(), Back);
		}
		if (bSelected)
		{
			HoamatTheme::Fade(Out, Layer + 1, Geometry, FVector2D::ZeroVector, Size, Glow, NoGlow, false);
			Fill(Out, Layer + 2, Geometry, FVector2D::ZeroVector, FVector2D(5, Size.Y), HoamatTheme::Box(), HoamatTheme::Accent());
		}
	}
	else
	{
		Fill(Out, Layer, Geometry, FVector2D::ZeroVector, Size, HoamatTheme::Box(), Back);
		if (bSelected)
		{
			HoamatTheme::Fade(Out, Layer + 1, Geometry, FVector2D(2), Size - FVector2D(4), NoGlow, Glow, true);
			Fill(Out, Layer + 2, Geometry, FVector2D::ZeroVector, Size, HoamatTheme::ChosenRing(), FLinearColor::Transparent);
		}
	}
	if (Swatch && Kind == EHoamatItem::Tile)
	{
		Fill(Out, Layer + 2, Geometry, FVector2D(14, Size.Y - 15), FVector2D(Size.X - 28, 8), HoamatTheme::Box(), *Swatch);
	}
	if (bFocus)
	{
		Fill(Out, Layer + 3, Geometry, FVector2D(-2), Size + FVector2D(4), HoamatTheme::FocusRing(), FLinearColor::Transparent);
	}
	return SHoamatFocusable::OnPaint(Args, Geometry, Culling, Out, Layer + 4, Style, bParentEnabled);
}

void SHoamatSlider::Construct(const FArguments& Args, IHoamatItemHost* InHost)
{
	Host = InHost;
	Value = Args._Value;
	Gradient = Args._Gradient;
	Mark = Args._Mark;
	OnValue = Args._OnValue;
	OnStep = Args._OnStep;
	OnBegin = Args._OnBegin;
	OnEnd = Args._OnEnd;
	ChildSlot.Padding(TrackSide, 8, TrackSide, 34)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(STextBlock).Text(Args._Label).Font(HoamatTheme::Font(16)).ColorAndOpacity(HoamatTheme::Text())
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(STextBlock).Text(Args._ValueText).Font(HoamatTheme::Font(16, "Bold"))
			// a changed value shows in the accent
			.ColorAndOpacity_Lambda([this] { return FSlateColor(Mark >= 0 && FMath::Abs(Value.Get(0) - Mark) > 0.001f ? HoamatTheme::Accent() : HoamatTheme::Muted()); })
		]
	];
}

FNavigationReply SHoamatSlider::OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event)
{
	const EUINavigation Direction = Event.GetNavigationType();
	if (Direction == EUINavigation::Left || Direction == EUINavigation::Right)
	{
		OnStep.ExecuteIfBound(Direction == EUINavigation::Left ? -1 : 1);
		return FNavigationReply::Explicit(AsShared());
	}
	return SHoamatFocusable::OnNavigation(Geometry, Event);
}

void SHoamatSlider::SetFromPointer(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const float Width = Geometry.GetLocalSize().X - 2 * TrackSide;
	const float At = (Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X - TrackSide) / FMath::Max(Width, 1.f);
	OnValue.ExecuteIfBound(FMath::Clamp(At, 0.f, 1.f));
}

FReply SHoamatSlider::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Handled();
	}
	// a click on the name only picks the slider
	if (Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).Y < Geometry.GetLocalSize().Y - TrackBottom - 14)
	{
		return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
	}
	bDragging = true;
	OnBegin.ExecuteIfBound();
	SetFromPointer(Geometry, Event);
	return FReply::Handled().CaptureMouse(AsShared()).SetUserFocus(AsShared(), EFocusCause::Mouse);
}

FReply SHoamatSlider::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bDragging)
	{
		return FReply::Unhandled();
	}
	SetFromPointer(Geometry, Event);
	return FReply::Handled();
}

FReply SHoamatSlider::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bDragging && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false;
		OnEnd.ExecuteIfBound();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

void SHoamatSlider::OnMouseCaptureLost(const FCaptureLostEvent& Event)
{
	if (bDragging)
	{
		bDragging = false;
		OnEnd.ExecuteIfBound();
	}
}

FVector2D SHoamatSlider::ScreenAt(float Alpha) const
{
	const FGeometry& Geometry = GetTickSpaceGeometry();
	const FVector2D Size = Geometry.GetLocalSize();
	return Geometry.LocalToAbsolute(FVector2D(TrackSide + Alpha * (Size.X - 2 * TrackSide), Size.Y - TrackBottom));
}

int32 SHoamatSlider::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	const bool bFocus = HasKeyboardFocus();
	const float At = FMath::Clamp(Value.Get(0), 0.f, 1.f);
	const float Width = Size.X - 2 * TrackSide;
	const float Y = Size.Y - TrackBottom;

	if (bFocus || IsHovered() || bDragging)
	{
		Fill(Out, Layer, Geometry, FVector2D::ZeroVector, Size, HoamatTheme::Box(), HoamatTheme::Card());
	}
	const TArray<FLinearColor> Colours = Gradient.Get(TArray<FLinearColor>());
	if (Colours.Num() > 1)
	{
		TArray<FSlateGradientStop> Stops;
		for (int32 Index = 0; Index < Colours.Num(); ++Index)
		{
			Stops.Emplace(FVector2D(Width * Index / (Colours.Num() - 1), 0), Colours[Index]);
		}
		FSlateDrawElement::MakeGradient(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2f(Width, 14), FSlateLayoutTransform(FVector2f(TrackSide, Y - 7))),
			Stops, Orient_Vertical);
	}
	else
	{
		Fill(Out, Layer + 1, Geometry, FVector2D(TrackSide, Y - 3), FVector2D(Width, 6), HoamatTheme::Box(), HoamatTheme::Hover() * 1.8f);
		// filled from the default to the value
		const float From = Mark >= 0 ? Mark : 0;
		Fill(Out, Layer + 2, Geometry, FVector2D(TrackSide + Width * FMath::Min(From, At), Y - 3), FVector2D(Width * FMath::Abs(At - From), 6),
			HoamatTheme::Box(), HoamatTheme::Accent());
		if (Mark >= 0)
		{
			Fill(Out, Layer + 2, Geometry, FVector2D(TrackSide + Width * Mark - 1, Y - 9), FVector2D(2, 18), HoamatTheme::Box(), HoamatTheme::Muted());
		}
	}
	const float Knob = bFocus || bDragging ? 12 : 10;
	Fill(Out, Layer + 3, Geometry, FVector2D(TrackSide + Width * At - Knob, Y - Knob), FVector2D(2 * Knob), HoamatTheme::Dot(), HoamatTheme::Text());
	Fill(Out, Layer + 4, Geometry, FVector2D(TrackSide + Width * At - 4, Y - 4), FVector2D(8), HoamatTheme::Dot(), HoamatTheme::Accent());
	if (bFocus)
	{
		Fill(Out, Layer + 5, Geometry, FVector2D::ZeroVector, Size, HoamatTheme::FocusRing(), FLinearColor::Transparent);
	}
	return SHoamatFocusable::OnPaint(Args, Geometry, Culling, Out, Layer + 6, Style, bParentEnabled);
}
