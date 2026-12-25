#include "HoamatUiPaint.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"

namespace
{
	constexpr float Rounding = 4;
	/** How much a text may shrink before it counts as too long */
	constexpr float SmallestScale = 0.8f;
	bool bHighContrast = false;
}

FLinearColor HoamatUi::Hex(const TCHAR* Code, float Alpha)
{
	FLinearColor Out = FLinearColor::FromSRGBColor(FColor::FromHex(Code));
	Out.A = Alpha;
	return Out;
}

const HoamatUi::FColours& HoamatUi::Colours()
{
	static const FColours Usual = {
		Hex(TEXT("1B1917"), 0.94f), Hex(TEXT("141311"), 0.96f), Hex(TEXT("2A2724")), Hex(TEXT("37332F")),
		Hex(TEXT("EDE9E1")), Hex(TEXT("D5CEC2")), Hex(TEXT("A9A398")), Hex(TEXT("D4895F")),
		Hex(TEXT("E0B45C")), Hex(TEXT("9DB87A")), Hex(TEXT("E58A76")), Hex(TEXT("141311")), Hex(TEXT("EDE9E1")), Hex(TEXT("FF9A66")), Hex(TEXT("141311"), 0.82f) };
	static const FColours Strong = {
		Hex(TEXT("0B0A09")), Hex(TEXT("000000")), Hex(TEXT("1C1A18")), Hex(TEXT("37332F")),
		Hex(TEXT("FFFFFF")), Hex(TEXT("FFFFFF")), Hex(TEXT("D6D0C4")), Hex(TEXT("F0A274")),
		Hex(TEXT("FFD075")), Hex(TEXT("BBE08C")), Hex(TEXT("FF9F8A")), Hex(TEXT("000000")), Hex(TEXT("FFFFFF")), Hex(TEXT("FFB080")), Hex(TEXT("000000")) };
	return bHighContrast ? Strong : Usual;
}

void HoamatUi::SetHighContrast(bool bOn)
{
	bHighContrast = bOn;
}

FSlateFontInfo HoamatUi::Font(int32 Points, const char* Weight)
{
	return FCoreStyle::GetDefaultFontStyle(Weight, Points);
}

FSlateFontInfo HoamatUi::Digits(int32 Points)
{
	return Font(Points, "BoldCondensed");
}

FSlateFontInfo HoamatUi::Spaced(int32 Points, const char* Weight, int32 Spacing)
{
	FSlateFontInfo Out = Font(Points, Weight);
	Out.LetterSpacing = Spacing;
	return Out;
}

const FSlateBrush* HoamatUi::Box()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, Rounding);
	return &Brush;
}

const FSlateBrush* HoamatUi::Dot()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 64);
	return &Brush;
}

HoamatUi::FAudit& HoamatUi::Audit()
{
	static FAudit Out;
	return Out;
}

FPaintGeometry FHoamatPainter::At(FVector2f Position, FVector2f BoxSize) const
{
	return Geometry.ToPaintGeometry(BoxSize, FSlateLayoutTransform(Position));
}

FLinearColor FHoamatPainter::Faded(FLinearColor Colour) const
{
	Colour.A *= Alpha;
	return Colour;
}

void FHoamatPainter::Box(FVector2f Position, FVector2f BoxSize, const FLinearColor& Colour, bool bRounded)
{
	FSlateDrawElement::MakeBox(Out, Layer++, At(Position, BoxSize), bRounded ? HoamatUi::Box() : FCoreStyle::Get().GetBrush("WhiteBrush"),
		ESlateDrawEffect::None, Faded(Colour));
}

void FHoamatPainter::Ring(FVector2f Position, FVector2f BoxSize, const FLinearColor& Colour)
{
	// the tint fills the inside; the outline has the colour of the brush, so every colour needs its own brush
	static TMap<FColor, TUniquePtr<FSlateRoundedBoxBrush>> Brushes;
	TUniquePtr<FSlateRoundedBoxBrush>& Brush = Brushes.FindOrAdd(Faded(Colour).ToFColor(true));
	if (!Brush)
	{
		Brush = MakeUnique<FSlateRoundedBoxBrush>(FLinearColor::Transparent, Rounding + 2, Faded(Colour), 3);
	}
	FSlateDrawElement::MakeBox(Out, Layer++, At(Position, BoxSize), Brush.Get(), ESlateDrawEffect::None, FLinearColor::Transparent);
}

void FHoamatPainter::Dot(FVector2f Centre, float Radius, const FLinearColor& Colour)
{
	static const FSlateRoundedBoxBrush Round = [] { FSlateRoundedBoxBrush Brush(FLinearColor::White); Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius; return Brush; }();
	FSlateDrawElement::MakeBox(Out, Layer++, At(Centre - FVector2f(Radius), FVector2f(2 * Radius)), &Round, ESlateDrawEffect::None, Faded(Colour));
}

void FHoamatPainter::Fade(FVector2f Position, FVector2f BoxSize, TArray<FSlateGradientStop> Stops, bool bDown)
{
	for (FSlateGradientStop& Stop : Stops)
	{
		Stop.Color = Faded(Stop.Color);
	}
	// the orientation is that of the lines between the colours, not the direction they run in
	FSlateDrawElement::MakeGradient(Out, Layer++, At(Position, BoxSize), MoveTemp(Stops), bDown ? Orient_Horizontal : Orient_Vertical);
}

