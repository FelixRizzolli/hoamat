#include "HoamatUiRoot.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatUiConfig.h"
#include "HoamatUiKeys.h"
#include "HoamatUiText.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace HoamatUi;

namespace
{
	constexpr float RailWidth = 500;
	constexpr double Nearest = 1.5;
	constexpr double Farthest = 20;
	/** A route is never shown closer or farther than this */
	constexpr double NearestFrame = 2;
	constexpr double FarthestFrame = 9;
	constexpr float DeadZone = 0.2f;

	constexpr float PhotoWideMm = 24;
	constexpr float PhotoRangeMm = 100;
	constexpr float FilmMm = 36;
	const TCHAR* PhotoIds[] = { TEXT("fov"), TEXT("roll"), TEXT("focus"), TEXT("blur"), TEXT("exposure") };
	constexpr float PhotoStart[] = { 0.45f, 0.5f, 0.4f, 0.25f, 0.5f };

	float PhotoRoll(float Part) { return (Part - 0.5f) * 60; }
	float PhotoFocus(float Part) { return 2 + Part * 60; }
	float PhotoExposure(float Part) { return (Part - 0.5f) * 6; }

	float StickOf(const TMap<FKey, float>& Sticks, const FKey& Key)
	{
		const float Value = Sticks.FindRef(Key);
		return FMath::Abs(Value) < DeadZone ? 0 : (FMath::Abs(Value) - DeadZone) / (1 - DeadZone) * FMath::Sign(Value);
	}
}

/** The map behind the list. Dragging moves it, a click marks a point and the wheel zooms. */
class SHoamatBigMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHoamatBigMap) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, SHoamatUiRoot* InRoot)
	{
		Root = InRoot;
		SetClipping(EWidgetClipping::ClipToBounds);
		ForceVolatile(true);
	}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100, 100); }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}
		Moved = 0;
		return FReply::Handled().CaptureMouse(AsShared());
	}
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!HasMouseCapture())
		{
			return FReply::Unhandled();
		}
		const FVector2D By = FVector2D(Event.GetCursorDelta()) / Geometry.Scale;
		Moved += By.Size();
		Root->Map.Centre -= By * Root->Map.MetresPerUnit;
		Root->KeepMapInside();
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!HasMouseCapture())
		{
			return FReply::Unhandled();
		}
		if (Moved < 5)
		{
			Root->PickPoint(Root->Map.ToMap(FVector2f(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())), FVector2f(Geometry.GetLocalSize())));
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		// the point under the pointer stays where it is
		const FVector2f At(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
		const FVector2f Size(Geometry.GetLocalSize());
		const FMapPoint Before = Root->Map.ToMap(At, Size);
		Root->Map.MetresPerUnit = FMath::Clamp(Root->Map.MetresPerUnit * FMath::Pow(0.87, double(Event.GetWheelDelta())), Nearest, Farthest);
		Root->Map.Centre += Before - Root->Map.ToMap(At, Size);
		Root->KeepMapInside();
		return FReply::Handled();
	}
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		FHoamatPainter Painter(Out, Layer, Geometry, Style.GetColorAndOpacityTint().A);
		FHoamatMap::Get().Draw(Painter, Root->Map);
		return Painter.GetLayer();
	}

private:
	SHoamatUiRoot* Root = nullptr;
	double Moved = 0;
};

// --- map

