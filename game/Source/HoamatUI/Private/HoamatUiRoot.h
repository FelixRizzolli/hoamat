#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.h"
#include "HoamatUiItem.h"
#include "HoamatUiLoading.h"
#include "HoamatUiMap.h"
#include "HoamatUiSubsystem.h"
#include "InputCoreTypes.h"
#include "Widgets/SCompoundWidget.h"

class ACameraActor;
class FJsonObject;
class SBox;
class SOverlay;
class SVerticalBox;
class UHoamatProgressSubsystem;
class UHoamatSaveSubsystem;
class UHoamatSettingsSubsystem;
struct FHoamatSetting;

/** The widget over the whole game picture: driving display, screens, questions and messages */
class SHoamatUiRoot : public SCompoundWidget, public IHoamatUiHost
{
public:
	SLATE_BEGIN_ARGS(SHoamatUiRoot) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, UHoamatUiSubsystem* InOwner);

	// --- screens
	EHoamatScreen GetScreen() const { return Screen; }
	/** Opens a screen on top of the one in use, or instead of all */
	void Open(EHoamatScreen To, bool bReplace = false);
	void Back();
	void CloseAll();
	/** Builds the screen again and keeps the focus. Happens with the next tick. */
	void Refresh() { bRefresh = true; }

	void ShowSaving(bool bRunning, bool bOk);
	void ShowPhase(EHoamatLoadPhase Phase);
	/** The loading screen for the movie player of the engine, or null when there is nothing to load */
	TSharedPtr<SWidget> LoadingForMovie() const;
	const FHoamatLoading* GetLoading() const { return Loading.Get(); }
	/** Takes the messages from the picture. They stay in the notebook. */
	void ClearToasts();
	int32 ToastCount() const { return Toasts.Num(); }
	void Toast(const FHoamatMessage& Message);
	void ShowSubtitle(const FText& Speaker, const FText& Line, float Seconds);
	void SetPrompt(FName Control, const FText& What);
	/** The notebook shows them new when it is open */
	void TasksChanged();
	/** Items that the edge of a scrolled list cuts, for the test */
	TArray<FString> CutItems() const;
	/** Takes over the targets of the subsystem */
	void ShowTargets();
	/** Direction to the target in the display in degrees, 0 is ahead and 90 to the right. Nothing without a place. */
	TOptional<float> TargetTurn() const;
	/** No goal any more, on the map and beside the road */
	void ForgetRoute();
	void AskKeepDisplay(float SecondsLeft);
	/** A message that has to be closed */
	void ShowProblem(const FText& What);

	// --- black over everything, see UHoamatUiSubsystem::ShowBlack
	void ShowBlack(const FText& Line, bool bAtOnce);
	void HideBlack() { bBlackWanted = false; }
	/** Without a wait */
	void DropBlack();
	bool IsFullyBlack() const { return Black >= 1; }
	bool IsBlackShown() const { return bBlackWanted || bBlackUnread || Black > 0; }

	// --- input, called before the widgets get it. True when it is used up.
	bool KeyDown(const FKeyEvent& Event);
	bool KeyUp(const FKeyEvent& Event);
	bool Analog(const FAnalogInputEvent& Event);
	bool MouseDown(const FPointerEvent& Event);
	void MouseMoved(const FPointerEvent& Event);
	void PadLost();

	// --- IHoamatUiHost
	virtual TSharedPtr<SWidget> Neighbour(const FHoamatNav& From, EUINavigation Direction) override;
	virtual void ItemFocused(const TSharedRef<SHoamatUiItem>& Item) override;
	virtual void Sound(FName Id) override;
	virtual bool UsesMouse() const override { return bMouse; }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override;

	// --- for the test
	TSharedPtr<SHoamatUiItem> Find(const FString& Id) const;
	const FString& GetNewName() const { return NewName; }
	FString FocusedId() const { return FocusId; }
	bool HasQuestion() const { return Question.IsValid(); }
	bool UsesPad() const { return bPad; }
	bool IsListening() const { return !Listening.IsNone(); }
	const TOptional<FHoamatRoute>& GetRoute() const { return Route; }
	FHoamatMapView GetMapView() const { return Map; }
	void SelectTab(int32 Index);
	int32 GetTab() const { return Tab; }
	TArray<FString> ItemIds() const;
	void FocusItem(const FString& Id);
	void SetDusk(float To) { Dusk = To; }
	float GetGrade() const { return Grade; }
	bool IsPhotoHidden() const { return bPhotoHidden; }

