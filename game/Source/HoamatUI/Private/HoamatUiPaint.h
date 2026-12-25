#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

/**
 * Colours and fonts, the same language as the character creator: dark warm grey, off-white and one accent, the red
 * of the peaks at dusk. With high contrast the backgrounds are solid and the greys brighter. See docs/interface.md.
 */
namespace HoamatUi
{
	struct FColours
	{
		FLinearColor Panel, Rail, Card, Hover, Text, Soft, Muted, Accent, Gold, Good, Bad, Ink, Paper, Route, Plate;
	};
	const FColours& Colours();
	void SetHighContrast(bool bOn);
	FLinearColor Hex(const TCHAR* Code, float Alpha = 1);

	/** Sizes in points at a height of 1080 */
	namespace Size
	{
		constexpr int32 Tiny = 14;
		constexpr int32 Small = 16;
		constexpr int32 Medium = 18;
		constexpr int32 Body = 20;
		constexpr int32 Menu = 24;
		constexpr int32 Heading = 34;
	}
	FSlateFontInfo Font(int32 Points, const char* Weight = "Regular");
	/** Narrow bold digits for numbers */
	FSlateFontInfo Digits(int32 Points);
	FSlateFontInfo Spaced(int32 Points, const char* Weight, int32 Spacing);

	/** Rounded box, filled or only the outline */
	const FSlateBrush* Box();
	const FSlateBrush* Dot();

	/** Texts drawn by hand that do not fit, collected for the test when it is switched on */
	struct FAudit
	{
		bool bOn = false;
		TSet<FString> Problems;
	};
	FAudit& Audit();
}

/** Draws in the local units of a widget. Every call goes on top of the one before. */
class FHoamatPainter
{
public:
	FHoamatPainter(FSlateWindowElementList& InOut, int32 InLayer, const FGeometry& InGeometry, float InAlpha)
		: Size(InGeometry.GetLocalSize()), Out(InOut), Layer(InLayer), Geometry(InGeometry), Alpha(InAlpha) {}

	const FVector2f Size;

	void Box(FVector2f At, FVector2f BoxSize, const FLinearColor& Colour, bool bRounded = true);
	void Ring(FVector2f At, FVector2f BoxSize, const FLinearColor& Colour);
	void Dot(FVector2f Centre, float Radius, const FLinearColor& Colour);
	void Fade(FVector2f At, FVector2f BoxSize, TArray<FSlateGradientStop> Stops, bool bDown);
	void Lines(TArray<FVector2f> Points, const FLinearColor& Colour, float Width);
	/** Area between a line and a height, with a colour that changes downwards from Top to Bottom */
	void Below(TConstArrayView<FVector2f> Line, float Bottom, const FLinearColor& Upper, const FLinearColor& Lower, float FadeFrom, float FadeTo);
	/** A shape in which every point can be seen from the middle */
	void Shape(TConstArrayView<FVector2f> Points, FVector2f Middle, const FLinearColor& Colour);
	void Brush(const FSlateBrush* Picture, FVector2f At, FVector2f BoxSize, float Angle, FVector2f Pivot, const FLinearColor& Tint);

	/** Align 0 is left, 0.5 centred and 1 right of the point. The text shrinks a little when it is wider than Room. Returns its size. */
	FVector2f Text(const FText& Text, FVector2f At, FSlateFontInfo Font, const FLinearColor& Colour, float Align = 0, float Room = 0, float Angle = 0);
	static FVector2f Measure(const FText& Text, const FSlateFontInfo& Font);

	int32 GetLayer() const { return Layer; }

private:
	FSlateWindowElementList& Out;
	int32 Layer;
	const FGeometry& Geometry;
	float Alpha;

	FPaintGeometry At(FVector2f Position, FVector2f BoxSize) const;
	FLinearColor Faded(FLinearColor Colour) const;
	void Verts(const TArray<FSlateVertex>& Points, const TArray<SlateIndex>& Indices);
	FSlateVertex Vertex(FVector2f Position, const FLinearColor& Colour) const;
};

DECLARE_DELEGATE_OneParam(FHoamatPaint, FHoamatPainter&);

/** A widget that is drawn by a function */
class SHoamatPaint : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHoamatPaint) : _Size(FVector2D::ZeroVector), _Live(false) {}
		SLATE_ARGUMENT(FVector2D, Size)
		/** Changes all the time */
		SLATE_ARGUMENT(bool, Live)
		SLATE_EVENT(FHoamatPaint, OnDraw)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return Wanted; }

private:
	FVector2D Wanted;
	FHoamatPaint OnDraw;
};