TSharedRef<SWidget> SHoamatUiRoot::BuildMap()
{
	if (!bMapSet)
	{
		bMapSet = true;
		Map.bLabels = true;
		Map.bStreets = true;
		Map.MetresPerUnit = 6;
		Map.Centre = FHoamatMap::FromWorld(Owner->GetDrive().Location);
	}
	Map.Anchor = FVector2f((RailWidth + Virtual.X) / 2 / Virtual.X, 0.5f);
	Map.Player = FHoamatMap::FromWorld(Owner->GetDrive().Location);
	Map.Targets = TargetPoints();
	Map.PlayerYaw = FMath::DegreesToRadians(Owner->GetDrive().Yaw + 90);
	KeepMapInside();
	if (Map.Marker && !Route)
	{
		// the player has moved since the place was chosen
		Plan = FHoamatMap::Get().FindRoute(*Map.Player, *Map.Marker);
	}

	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	int32 Row = 0;
	const TPair<const TCHAR*, bool FHoamatMapView::*> Filters[] = { { TEXT("towns"), &FHoamatMapView::bTowns }, { TEXT("hamlets"), &FHoamatMapView::bHamlets },
		{ TEXT("streets"), &FHoamatMapView::bStreets }, { TEXT("rail"), &FHoamatMapView::bRailway }, { TEXT("relief"), &FHoamatMapView::bContours } };
	for (const TPair<const TCHAR*, bool FHoamatMapView::*>& Filter : Filters)
	{
		bool FHoamatMapView::* Which = Filter.Value;
		List->AddSlot().AutoHeight()
		[
			Item(FString(TEXT("filter.")) + Filter.Key, { 0, Row++, 0 }, EHoamatUiLook::Plain, SNew(SBox).MinDesiredHeight(50).VAlign(VAlign_Center).Padding(14, 4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 16, 0)
				[
					SNew(SHoamatPaint).Live(true).Size(FVector2D(26, 26)).OnDraw_Lambda([this, Which](FHoamatPainter& P)
					{
						if (Map.*Which)
						{
							P.Box(FVector2f(0), P.Size, C().Accent);
							P.Lines({ { 6, 13 }, { 11, 19 }, { 20, 7 } }, C().Ink, 3.5f);
						}
						else
						{
							P.Ring(FVector2f(0), P.Size, C().Muted);
						}
					})
				]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Words(T(FString(TEXT("map.")) + Filter.Key), Size::Body, C().Text)]
			], FSimpleDelegate::CreateLambda([this, Which] { Map.*Which = !(Map.*Which); }))
		];
	}
	List->AddSlot().AutoHeight().Padding(14, 18, 0, 8)
	[
		SNew(STextBlock).Text(T(TEXT("map.places")).ToUpper()).Font(Spaced(Size::Tiny, "Bold", 140)).ColorAndOpacity(C().Accent)
	];
	TArray<const FHoamatMapPlace*> Places;
	for (const FHoamatMapPlace& Place : FHoamatMap::Get().GetPlaces())
	{
		Places.Add(&Place);
	}
	Places.Sort([](const FHoamatMapPlace& A, const FHoamatMapPlace& B)
	{
		return A.bTown != B.bTown ? A.bTown : FHoamatMap::Get().PlaceName(A.Id).CompareTo(FHoamatMap::Get().PlaceName(B.Id)) < 0;
	});
	for (const FHoamatMapPlace* Place : Places)
	{
		const FName Id = Place->Id;
		List->AddSlot().AutoHeight()
		[
			Item(TEXT("place.") + Id.ToString(), { 0, Row++, 0 }, EHoamatUiLook::Plain, SNew(SBox).MinDesiredHeight(54).VAlign(VAlign_Center).Padding(14, 4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Words(FHoamatMap::Get().PlaceName(Id), Size::Body, C().Text, "Regular", true)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)[Words(Distance(FVector2D::Distance(Place->At, *Map.Player)), Size::Small, C().Muted)]
			], FSimpleDelegate::CreateLambda([this, Id] { PickPlace(Id); }), TAttribute<bool>::CreateLambda([this, Id] { return MapPlace == Id; }))
		];
	}
	const TSharedRef<SWidget> Out = SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SHoamatBigMap, this)]
		+ SOverlay::Slot().HAlign(HAlign_Left)
		[
			SNew(SBox).WidthOverride(RailWidth)
			[
				SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Rail).Padding(30, 48, 20, 0)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(14, 0, 0, 18)[Words(T(TEXT("map.title")), Size::Heading, C().Text, "Light")]
					+ SVerticalBox::Slot().FillHeight(1)[Scrolled(List)]
				]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0, 48, 44, 0)[SNew(SBox).WidthOverride(540)[SAssignNew(TargetBox, SBox)]]
		+ SOverlay::Slot().VAlign(VAlign_Bottom).Padding(RailWidth, 0, 0, 0)
		[
			SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Rail).Padding(0)
			[
				Foot({
					Hint({ EKeys::MouseWheelAxis }, { EKeys::Gamepad_LeftTriggerAxis, EKeys::Gamepad_RightTriggerAxis }, T(TEXT("map.zoom"))),
					Hint({ EKeys::LeftMouseButton }, { EKeys::Gamepad_Left2D }, T(TEXT("map.move"))),
					Hint({ EKeys::H }, { EKeys::Gamepad_FaceButton_Top }, T(TEXT("map.centre")), FSimpleDelegate::CreateLambda([this]
					{
						Map.Centre = *Map.Player;
						KeepMapInside();
					})),
					BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget, false)
			]
		];
	ShowTarget();
	return Out;
}

