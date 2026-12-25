#pragma once

#include "CoreMinimal.h"
#include "HoamatCreatorItems.h"

class FHoamatCreatorModel;
class SEditableTextBox;
class SHorizontalBox;
class SScrollBox;
class SVerticalBox;
class SWrapBox;
struct FHoamatEntry;

enum class EHoamatDialog : uint8 { None, Presets, Characters, Confirm, Name, Settings };

DECLARE_DELEGATE_OneParam(FHoamatViewWanted, FName);

/**
 * The screen of the character creator: a panel on the left, a toolbar at the bottom right, dialogs on top,
 * and everywhere else the character can be turned with the mouse. It is built from the catalog alone.
 */
class SHoamatCreatorWidget : public SCompoundWidget, public IHoamatItemHost
{
public:
	SLATE_BEGIN_ARGS(SHoamatCreatorWidget) {}
		/** The View name of the entry in use */
		SLATE_EVENT(FHoamatViewWanted, OnView)
		/** The light of the studio, none without a studio */
		SLATE_ATTRIBUTE(FName, Light)
		SLATE_EVENT(FSimpleDelegate, OnNextLight)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TSharedRef<FHoamatCreatorModel> InModel);

	virtual TSharedPtr<SWidget> Neighbour(const SWidget* From, EUINavigation Direction) override;
	virtual void Focused(const TSharedRef<SWidget>& Item) override;
	virtual void Hovered(const TSharedRef<SWidget>& Item) override {}

	virtual void Tick(const FGeometry& Geometry, const double Time, const float DeltaTime) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FNavigationReply OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event) override;

	/** Turning and tilting in degrees and zoom steps asked for since the last call, by mouse, keys and sticks */
	void TakeCameraInput(float DeltaTime, float& Turn, float& Tilt, float& Zoom);
	/** Part of the width of the screen that the panel covers */
	float PanelFraction() const { return Fraction; }
	/** Part of the height of the screen that the toolbar covers at the bottom */
	float ToolFraction() const;

	/** Shows the slider of an entry without moving the camera */
	void Reveal(const FHoamatEntry& Entry);
	class SHoamatSculptArea& GetSculptArea() const { return *SculptArea; }
	void SetPage(FName NewPage);
	FName GetPage() const { return Page; }
	void Open(EHoamatDialog NewDialog);
	EHoamatDialog GetDialog() const { return Dialog; }

	// for the automatic test
	TSharedPtr<SWidget> Find(const FString& Id) const;
	const FString& FocusedId() const { return FocusId; }
	void ScrollTo(const FString& Id);
	void FocusItem(const FString& Id);
	TArray<FString> Ids() const;

private:
	enum ERegion { Header, Tabs, Content, Tools, Modal };

	struct FNavItem
	{
		TWeakPtr<SWidget> Widget;
		FString Id;
		int32 Region = 0;
		int32 Row = 0;
		int32 Col = 0;
		const FHoamatEntry* Entry = nullptr;
	};

	TSharedPtr<FHoamatCreatorModel> Model;
	FHoamatViewWanted OnView;
	TAttribute<FName> Light;
	FSimpleDelegate OnNextLight;

	TArray<FNavItem> Items;
	TMap<FString, TSharedPtr<FSlateBrush>> Thumbs;
	TSharedPtr<SVerticalBox> HeaderBox;
	TSharedPtr<SVerticalBox> TabBox;
	TSharedPtr<SScrollBox> ContentBox;
	TSharedPtr<SWrapBox> ToolBox;
	TSharedPtr<SVerticalBox> ToolArea;
	TSharedPtr<SWrapBox> HintBox;
	TSharedPtr<SWidget> Panel;
	TSharedPtr<class SBox> DialogBox;
	TSharedPtr<SScrollBox> DialogScroll;
	TSharedPtr<SEditableTextBox> NameBox;

	TSharedPtr<class SHoamatSculptArea> SculptArea;
	FString PendingReveal;
	FName Page;
	EHoamatDialog Dialog = EHoamatDialog::None;
	EHoamatDialog ReturnDialog = EHoamatDialog::None;
	FString FocusId;
	FString ReturnFocus;
	FString ConfirmReturnFocus;
	FString LastContentFocus;
	TSet<FName> CustomOpen;
	/** Hue, saturation and value as last set, so that grey does not lose its hue */
	TMap<FName, FLinearColor> Hsv;
	FText ConfirmText;
	FString ConfirmYes;
	TFunction<void()> ConfirmAction;
	bool bShift = true;
	bool bGamepad = false;
	bool bBuiltGamepad = false;
	/** Fades a newly opened page in */
	float PageShown = 1;
	bool bDirty = true;
	int32 BuiltPerson = -1;
	FString BuiltLanguage;
	int32 Row = 0;

	FText Status;
	double StatusUntil = 0;

	float PendingTurn = 0;
	float PendingTilt = 0;
	float PendingZoom = 0;
	float StickTurn = 0;
	float StickTilt = 0;
	float StickZoomIn = 0;
	float StickZoomOut = 0;

	float Scale = 1;
	float Fraction = 0.33f;
	FVector2D Pixels = FVector2D(1920, 1080);

	FText T(const TCHAR* Key) const;
	TSharedRef<SHoamatItem> Item(const FString& Id, ERegion Region, int32 InRow, int32 Col, const SHoamatItem::FArguments& Args,
		const FHoamatEntry* Entry = nullptr);
	void Register(const TSharedRef<SWidget>& Widget, const FString& Id, ERegion Region, int32 InRow, int32 Col, const FHoamatEntry* Entry);
	const FNavItem* FindItem(const SWidget* Widget) const;

	void Rebuild();
	void BuildHeader();
	void BuildTabs();
	void BuildContent();
	void BuildSlider(const FHoamatEntry& Entry);
	/** The small picture of a choice, null without one */
	TSharedPtr<FSlateBrush> Thumb(FName Entry, FName Option);
	void BuildChoice(const FHoamatEntry& Entry);
	void BuildColour(const FHoamatEntry& Entry);
	void BuildEntryTitle(const FHoamatEntry& Entry);
	void BuildHsv(const FHoamatEntry& Entry);
	void BuildTools();
	void BuildHints();
	void BuildDialog();
	TSharedRef<SWidget> BuildCharacters();
	TSharedRef<SWidget> BuildNameDialog();
	TSharedRef<SWidget> BuildSettings();
	TSharedRef<SWidget> BuildPresets();
	TSharedRef<SWidget> BuildConfirm();

	void Confirm(const FText& Text, const FString& Yes, TFunction<void()> Action);
	void CloseDialog();
	void Say(const TCHAR* Key, const FString& Argument = FString());
	void StepPage(int32 Direction);
	void AcceptName();
	void MarkDirty() { bDirty = true; }
};
