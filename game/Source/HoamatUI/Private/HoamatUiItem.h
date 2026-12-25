#pragma once

#include "CoreMinimal.h"
#include "HoamatUiPaint.h"
#include "Widgets/SCompoundWidget.h"

/** Where an item stands for the arrow keys: up and down stay in the group, left and right leave it */
struct FHoamatNav
{
	int32 Group = 0;
	int32 Row = 0;
	int32 Column = 0;
};

class IHoamatUiHost
{
public:
	virtual TSharedPtr<SWidget> Neighbour(const FHoamatNav& From, EUINavigation Direction) = 0;
	virtual void ItemFocused(const TSharedRef<class SHoamatUiItem>& Item) = 0;
	virtual void Sound(FName Id) = 0;
	/** False while a key or button was used last: a resting mouse then marks nothing */
	virtual bool UsesMouse() const = 0;
};

enum class EHoamatUiLook : uint8
{
	/** Large entry of a menu, without a background */
	Menu,
	/** Row on a card */
	Card,
	/** Row without a background */
	Plain,
	/** Centred button */
	Button,
	/** The one button that stands out */
	Primary
};

DECLARE_DELEGATE_OneParam(FHoamatStep, int32);

/** Everything that can have the focus. Draws the background, the mark of what is chosen and the focus ring. */
class SHoamatUiItem : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHoamatUiItem) : _Look(EHoamatUiLook::Card), _Enabled(true), _Hold(0) {}
		SLATE_ARGUMENT(FString, Id)
		SLATE_ARGUMENT(FHoamatNav, Nav)
		SLATE_ARGUMENT(EHoamatUiLook, Look)
		SLATE_ATTRIBUTE(bool, Selected)
		/** A disabled item can still have the focus, so that it can explain itself */
		SLATE_ATTRIBUTE(bool, Enabled)
		/** Seconds that the button must be held down, or 0 */
		SLATE_ARGUMENT(float, Hold)
		SLATE_EVENT(FSimpleDelegate, OnPick)
		/** Left and right change the item instead of leaving it */
		SLATE_EVENT(FHoamatStep, OnStep)
		SLATE_EVENT(FSimpleDelegate, OnFocus)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, IHoamatUiHost* InHost);
	void Pick();

	const FString& GetId() const { return Id; }
	const FHoamatNav& GetNav() const { return Nav; }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }
	virtual FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override;
	virtual void OnFocusLost(const FFocusEvent& Event) override { HeldSince = 0; }
	virtual FNavigationReply OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override { return OnMouseButtonDown(Geometry, Event); }
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override { bPressed = false; HeldSince = 0; }
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override { return FCursorReply::Cursor(EMouseCursor::Hand); }
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	IHoamatUiHost* Host = nullptr;
	FString Id;
	FHoamatNav Nav;
	EHoamatUiLook Look = EHoamatUiLook::Card;
	TAttribute<bool> Selected;
	TAttribute<bool> Enabled;
	float Hold = 0;
	double HeldSince = 0;
	bool bPressed = false;
	FSimpleDelegate OnPick;
	FHoamatStep OnStep;
	FSimpleDelegate OnFocus;
};

DECLARE_DELEGATE_OneParam(FHoamatFraction, float);

/** The line of a slider, from 0 to 1. The keys are handled by the item around it. */
class SHoamatTrack : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHoamatTrack) {}
		SLATE_ATTRIBUTE(float, Value)
		SLATE_EVENT(FHoamatFraction, OnValue)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args) { Value = Args._Value; OnValue = Args._OnValue; }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(120, 40); }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	TAttribute<float> Value;
	FHoamatFraction OnValue;

	void Set(const FGeometry& Geometry, const FPointerEvent& Event);
};