void SHoamatUiRoot::KeepMapInside()
{
	const FBox2D Whole = FHoamatMap::Get().GetBounds();
	Map.MetresPerUnit = FMath::Clamp(Map.MetresPerUnit, Nearest, Farthest);
	Map.Centre.X = FMath::Clamp(Map.Centre.X, Whole.Min.X, Whole.Max.X);
	Map.Centre.Y = FMath::Clamp(Map.Centre.Y, Whole.Min.Y, Whole.Max.Y);
}

void SHoamatUiRoot::MoveMap(float Delta)
{
	const auto Is = [this](const FKey& Key) { return Held.Contains(Key) ? 1.f : 0.f; };
	const FVector2D By(StickOf(Sticks, EKeys::Gamepad_LeftX) + Is(EKeys::D) - Is(EKeys::A), Is(EKeys::S) - Is(EKeys::W) - StickOf(Sticks, EKeys::Gamepad_LeftY));
	const float Zoom = StickOf(Sticks, EKeys::Gamepad_RightTriggerAxis) - StickOf(Sticks, EKeys::Gamepad_LeftTriggerAxis) + Is(EKeys::PageUp) - Is(EKeys::PageDown);
	if (!By.IsNearlyZero() || Zoom != 0)
	{
		Map.Centre += By * 900 * Delta * Map.MetresPerUnit;
		Map.MetresPerUnit *= FMath::Exp(-1.6f * Zoom * Delta);
		KeepMapInside();
	}
}

void SHoamatUiRoot::PickPlace(FName Place)
{
	const FHoamatMapPlace* Found = FHoamatMap::Get().FindPlace(Place);
	if (Found)
	{
		MapPlace = Place;
		Map.Marker = Found->At;
		Plan = FHoamatMap::Get().FindRoute(FHoamatMap::FromWorld(Owner->GetDrive().Location), Found->At);
		FrameTarget();
		ShowTarget();
	}
}

void SHoamatUiRoot::PickPoint(const FMapPoint& Point)
{
	MapPlace = NAME_None;
	Map.Marker = Point;
	Plan = FHoamatMap::Get().FindRoute(FHoamatMap::FromWorld(Owner->GetDrive().Location), Point);
	ShowTarget();
}

void SHoamatUiRoot::FrameTarget()
{
	FBox2D Frame(ForceInit);
	if (Plan)
	{
		for (const FMapPoint& Point : Plan->Points)
		{
			Frame += Point;
		}
	}
	Frame += *Map.Marker;
	// the room between the list and the panel of the goal
	const FVector2D Room(FMath::Max(300., Virtual.X - RailWidth - 540 - 160), FMath::Max(300., Virtual.Y - 84 - 160));
	const FVector2D Extent = Frame.GetSize() / Room;
	Map.MetresPerUnit = FMath::Clamp(FMath::Max(Extent.X, Extent.Y), NearestFrame, FarthestFrame);
	Map.Centre = Frame.GetCenter() + FVector2D(540 / 2, 84 / 2) * Map.MetresPerUnit;
	if (Extent.GetMax() > FarthestFrame)
	{
		// too long for one picture: the goal counts
		Map.Centre = *Map.Marker + FVector2D(540 / 2, 0) * Map.MetresPerUnit;
	}
	KeepMapInside();
}

