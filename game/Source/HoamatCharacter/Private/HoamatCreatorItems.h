#pragma once

#include "CoreMinimal.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SCompoundWidget.h"

class STextBlock;

/** Colours and fonts of the creator: dark warm grey, off-white and one accent, the red of the peaks at dusk */
namespace HoamatTheme
{
	inline FLinearColor Hex(const TCHAR* Code, float Alpha = 1)
	{
		FLinearColor Out = FLinearColor::FromSRGBColor(FColor::FromHex(Code));
		Out.A = Alpha;
		return Out;
	}
	inline FLinearColor Panel() { return Hex(TEXT("1B1917"), 0.94f); }
	inline FLinearColor Rail() { return Hex(TEXT("141311"), 0.96f); }
	inline FLinearColor Card() { return Hex(TEXT("2A2724")); }
	inline FLinearColor Hover() { return Hex(TEXT("37332F")); }
	inline FLinearColor Text() { return Hex(TEXT("EDE9E1")); }
	inline FLinearColor Muted() { return Hex(TEXT("A49E93")); }
	inline FLinearColor Accent() { return Hex(TEXT("D4895F")); }

	inline FSlateFontInfo Font(int32 Size, const char* Weight = "Regular") { return FCoreStyle::GetDefaultFontStyle(Weight, Size); }
	/** Spread letters, for headings in capitals */
	inline FSlateFontInfo Spaced(int32 Size, const char* Weight = "Bold", int32 Spacing = 120)
	{
		FSlateFontInfo Out = Font(Size, Weight);
		Out.LetterSpacing = Spacing;
		return Out;
	}

	/** A round dot, for the knob of a slider */
	const FSlateBrush* Dot();
	/** A colour that runs from one side of a box into another, left to right or top to bottom */
	void Fade(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2D& At, const FVector2D& Size,
		const FLinearColor& From, const FLinearColor& To, bool bDown);

	/** A filled box with rounded corners */
	const FSlateBrush* Box();
	/** Only the outline of one: off-white for the focus, the accent for what is chosen */
	const FSlateBrush* FocusRing();
	const FSlateBrush* ChosenRing();
}

/** What an item needs from the screen around it */
class IHoamatItemHost
{
public:
	/** Where the focus goes from an item, by arrow keys, D-pad or stick */
	virtual TSharedPtr<SWidget> Neighbour(const SWidget* From, EUINavigation Direction) = 0;
	virtual void Focused(const TSharedRef<SWidget>& Item) = 0;
	virtual void Hovered(const TSharedRef<SWidget>& Item) = 0;
};

/** Base of everything that can be picked with mouse, keyboard or gamepad */
class SHoamatFocusable : public SCompoundWidget
{
public:
	virtual bool SupportsKeyboardFocus() const override { return bFocusable; }
	virtual FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override;
	virtual FNavigationReply OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event) override;
	virtual void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;
	/** The items draw their own ring */
	virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }

protected:
	IHoamatItemHost* Host = nullptr;
	bool bFocusable = true;
};

enum class EHoamatItem : uint8 { Button, Tab, Tile, Swatch };

/** A button, tab, choice tile or colour swatch */
class SHoamatItem : public SHoamatFocusable
{
public:
	SLATE_BEGIN_ARGS(SHoamatItem) : _Kind(EHoamatItem::Button), _FontSize(15), _Focusable(true), _Primary(false) {}
		/** The one button of a group that stands out */
		SLATE_ARGUMENT(bool, Primary)
		SLATE_ARGUMENT(EHoamatItem, Kind)
		SLATE_ARGUMENT(int32, FontSize)
		SLATE_ARGUMENT(bool, Focusable)
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ATTRIBUTE(bool, Selected)
		/** A disabled item can still have the focus, so that navigation does not jump around */
		SLATE_ATTRIBUTE(bool, Active)
		SLATE_ARGUMENT(TOptional<FLinearColor>, Swatch)
		/** Shown above the text of a tile */
		SLATE_ARGUMENT(TSharedPtr<FSlateBrush>, Picture)
		SLATE_EVENT(FSimpleDelegate, OnPicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, IHoamatItemHost* InHost);
	void Pick();

	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	EHoamatItem Kind = EHoamatItem::Button;
	TAttribute<bool> Selected;
	TAttribute<bool> Active;
	TOptional<FLinearColor> Swatch;
	TSharedPtr<FSlateBrush> Picture;
	FSimpleDelegate OnPicked;
	bool bPressed = false;
	bool bPrimary = false;
};

DECLARE_DELEGATE_OneParam(FHoamatSliderValue, float);
DECLARE_DELEGATE_OneParam(FHoamatSliderStep, int32);

/** A slider over 0 to 1 with its name and value. Left and right move it, so does dragging. */
class SHoamatSlider : public SHoamatFocusable
{
public:
	SLATE_BEGIN_ARGS(SHoamatSlider) {}
		SLATE_ATTRIBUTE(FText, Label)
		SLATE_ATTRIBUTE(FText, ValueText)
		SLATE_ATTRIBUTE(float, Value)
		/** Where the default is, drawn as a mark. Negative for none. */
		SLATE_ARGUMENT_DEFAULT(float, Mark){ -1 };
		/** Colours along the track, for the colour picker */
		SLATE_ATTRIBUTE(TArray<FLinearColor>, Gradient)
		SLATE_EVENT(FHoamatSliderValue, OnValue)
		SLATE_EVENT(FHoamatSliderStep, OnStep)
		SLATE_EVENT(FSimpleDelegate, OnBegin)
		SLATE_EVENT(FSimpleDelegate, OnEnd)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, IHoamatItemHost* InHost);

	virtual FNavigationReply OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

	/** Position of a value on the screen, for the automatic test */
	FVector2D ScreenAt(float Alpha) const;

private:
	TAttribute<float> Value;
	TAttribute<TArray<FLinearColor>> Gradient;
	float Mark = -1;
	FHoamatSliderValue OnValue;
	FHoamatSliderStep OnStep;
	FSimpleDelegate OnBegin;
	FSimpleDelegate OnEnd;
	bool bDragging = false;

	void SetFromPointer(const FGeometry& Geometry, const FPointerEvent& Event);
};
