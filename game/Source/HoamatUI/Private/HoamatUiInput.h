#pragma once

#include "Framework/Application/IInputProcessor.h"
#include "HoamatUiRoot.h"

/** Sees all input before the game and the widgets: to open the screens, to choose new keys and to move map and camera */
class FHoamatUiInput : public IInputProcessor
{
public:
	explicit FHoamatUiInput(const TSharedRef<SHoamatUiRoot>& InRoot) : Root(InRoot) {}

	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& Event) override { return Pass([&](SHoamatUiRoot& To) { return To.KeyDown(Event); }); }
	virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent& Event) override { return Pass([&](SHoamatUiRoot& To) { return To.KeyUp(Event); }); }
	virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent& Event) override { return Pass([&](SHoamatUiRoot& To) { return To.Analog(Event); }); }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& Event) override { return Pass([&](SHoamatUiRoot& To) { return To.MouseDown(Event); }); }
	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& Event) override
	{
		return Pass([&](SHoamatUiRoot& To) { To.MouseMoved(Event); return false; });
	}
	virtual const TCHAR* GetDebugName() const override { return TEXT("HoamatUI"); }

private:
	TWeakPtr<SHoamatUiRoot> Root;

	bool Pass(TFunctionRef<bool(SHoamatUiRoot&)> Use) const
	{
		const TSharedPtr<SHoamatUiRoot> To = Root.Pin();
		return To && To->GetVisibility() != EVisibility::Collapsed && Use(*To);
	}
};