void SHoamatUiRoot::ShowTarget()
{
	if (!TargetBox)
	{
		return;
	}
	Items.RemoveAll([](const TWeakPtr<SHoamatUiItem>& One) { return !One.IsValid() || One.Pin()->GetId() == TEXT("map.route"); });
	Map.Covered.Reset();
	Map.Route = Route ? &Route.GetValue() : Plan.GetPtrOrNull();
	if (!Map.Marker)
	{
		TargetBox->SetContent(SNullWidget::NullWidget);
		return;
	}
	Map.Covered.Add(FBox2f(FVector2f(Virtual.X - 600, 30), FVector2f(Virtual.X, 560)));
	const FHoamatMapPlace* Place = FHoamatMap::Get().FindPlace(MapPlace);
	const TSharedRef<SVerticalBox> Out = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Place ? TwoNames(*Place, false, Size::Menu) : Words(T(TEXT("map.marker")), Size::Menu, C().Text)];
	if (Plan)
	{
		Out->AddSlot().AutoHeight().Padding(0, 20, 0, 0)[Facts({
			{ T(TEXT("map.length")), Distance(Plan->Length) }, { T(TEXT("map.time")), T(TEXT("map.duration"), Duration(FMath::Max(60., Plan->Seconds))) },
			{ T(TEXT("map.climb")), Height(Plan->Climb) }, { T(TEXT("map.descent")), Height(Plan->Descent) } })];
		Out->AddSlot().AutoHeight().Padding(0, 20, 0, 0)
		[
			SNew(SHoamatPaint).Size(FVector2D(100, 120)).OnDraw_Lambda([this](FHoamatPainter& P)
			{
				if (Plan)
				{
					FHoamatMap::DrawProfile(P, *Plan);
				}
			})
		];
		Out->AddSlot().AutoHeight().Padding(0, 20, 0, 0)
		[
			ButtonItem(TEXT("map.route"), { 1, 0, 0 }, T(Route ? TEXT("map.route_clear") : TEXT("map.route")), FSimpleDelegate::CreateLambda([this] { ToggleRoute(); }),
				Route ? EHoamatUiLook::Button : EHoamatUiLook::Primary)
		];
	}
	else
	{
		Out->AddSlot().AutoHeight().Padding(0, 20, 0, 0)[Words(T(TEXT("map.no_route")), Size::Body, C().Text, "Regular", true)];
		Out->AddSlot().AutoHeight().Padding(0, 4, 0, 0)[Words(T(TEXT("map.no_route_text")), Size::Medium, C().Muted, "Regular", true)];
	}
	TargetBox->SetContent(Panel(Out));
}

void SHoamatUiRoot::ToggleRoute()
{
	Route = Route ? TOptional<FHoamatRoute>() : Plan;
	ShowTarget();
	FocusItem(TEXT("map.route"));
}

// --- photo mode