void FHoamatPainter::Lines(TArray<FVector2f> Points, const FLinearColor& Colour, float Width)
{
	if (Points.Num() > 1)
	{
		FSlateDrawElement::MakeLines(Out, Layer++, Geometry.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, Faded(Colour), true, Width);
	}
}

FSlateVertex FHoamatPainter::Vertex(FVector2f Position, const FLinearColor& Colour) const
{
	return FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(), Position, FVector2f::ZeroVector, Colour.ToFColor(true));
}

void FHoamatPainter::Verts(const TArray<FSlateVertex>& Points, const TArray<SlateIndex>& Indices)
{
	const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush("WhiteBrush"));
	FSlateDrawElement::MakeCustomVerts(Out, Layer++, Handle, Points, Indices, nullptr, 0, 0);
}

void FHoamatPainter::Below(TConstArrayView<FVector2f> Line, float Bottom, const FLinearColor& Upper, const FLinearColor& Lower, float FadeFrom, float FadeTo)
{
	if (Line.Num() < 2)
	{
		return;
	}
	const auto Shade = [&](float Y)
	{
		const float T = FadeTo > FadeFrom ? FMath::Clamp((Y - FadeFrom) / (FadeTo - FadeFrom), 0.f, 1.f) : 0;
		return Faded(FMath::Lerp(Upper, Lower, T));
	};
	TArray<FSlateVertex> Points;
	TArray<SlateIndex> Indices;
	Points.Reserve(Line.Num() * 2);
	Indices.Reserve(Line.Num() * 6);
	for (int32 Index = 0; Index < Line.Num(); ++Index)
	{
		Points.Add(Vertex(Line[Index], Shade(Line[Index].Y)));
		Points.Add(Vertex(FVector2f(Line[Index].X, Bottom), Shade(Bottom)));
		if (Index)
		{
			const SlateIndex A = 2 * Index - 2;
			Indices.Append({ A, SlateIndex(A + 1), SlateIndex(A + 2), SlateIndex(A + 2), SlateIndex(A + 1), SlateIndex(A + 3) });
		}
	}
	Verts(Points, Indices);
}

void FHoamatPainter::Shape(TConstArrayView<FVector2f> Points, FVector2f Middle, const FLinearColor& Colour)
{
	const FLinearColor Final = Faded(Colour);
	TArray<FSlateVertex> All = { Vertex(Middle, Final) };
	TArray<SlateIndex> Indices;
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		All.Add(Vertex(Points[Index], Final));
		Indices.Append({ 0, SlateIndex(Index + 1), SlateIndex((Index + 1) % Points.Num() + 1) });
	}
	Verts(All, Indices);
}

void FHoamatPainter::Brush(const FSlateBrush* Picture, FVector2f Position, FVector2f BoxSize, float Angle, FVector2f Pivot, const FLinearColor& Tint)
{
	FSlateDrawElement::MakeRotatedBox(Out, Layer++, At(Position, BoxSize), Picture, ESlateDrawEffect::None, Angle, Pivot,
		FSlateDrawElement::RelativeToElement, Faded(Tint));
}

FVector2f FHoamatPainter::Measure(const FText& Text, const FSlateFontInfo& Font)
{
	return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
}

FVector2f FHoamatPainter::Text(const FText& Text, FVector2f Position, FSlateFontInfo Font, const FLinearColor& Colour, float Align, float Room, float Angle)
{
	FVector2f Extent = Measure(Text, Font);
	if (Room > 0 && Extent.X > Room)
	{
		const float Wanted = Room / Extent.X;
		const float Old = Font.Size;
		Font.Size = FMath::FloorToFloat(Font.Size * FMath::Max(Wanted, SmallestScale));
		Extent = Measure(Text, Font);
		Position.Y += (Old - Font.Size) * 0.6f;
		if (HoamatUi::Audit().bOn && Extent.X > Room + 1)
		{
			HoamatUi::Audit().Problems.Add(FString::Printf(TEXT("%s: %.0f wide, room for %.0f"), *Text.ToString(), Extent.X, Room));
		}
	}
	const FVector2f Corner = Position - FVector2f(Extent.X * Align, 0);
	const FGeometry Child = Geometry.MakeChild(Extent, FSlateLayoutTransform(Corner), FSlateRenderTransform(FQuat2f(Angle)), FVector2f(0.5f, 0.5f));
	FSlateDrawElement::MakeText(Out, Layer++, Child.ToPaintGeometry(), Text, Font, ESlateDrawEffect::None, Faded(Colour));
	return Extent;
}

void SHoamatPaint::Construct(const FArguments& Args)
{
	Wanted = Args._Size;
	OnDraw = Args._OnDraw;
	SetClipping(EWidgetClipping::ClipToBounds);
	SetVisibility(EVisibility::HitTestInvisible);
	if (Args._Live)
	{
		ForceVolatile(true);
	}
}

int32 SHoamatPaint::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	FHoamatPainter Painter(Out, Layer, Geometry, Style.GetColorAndOpacityTint().A);
	OnDraw.ExecuteIfBound(Painter);
	return Painter.GetLayer();
}
