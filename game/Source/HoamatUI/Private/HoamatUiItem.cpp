#include "HoamatUiItem.h"

#include "Framework/Application/SlateApplication.h"

namespace
{
	/** Room at both ends of the line of a slider, for the knob */
	constexpr float TrackSide = 14;
}

void SHoamatUiItem::Construct(const FArguments& Args, IHoamatUiHost* InHost)
{
	Host = InHost;
	Id = Args._Id;
	Nav = Args._Nav;
	Look = Args._Look;
	Selected = Args._Selected;
	Enabled = Args._Enabled;
	Hold = Args._Hold;
	OnPick = Args._OnPick;
	OnStep = Args._OnStep;
	OnFocus = Args._OnFocus;
	ChildSlot[Args._Content.Widget];
}

void SHoamatUiItem::Pick()
{
	Host->Sound(Enabled.Get(true) ? TEXT("pick") : TEXT("refused"));
	if (Enabled.Get(true))
	{
		// picking may rebuild the screen and drop the last reference to this
		const TSharedRef<SWidget> Self = AsShared();
		const FSimpleDelegate Picked = OnPick;
		Picked.ExecuteIfBound();
	}
}

FReply SHoamatUiItem::OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event)
{
	Host->ItemFocused(SharedThis(this));
	if (Event.GetCause() == EFocusCause::Navigation)
	{
		Host->Sound(TEXT("move"));
	}
	OnFocus.ExecuteIfBound();
	return FReply::Handled();
}

FNavigationReply SHoamatUiItem::OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event)
{
	const EUINavigation Direction = Event.GetNavigationType();
	if (OnStep.IsBound() && (Direction == EUINavigation::Left || Direction == EUINavigation::Right))
	{
		if (Enabled.Get(true))
		{
			Host->Sound(TEXT("move"));
			OnStep.Execute(Direction == EUINavigation::Left ? -1 : 1);
		}
		return FNavigationReply::Stop();
	}
	const TSharedPtr<SWidget> Next = Host->Neighbour(Nav, Direction);
	return Next ? FNavigationReply::Explicit(Next) : FNavigationReply::Stop();
}

FReply SHoamatUiItem::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (FSlateApplication::Get().GetNavigationActionFromKey(Event) != EUINavigationAction::Accept)
	{
		return SCompoundWidget::OnKeyDown(Geometry, Event);
	}
	if (!Event.IsRepeat())
	{
		if (Hold > 0)
		{
			HeldSince = FSlateApplication::Get().GetCurrentTime();
		}
		else
		{
			Pick();
		}
	}
	return FReply::Handled();
}

FReply SHoamatUiItem::OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
	HeldSince = 0;
	return SCompoundWidget::OnKeyUp(Geometry, Event);
}

FReply SHoamatUiItem::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bPressed = true;
	HeldSince = Hold > 0 ? FSlateApplication::Get().GetCurrentTime() : 0;
	return FReply::Handled().CaptureMouse(AsShared()).SetUserFocus(AsShared(), EFocusCause::Mouse);
}

FReply SHoamatUiItem::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bPressed || Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	HeldSince = 0;
	if (Hold <= 0 && Geometry.IsUnderLocation(Event.GetScreenSpacePosition()))
	{
		Pick();
	}
	return FReply::Handled().ReleaseMouseCapture();
}

void SHoamatUiItem::Tick(const FGeometry& Geometry, const double Now, const float Delta)
{
	if (HeldSince > 0 && FSlateApplication::Get().GetCurrentTime() - HeldSince >= Hold)
	{
		HeldSince = 0;
		bPressed = false;
		Pick();
	}
}

int32 SHoamatUiItem::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const HoamatUi::FColours& C = HoamatUi::Colours();
	const bool bFocus = HasKeyboardFocus();
	const bool bHover = IsHovered() && Host->UsesMouse() && Enabled.Get(true);
	const bool bChosen = Selected.Get(false) || (Look == EHoamatUiLook::Menu && bFocus);
	FHoamatPainter P(Out, Layer, Geometry, Style.GetColorAndOpacityTint().A);

	const bool bBare = Look == EHoamatUiLook::Menu || Look == EHoamatUiLook::Plain;
	if (Look == EHoamatUiLook::Primary)
	{
		P.Box(FVector2f::ZeroVector, P.Size, bFocus || bHover ? HoamatUi::Hex(TEXT("E59C71")) : C.Accent);
	}
	else if (!bBare || bFocus || bHover)
	{
		P.Box(FVector2f::ZeroVector, P.Size, bFocus || bHover ? C.Hover : C.Card);
	}
	if (bChosen)
	{
		P.Fade(FVector2f::ZeroVector, P.Size, { FSlateGradientStop(FVector2D::ZeroVector, C.Accent.CopyWithNewOpacity(0.42f)),
			FSlateGradientStop(FVector2D(P.Size.X, 0), C.Accent.CopyWithNewOpacity(0)) }, false);
		P.Box(FVector2f::ZeroVector, FVector2f(6, P.Size.Y), C.Accent);
	}
	if (HeldSince > 0)
	{
		const float Part = FMath::Clamp((FSlateApplication::Get().GetCurrentTime() - HeldSince) / Hold, 0., 1.);
		P.Box(FVector2f(0, P.Size.Y - 6), FVector2f(P.Size.X * Part, 6), C.Accent);
	}
	const int32 Inner = SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, P.GetLayer(), Style, bParentEnabled);
	if (!bFocus)
	{
		return Inner;
	}
	FHoamatPainter Top(Out, Inner + 1, Geometry, Style.GetColorAndOpacityTint().A);
	Top.Ring(FVector2f::ZeroVector, Top.Size, C.Text);
	return Top.GetLayer();
}

void SHoamatTrack::Set(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const float Width = FMath::Max(1., Geometry.GetLocalSize().X - 2 * TrackSide);
	OnValue.ExecuteIfBound(FMath::Clamp<float>((Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X - TrackSide) / Width, 0, 1));
}

FReply SHoamatTrack::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	Set(Geometry, Event);
	FReply Reply = FReply::Handled().CaptureMouse(AsShared());
	for (TSharedPtr<SWidget> Around = GetParentWidget(); Around; Around = Around->GetParentWidget())
	{
		if (Around->SupportsKeyboardFocus())
		{
			return Reply.SetUserFocus(Around.ToSharedRef(), EFocusCause::Mouse);
		}
	}
	return Reply;
}

FReply SHoamatTrack::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!HasMouseCapture())
	{
		return FReply::Unhandled();
	}
	Set(Geometry, Event);
	return FReply::Handled();
}

FReply SHoamatTrack::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
}

int32 SHoamatTrack::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const HoamatUi::FColours& C = HoamatUi::Colours();
	FHoamatPainter P(Out, Layer, Geometry, Style.GetColorAndOpacityTint().A);
	const float Width = P.Size.X - 2 * TrackSide;
	const float Y = P.Size.Y / 2;
	const float X = TrackSide + Width * FMath::Clamp(Value.Get(0), 0.f, 1.f);
	P.Box(FVector2f(TrackSide, Y - 3), FVector2f(Width, 6), C.Muted.CopyWithNewOpacity(0.45f));
	P.Box(FVector2f(TrackSide, Y - 3), FVector2f(X - TrackSide, 6), C.Accent);
	P.Dot(FVector2f(X, Y), 11, C.Text);
	P.Dot(FVector2f(X, Y), 4, C.Accent);
	return P.GetLayer();
}