/** Turns the photo camera while a mouse button is held */
class SHoamatPhotoView : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHoamatPhotoView) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, SHoamatUiRoot* InRoot) { Root = InRoot; }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100, 100); }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override { return FReply::Handled().CaptureMouse(AsShared()); }
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override { return FReply::Handled().ReleaseMouseCapture(); }
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!HasMouseCapture())
		{
			return FReply::Unhandled();
		}
		Root->PhotoTurn.Yaw += Event.GetCursorDelta().X * 0.12;
		Root->PhotoTurn.Pitch = FMath::Clamp(Root->PhotoTurn.Pitch - Event.GetCursorDelta().Y * 0.12, -85., 85.);
		return FReply::Handled();
	}
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		Root->PhotoValues[0] = FMath::Clamp(Root->PhotoValues[0] + Event.GetWheelDelta() * 0.05f, 0.f, 1.f);
		return FReply::Handled();
	}
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		FHoamatPainter P(Out, Layer, Geometry, 1);
		if (Root->bPhotoGrid)
		{
			for (const float Part : { 1 / 3.f, 2 / 3.f })
			{
				P.Box(FVector2f(P.Size.X * Part, 0), FVector2f(2, P.Size.Y), FLinearColor(1, 1, 1, 0.5f), false);
				P.Box(FVector2f(0, P.Size.Y * Part), FVector2f(P.Size.X, 2), FLinearColor(1, 1, 1, 0.5f), false);
			}
		}
		if (Root->Flash > 0)
		{
			P.Box(FVector2f(0), P.Size, FLinearColor(1, 1, 1, Root->Flash * 0.7f), false);
		}
		return P.GetLayer();
	}

private:
	SHoamatUiRoot* Root = nullptr;
};

TSharedRef<SWidget> SHoamatUiRoot::BuildPhoto()
{
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(20, 4, 0, 10)[Words(T(TEXT("photo.title")), Size::Menu, C().Text)];
	const auto Row = [this](const FText& Name, const TSharedRef<SWidget>& Control)
	{
		return SNew(SBox).MinDesiredHeight(54).VAlign(VAlign_Center).Padding(20, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Words(Name, Size::Body, C().Text, "Regular", true)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(350)[Control]]
		];
	};
	constexpr int32 Count = UE_ARRAY_COUNT(PhotoIds);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const TSharedRef<SWidget> Control = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[
				SNew(SHoamatTrack).Value_Lambda([this, Index] { return PhotoValues[Index]; }).OnValue_Lambda([this, Index](float Value) { PhotoValues[Index] = Value; })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(110)
				[
					SNew(STextBlock).Font(Font(Size::Body)).ColorAndOpacity(C().Text).Justification(ETextJustify::Right).Text_Lambda([this, Index]
					{
						const float Value = PhotoValues[Index];
						switch (Index)
						{
						case 0: return T(TEXT("unit.mm"), Number(FMath::RoundToFloat(PhotoWideMm + Value * PhotoRangeMm)));
						case 1: return T(TEXT("unit.degrees"), Number(FMath::RoundToFloat(PhotoRoll(Value))));
						case 2: return Height(PhotoFocus(Value));
						case 3: return T(TEXT("unit.percent"), Number(FMath::RoundToFloat(Value * 100)));
						default: return Number(PhotoExposure(Value), 1);
						}
					})
				]
			];
		List->AddSlot().AutoHeight()
		[
			Item(FString(TEXT("photo.")) + PhotoIds[Index], { 0, Index, 0 }, EHoamatUiLook::Plain, Row(T(FString(TEXT("photo.")) + PhotoIds[Index]), Control), FSimpleDelegate(), false,
				FHoamatStep::CreateLambda([this, Index](int32 By) { PhotoValues[Index] = FMath::Clamp(PhotoValues[Index] + By * 0.05f, 0.f, 1.f); }))
		];
	}
	const TSharedRef<SWidget> Grid = SNew(STextBlock).Font(Font(Size::Body)).ColorAndOpacity(C().Text).Justification(ETextJustify::Right)
		.Text_Lambda([this] { return T(bPhotoGrid ? TEXT("common.on") : TEXT("common.off")); });
	List->AddSlot().AutoHeight()
	[
		Item(TEXT("photo.grid"), { 0, Count, 0 }, EHoamatUiLook::Plain, Row(T(TEXT("photo.grid")), Grid), FSimpleDelegate::CreateLambda([this] { bPhotoGrid = !bPhotoGrid; }), false,
			FHoamatStep::CreateLambda([this](int32) { bPhotoGrid = !bPhotoGrid; }))
	];
	List->AddSlot().AutoHeight()
	[
		Item(TEXT("photo.reset"), { 0, Count + 1, 0 }, EHoamatUiLook::Plain, Row(T(TEXT("photo.reset")), SNullWidget::NullWidget), FSimpleDelegate::CreateLambda([this]
		{
			FMemory::Memcpy(PhotoValues, PhotoStart, sizeof(PhotoValues));
			bPhotoGrid = false;
		}))
	];
	return SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SHoamatPhotoView, this)]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(56, 0, 0, 112)[SNew(SBox).WidthOverride(720)[Panel(List, FMargin(20))]]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Rail).Padding(0)
			[
				Foot({
					Hint({ EKeys::W, EKeys::A, EKeys::S, EKeys::D }, { EKeys::Gamepad_Left2D }, T(TEXT("photo.move"))),
					Hint({ EKeys::Q, EKeys::E }, { EKeys::Gamepad_LeftTriggerAxis, EKeys::Gamepad_RightTriggerAxis }, T(TEXT("photo.up_down"))),
					Hint({ EKeys::H }, { EKeys::Gamepad_FaceButton_Top }, T(TEXT("photo.hide")), FSimpleDelegate::CreateLambda([this] { bPhotoHidden = true; })),
					Hint({ EKeys::F }, { EKeys::Gamepad_FaceButton_Left }, T(TEXT("photo.take")), FSimpleDelegate::CreateLambda([this] { TakePhoto(); })),
					BackHint(T(TEXT("common.back"))) }, SNullWidget::NullWidget, false)
			]
		];
}