private:
	struct FButton
	{
		FText Text;
		FSimpleDelegate Do;
		/** Needs a long press when the player wants that */
		bool bDangerous = false;
	};

	UHoamatUiSubsystem* Owner = nullptr;
	EHoamatScreen Screen = EHoamatScreen::None;
	TArray<EHoamatScreen> Before;
	TSharedPtr<SBox> Content;
	TSharedPtr<SOverlay> Layers;
	TSharedPtr<SWidget> Question;
	TArray<TWeakPtr<SHoamatUiItem>> Items;
	TArray<TWeakPtr<SHoamatUiItem>> QuestionItems;
	/** Last focus of every screen */
	TMap<EHoamatScreen, FString> Remembered;
	FString FocusId;
	FString FocusBeforeQuestion;
	bool bRefresh = false;
	bool bPad = false;
	bool bMouse = true;
	/** Fades a new screen in */
	float Fade = 1;
	float Dusk = 0;
	/** 0 is the open picture, 1 is black */
	float Black = 0;
	bool bBlackWanted = false;
	/** The line has not been there long enough */
	bool bBlackUnread = false;
	float BlackSeconds = 0;
	FText BlackLine;
	void AddBlack();
	void MoveBlack(float Delta);
	FVector2D Virtual = FVector2D(1920, 1080);

	// --- state of the screens
	int32 Tab = 0;
	int32 NoteTab = 0;
	FString SlotName;
	FName NewPlace;
	int32 NewVehicle = 0;
	int32 GarageVehicle = 0;
	bool bHelpPad = false;
	/** Shows the keys on foot; starts with what the player does at the moment */
	bool bHelpFoot = false;
	bool IsWalking() const;
	FName LoadPlace;
	TSharedPtr<FHoamatLoading> Loading;
	/** The player wants less motion */
	bool IsStill() const;
	FString About;
	TSharedPtr<SBox> AboutBox;
	TSharedPtr<SBox> SlotBox;
	TSharedPtr<SBox> TargetBox;
	/** Where to go, in the display */
	TSharedPtr<SBox> GoalBox;
	TArray<FMapPoint> TargetPoints() const;
	/** Control waiting for a key */
	FName Listening;
	bool bListenRefused = false;
	bool bAskedKeep = false;
	float KeepSeconds = 0;

	// map
	FHoamatMapView Map;
	bool bMapSet = false;
	FName MapPlace;
	TOptional<FHoamatRoute> Plan;
	TOptional<FHoamatRoute> Route;

	// photo
	TWeakObjectPtr<ACameraActor> PhotoCamera;
	TWeakObjectPtr<AActor> ViewBefore;
	FVector PhotoCentre = FVector::ZeroVector;
	FRotator PhotoTurn = FRotator::ZeroRotator;
	float PhotoValues[5] = { 0.45f, 0.5f, 0.4f, 0.25f, 0.5f };
	bool bPhotoGrid = false;
	bool bPhotoHidden = false;
	float Flash = 0;
	FString PhotoFile;
	double PhotoAsked = 0;

	/** Position of the sticks and triggers and the held keys, for the map and the photo camera */
	TMap<FKey, float> Sticks;
	TSet<FKey> Held;

	// driving display
	struct FToast
	{
		TSharedPtr<SWidget> Widget;
		float Left = 0;
	};
	TArray<FToast> Toasts;
	TSharedPtr<SVerticalBox> ToastList;
	TSharedPtr<SBox> SubtitleBox;
	float SubtitleLeft = 0;
	TSharedPtr<SBox> PromptBox;
	FName PromptControl;
	FText PromptText;
	float NearAge = 1;
	FHoamatMap::FNearest Near;
	float Grade = 0;
	FVector GradeAt = FVector::ZeroVector;
	FVector WasAt = FVector::ZeroVector;
	double SaveShown = 0;
	double SaveEnded = 0;
	bool bSaveOk = true;
	double AttentionShown = 0;
	int32 AttentionStep = 0;
	double LastMoney = -1;
	double MoneyChange = 0;
	double MoneyShown = 0;
	double Now = 0;
	/** Frames in which the item in use is still scrolled into view */
	int32 ScrollAgain = 0;

	// --- building blocks (HoamatUiRoot.cpp)
	UHoamatSettingsSubsystem* Settings() const;
	UHoamatSaveSubsystem* Saves() const;
	UHoamatProgressSubsystem* Progress() const;
	const HoamatUi::FColours& C() const { return HoamatUi::Colours(); }
	/** So large a scale that two columns get tight */
	bool IsNarrow() const { return Virtual.X < 1400; }
	float Scale() const;
	bool InGame() const;
	void Rebuild();
	void Focus(const TSharedPtr<SWidget>& Item);
	TSharedPtr<SHoamatUiItem> FirstFocus() const;

	TSharedRef<SWidget> TaskList();
	TSharedRef<SWidget> Words(const FText& Text, int32 Size, const FLinearColor& Colour, const char* Weight = "Regular", bool bWrap = false) const;
	TSharedRef<SHoamatUiItem> Item(const FString& Id, FHoamatNav Nav, EHoamatUiLook Look, const TSharedRef<SWidget>& Inner, FSimpleDelegate OnPick,
		TAttribute<bool> Selected = false, FHoamatStep OnStep = FHoamatStep(), FSimpleDelegate OnFocus = FSimpleDelegate(), TAttribute<bool> Enabled = true, bool bDangerous = false);
	TSharedRef<SWidget> MenuItem(const FString& Id, int32 Row, const FText& Text, FSimpleDelegate OnPick, const FText& Below = FText());
	TSharedRef<SWidget> ButtonItem(const FString& Id, FHoamatNav Nav, const FText& Text, FSimpleDelegate OnPick, EHoamatUiLook Look = EHoamatUiLook::Button, bool bDangerous = false);
	TSharedRef<SWidget> Facts(const TArray<TPair<FText, FText>>& List) const;
	TSharedRef<SWidget> Tabs(const TArray<FText>& Names, int32 On, TFunction<void(int32)> OnTab);
	TSharedRef<SWidget> Hint(const TArray<FKey>& Keys, const TArray<FKey>& Pad, const FText& Text, FSimpleDelegate Do = FSimpleDelegate());
	TSharedRef<SWidget> BackHint(const FText& Text);
	TSharedRef<SWidget> SelectHint(const FText& Text);
	TSharedRef<SWidget> Foot(const TArray<TSharedRef<SWidget>>& Hints, const TSharedRef<SWidget>& Left, bool bLine = true) const;
	TSharedRef<SWidget> Page(const TSharedRef<SWidget>& Head, const TSharedRef<SWidget>& Body, const TSharedRef<SWidget>& Footer) const;
	TSharedRef<SWidget> Panel(const TSharedRef<SWidget>& Inner, FMargin Padding = FMargin(32, 28)) const;
	TSharedRef<SWidget> Scrolled(const TSharedRef<SWidget>& Inner) const;
	TSharedRef<SWidget> Ground(bool bVeil) const;
	TSharedRef<SWidget> MapPicture(TFunction<FHoamatMapView()> View, FVector2D Size = FVector2D(100, 100), bool bLive = false) const;
	TSharedRef<SWidget> TwoNames(const FHoamatMapPlace& Place, bool bShort, int32 Size, bool bDim = false) const;
	void Ask(const FText& Title, const FText& Body, const TArray<FButton>& Buttons, bool bKeep = false);
	void CloseQuestion();
	FHoamatMapView AroundPlayer(double MetresPerUnit) const;
	FHoamatMapView AroundPlace(FName Place, double MetresPerUnit, bool bLabels) const;

	// --- screens (HoamatUiScreens.cpp)
	TSharedRef<SWidget> BuildTitle();
	TSharedRef<SWidget> BuildSlots(bool bSave);
	TSharedRef<SWidget> BuildNewGame();
	TSharedRef<SWidget> BuildPause();
	TSharedRef<SWidget> BuildSettings();
	TSharedRef<SWidget> BuildGarage();
	TSharedRef<SWidget> BuildNotebook();
	TSharedRef<SWidget> BuildHelp();
	TSharedRef<SWidget> BuildCredits();
	TSharedRef<SWidget> BuildLoading();
	TSharedRef<SWidget> BuildEnd();
	TSharedRef<SWidget> BuildTalk();
	void ShowSlot(const FString& Slot);
	void LoadSlot(const FString& Slot);
	void SaveSlot(const FString& Slot);
	void DeleteSlot();
	FText SlotTitle(const FHoamatSlotInfo& Info) const;
	/** Name of the playthrough a save belongs to */
	FText GameTitle(const FHoamatSlotInfo& Info) const;
	FString NewName;
	void AskLeave(bool bQuit);
	TSharedRef<SWidget> SettingRow(const FHoamatSetting& Setting, int32 Row);
	FText SettingValue(const FHoamatSetting& Setting) const;
	void StepSetting(FName Id, int32 By);
	void ShowAbout(const FString& Id);
	void ResetPage();
	void ApplyDisplay();
	void Listen(FName Control);
	bool Hear(const FKey& Key);
	TArray<TSharedPtr<FJsonObject>> Credits() const;

	// --- map and photo (HoamatUiWorld.cpp)
	TSharedRef<SWidget> BuildMap();
	void PickPlace(FName Place);
	void ScrollTo(const TSharedRef<SHoamatUiItem>& Item);
	void PickPoint(const FMapPoint& Point);
	void ShowTarget();
	void ToggleRoute();
	void FrameTarget();
	void MoveMap(float Delta);
	void KeepMapInside();
	TSharedRef<SWidget> BuildPhoto();
	void StartPhoto();
	void EndPhoto();
	void MovePhoto(float Delta);
	void ApplyPhoto();
	void TakePhoto();
	friend class SHoamatBigMap;
	friend class SHoamatPhotoView;

	// --- driving display (HoamatUiHud.cpp)
	void WatchDrive(float Delta);
	void DrawHud(FHoamatPainter& P);
	void DrawCluster(FHoamatPainter& P, FVector2f Corner, bool bReduced);
	void AddHud();
	/** full, reduced or off */
	FString HudKind() const;
	/** Distance of the displays from the edge of the picture */
	FMargin HudEdge() const;
	bool ShowsMinimap() const;
};