void SHoamatUiRoot::StartPhoto()
{
	APlayerController* Player = Owner->Player();
	if (!Player || !Player->PlayerCameraManager)
	{
		return;
	}
	bPhotoHidden = false;
	const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
	PhotoTurn = Player->PlayerCameraManager->GetCameraRotation();
	PhotoTurn.Roll = 0;
	PhotoCentre = Owner->GetDrive().bPlaying ? Owner->GetDrive().Location : Eye;
	FActorSpawnParameters How;
	How.ObjectFlags |= RF_Transient;
	ACameraActor* Camera = Player->GetWorld()->SpawnActor<ACameraActor>(Eye, PhotoTurn, How);
	if (!Camera)
	{
		return;
	}
	Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	PhotoCamera = Camera;
	ViewBefore = Player->GetViewTarget();
	Player->SetViewTarget(Camera);
	if (Saves())
	{
		Saves()->BlockAutoSave(TEXT("photo"), true);
	}
	ApplyPhoto();
}

void SHoamatUiRoot::EndPhoto()
{
	bPhotoHidden = false;
	if (Saves())
	{
		Saves()->BlockAutoSave(TEXT("photo"), false);
	}
	if (APlayerController* Player = Owner->Player())
	{
		Player->SetViewTarget(ViewBefore.IsValid() ? ViewBefore.Get() : Player->GetPawn());
	}
	if (PhotoCamera.IsValid())
	{
		PhotoCamera->Destroy();
	}
	PhotoCamera = nullptr;
}

void SHoamatUiRoot::MovePhoto(float Delta)
{
	ACameraActor* Camera = PhotoCamera.Get();
	if (!Camera)
	{
		return;
	}
	const auto Is = [this](const FKey& Key) { return Held.Contains(Key) ? 1.f : 0.f; };
	PhotoTurn.Yaw += StickOf(Sticks, EKeys::Gamepad_RightX) * 80 * Delta;
	PhotoTurn.Pitch = FMath::Clamp(PhotoTurn.Pitch + StickOf(Sticks, EKeys::Gamepad_RightY) * 60 * Delta, -85., 85.);
	const FVector Wish(StickOf(Sticks, EKeys::Gamepad_LeftY) + Is(EKeys::W) - Is(EKeys::S), StickOf(Sticks, EKeys::Gamepad_LeftX) + Is(EKeys::D) - Is(EKeys::A),
		StickOf(Sticks, EKeys::Gamepad_RightTriggerAxis) - StickOf(Sticks, EKeys::Gamepad_LeftTriggerAxis) + Is(EKeys::E) - Is(EKeys::Q));
	if (!Wish.IsNearlyZero())
	{
		const FHoamatUiConfig& Config = FHoamatUiConfig::Get();
		const FVector From = Camera->GetActorLocation();
		FVector To = From + (FRotator(0, PhotoTurn.Yaw, 0).RotateVector(FVector(Wish.X, Wish.Y, 0)) + FVector(0, 0, Wish.Z)) * Config.PhotoSpeedMetres * 100 * Delta;
		To = PhotoCentre + (To - PhotoCentre).GetClampedToMaxSize(Config.PhotoRadiusMetres * 100);
		// not through the ground or a wall
		FHitResult Hit;
		FCollisionQueryParams How(SCENE_QUERY_STAT(HoamatPhoto), false, Camera);
		if (!Camera->GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(20), How) || Hit.bStartPenetrating)
		{
			Camera->SetActorLocation(To);
		}
	}
	ApplyPhoto();
	if (PhotoAsked > 0)
	{
		const bool bThere = IFileManager::Get().FileSize(*PhotoFile) > 0;
		if (bThere || Now - PhotoAsked > 5)
		{
			PhotoAsked = 0;
			Owner->ShowMessage(T(bThere ? TEXT("msg.photo_saved") : TEXT("msg.photo_failed")), FText::AsCultureInvariant(bThere ? FPaths::GetCleanFilename(PhotoFile) : FString()));
		}
	}
}

void SHoamatUiRoot::ApplyPhoto()
{
	ACameraActor* Camera = PhotoCamera.Get();
	APlayerController* Player = Owner->Player();
	if (!Camera || !Player || !Player->PlayerCameraManager)
	{
		return;
	}
	Camera->SetActorRotation(FRotator(PhotoTurn.Pitch, PhotoTurn.Yaw, PhotoRoll(PhotoValues[1])));
	UCameraComponent* Lens = Camera->GetCameraComponent();
	Lens->SetFieldOfView(FMath::RadiansToDegrees(2 * FMath::Atan(FilmMm / 2 / (PhotoWideMm + PhotoValues[0] * PhotoRangeMm))));
	FPostProcessSettings& Look = Lens->PostProcessSettings;
	Look.bOverride_DepthOfFieldFocalDistance = true;
	Look.DepthOfFieldFocalDistance = PhotoFocus(PhotoValues[2]) * 100;
	Look.bOverride_DepthOfFieldSensorWidth = true;
	Look.DepthOfFieldSensorWidth = FilmMm;
	Look.bOverride_DepthOfFieldFstop = true;
	// from everything sharp to a wide open lens
	Look.DepthOfFieldFstop = FMath::Lerp(32.f, 1.4f, FMath::Sqrt(PhotoValues[3]));
	Look.bOverride_AutoExposureBias = true;
	Look.AutoExposureBias = PhotoExposure(PhotoValues[4]);
	Look.bOverride_MotionBlurAmount = true;
	Look.MotionBlurAmount = 0;
	// the engine leaves the view alone while the game is paused
	Player->PlayerCameraManager->UpdateCamera(0);
}

void SHoamatUiRoot::TakePhoto()
{
	if (PhotoAsked > 0 || !PhotoCamera.IsValid())
	{
		return;
	}
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Photos"));
	IFileManager::Get().MakeDirectory(*Folder, true);
	PhotoFile = Folder / FString::Printf(TEXT("Hoamat %s.png"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H.%M.%S.%s")));
	FScreenshotRequest::RequestScreenshot(PhotoFile, false, false);
	PhotoAsked = FMath::Max(Now, 0.001);
	Flash = 1;
}
