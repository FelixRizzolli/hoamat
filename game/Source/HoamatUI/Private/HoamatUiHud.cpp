#include "HoamatUiRoot.h"

#include "HoamatProgress.h"
#include "HoamatSettings.h"
#include "HoamatStanding.h"
#include "HoamatUiConfig.h"
#include "HoamatUiKeys.h"
#include "HoamatUiPictures.h"
#include "HoamatUiText.h"
#include "HoamatVehicleData.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace HoamatUi;

namespace
{
	const FVector2D MinimapSize(348, 236);
	constexpr float NameHeight = 74;
	constexpr float HealthHeight = 32;
	constexpr float ClusterWidth = 410;
	constexpr double SaveSignSeconds = 1.6;
	/** The line of the sign needs this long, even when the file is written at once */
	constexpr double SaveLineSeconds = 0.8;
	constexpr double MoneySeconds = 5;
	constexpr double LostInterestSeconds = 4;
	/** Height of the letters above the line they stand on, as a part of the line height */
	constexpr float BaseLine = 0.791f;

	FLinearColor Alarm() { return Hex(TEXT("F0715A")); }
}

FString SHoamatUiRoot::HudKind() const
{
	return Settings() ? Settings()->GetValue(TEXT("hud")) : TEXT("full");
}

FMargin SHoamatUiRoot::HudEdge() const
{
	const float Safe = Settings() ? Settings()->GetNumber(TEXT("safe_edge")) : 0;
	return FMargin(48 + Virtual.X * Safe, 44 + Virtual.Y * Safe);
}

bool SHoamatUiRoot::ShowsMinimap() const
{
	return Screen == EHoamatScreen::None && Owner->GetDrive().bPlaying && HudKind() == TEXT("full") && Settings()->GetValue(TEXT("minimap")) != TEXT("off");
}

void SHoamatUiRoot::AddHud()
{
	Layers->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(TAttribute<FMargin>::CreateLambda([this]
	{
		const FMargin Edge = HudEdge();
		return FMargin(Edge.Left + 6, 0, 0, Edge.Bottom + NameHeight + 8 + HealthHeight);
	}))
	[
		SNew(SBox).WidthOverride(MinimapSize.X).HeightOverride(MinimapSize.Y)
		.Visibility_Lambda([this] { return ShowsMinimap() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		[
			MapPicture([this]
			{
				FHoamatMapView View = AroundPlayer(FHoamatUiConfig::Get().MinimapScale);
				View.Turn = Settings()->GetValue(TEXT("minimap")) == TEXT("turn") ? -View.PlayerYaw : 0;
				// more of what lies ahead
				View.Anchor = FVector2f(0.5f, View.Turn != 0 ? 0.68f : 0.5f);
				View.bNorth = true;
				View.bKeepTargets = true;
				return View;
			}, FVector2D(100, 100), true)
		]
	];
	Layers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(TAttribute<FMargin>::CreateLambda([this] { return FMargin(0, 0, 0, HudEdge().Bottom); }))
	[
		SNew(SVerticalBox).Visibility_Lambda([this] { return Screen == EHoamatScreen::None ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 16)[SAssignNew(PromptBox, SBox)]
		// between the map and the speed
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SAssignNew(SubtitleBox, SBox).MaxDesiredWidth_Lambda([this] { return FOptionalSize(FMath::Max(400.f, float(Virtual.X) - 1080)); })]
	];
	Layers->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([this]
	{
		const FMargin Edge = HudEdge();
		return FMargin(0, Edge.Top + (Now < MoneyShown ? 68 : 0), Edge.Right, 0);
	}))
	[
		SNew(SBox).WidthOverride(480).Visibility_Lambda([this]
		{
			return Screen == EHoamatScreen::None || (Screen == EHoamatScreen::Photo && !bPhotoHidden) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
		})
		[
			SAssignNew(ToastList, SVerticalBox)
		]
	];
	Layers->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([this]
	{
		const FMargin Edge = HudEdge();
		return FMargin(Edge.Left, Edge.Top, 0, 0);
	}))
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
		[
			SAssignNew(GoalBox, SBox).Visibility_Lambda([this]
			{
				return Screen == EHoamatScreen::None && Owner->GetDrive().bPlaying && HudKind() != TEXT("off") ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SBorder).BorderImage(Box()).BorderBackgroundColor_Lambda([this] { return C().Plate; }).Padding(22, 12)
			.Visibility_Lambda([this]
			{
				return Screen == EHoamatScreen::None && SaveShown > 0 && (SaveEnded == 0 || Now < SaveEnded + SaveSignSeconds) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SHoamatPaint).Live(true).Size(FVector2D(120, 34)).OnDraw_Lambda([this](FHoamatPainter& P)
					{
						// waits just before the end until the file is written
						const float Drawn = IsStill() ? 1 : float(Now - SaveShown) / SaveLineSeconds;
						HoamatPictures::Ridge(P, SaveEnded > 0 || IsStill() ? Drawn : FMath::Min(Drawn, 0.9f), 2);
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(18, 0, 0, 0)
				[
					SNew(STextBlock).Font(Font(Size::Medium)).ColorAndOpacity_Lambda([this] { return FSlateColor(C().Text); })
					.Text_Lambda([this] { return T(SaveEnded > 0 && Now >= SaveEnded ? TEXT("save.saved") : TEXT("save.saving")); })
				]
			]
		]
	];
}

TArray<FMapPoint> SHoamatUiRoot::TargetPoints() const
{
	TArray<FMapPoint> Out;
	for (const FHoamatUiTarget& Target : Owner->GetTargets())
	{
		for (const FVector2D& Place : Target.Places)
		{
			Out.Add(FHoamatMap::FromWorld(FVector(Place, 0)));
		}
	}
	return Out;
}

TOptional<float> SHoamatUiRoot::TargetTurn() const
{
	const FHoamatDrive& Drive = Owner->GetDrive();
	const FVector2D From(Drive.Location);
	const FVector2D* Place = Owner->GetTargets().IsEmpty() ? nullptr : Owner->GetTargets().Last().Nearest(From);
	if (!Place)
	{
		return {};
	}
	// on foot the player looks around without turning the body
	const APlayerController* Player = Owner->Player();
	const float Ahead = Drive.Vehicle || !Player ? Drive.Yaw : float(Player->GetControlRotation().Yaw);
	const FVector2D Way = *Place - From;
	return FMath::UnwindDegrees(float(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X))) - Ahead);
}

void SHoamatUiRoot::ShowTargets()
{
	Map.Targets = TargetPoints();
	if (!GoalBox)
	{
		return;
	}
	if (Owner->GetTargets().IsEmpty())
	{
		GoalBox->SetContent(SNullWidget::NullWidget);
		return;
	}
	const FHoamatUiTarget& Target = Owner->GetTargets().Last();
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	if (!Target.Places.IsEmpty())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 20, 0)
		[
			SNew(SBox).WidthOverride(84)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(SHoamatPaint).Live(true).Size(FVector2D(44, 44)).OnDraw_Lambda([this](FHoamatPainter& P)
					{
						if (const TOptional<float> Turn = TargetTurn())
						{
							TArray<FVector2f> Arrow = { { 0, -19 }, { 14, 15 }, { 0, 8 }, { -14, 15 } };
							for (FVector2f& Point : Arrow)
							{
								Point = P.Size / 2 + Point.GetRotated(*Turn);
							}
							P.Shape(Arrow, P.Size / 2, C().Accent);
						}
					})
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).Font(Font(Size::Small, "Bold")).ColorAndOpacity(C().Text).Text_Lambda([this]
					{
						const FVector2D From(Owner->GetDrive().Location);
						const FVector2D* Place = Owner->GetTargets().IsEmpty() ? nullptr : Owner->GetTargets().Last().Nearest(From);
						return Place ? Distance(FVector2D::Distance(From, *Place) / 100) : FText();
					})
				]
			]
		];
	}
	const TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Words(Target.Title, Size::Small, C().Soft, "Regular", true)];
	if (!Target.Step.IsEmpty())
	{
		Lines->AddSlot().AutoHeight().Padding(0, 2, 0, 0)[Words(Target.Step, Size::Body, C().Text, "Regular", true)];
	}
	Row->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Lines];
	GoalBox->SetContent(SNew(SBox).WidthOverride(460).Padding(0, 0, 0, 12)[SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Plate).Padding(20, 14)[Row]]);
}

void SHoamatUiRoot::SetPrompt(FName Control, const FText& What)
{
	PromptControl = Control;
	PromptText = What;
	if (!PromptBox)
	{
		return;
	}
	if (What.IsEmpty())
	{
		PromptBox->SetContent(SNullWidget::NullWidget);
		return;
	}
	const FKey Key = Settings()->GetKey(*(Control.ToString() + (bPad ? TEXT(".pad") : TEXT(".key1"))));
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	if (Key.IsValid())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)[HoamatKeys::Make(Key)];
	}
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Words(What, Size::Body, C().Text)];
	PromptBox->SetContent(SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Plate).Padding(20, 10)[Row]);
}

void SHoamatUiRoot::ShowSubtitle(const FText& Speaker, const FText& Line, float Seconds)
{
	if (SubtitleBox && Line.IsEmpty())
	{
		SubtitleBox->SetContent(SNullWidget::NullWidget);
		SubtitleLeft = 0;
		return;
	}
	if (!SubtitleBox || !Settings()->IsOn(TEXT("subtitles")))
	{
		return;
	}
	const FString Wanted = Settings()->GetValue(TEXT("subtitle_size"));
	const int32 Points = Wanted == TEXT("small") ? Size::Medium : Wanted == TEXT("large") ? 28 : Wanted == TEXT("huge") ? Size::Heading : 22;
	const bool bGround = Settings()->IsOn(TEXT("subtitle_background"));
	FSlateFontInfo Letters = Font(Points);
	if (!bGround)
	{
		Letters.OutlineSettings = FFontOutlineSettings(2, FLinearColor(0, 0, 0, 0.9f));
	}
	const FText All = Speaker.IsEmpty() ? Line : FText::Format(INVTEXT("{0}: {1}"), Speaker, Line);
	SubtitleBox->SetContent(SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(bGround ? C().Plate : FLinearColor::Transparent).Padding(22, 10)
	[
		SNew(STextBlock).Text(All).Font(Letters).ColorAndOpacity(C().Text).AutoWrapText(true).Justification(ETextJustify::Center)
	]);
	SubtitleLeft = Seconds;
}

void SHoamatUiRoot::ShowSaving(bool bRunning, bool bOk)
{
	if (bRunning)
	{
		SaveShown = FMath::Max(Now, 0.001);
		SaveEnded = 0;
	}
	else if (bOk)
	{
		SaveEnded = FMath::Max(Now, SaveShown + SaveLineSeconds);
		Sound(TEXT("saved"));
	}
	else
	{
		// a message tells the reason
		SaveShown = 0;
	}
}

void SHoamatUiRoot::Toast(const FHoamatMessage& Message)
{
	const TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Words(Message.Title, Size::Body, C().Text, "Bold", true)];
	if (!Message.Body.IsEmpty())
	{
		Lines->AddSlot().AutoHeight().Padding(0, 4, 0, 0)[Words(Message.Body, Size::Medium, C().Soft, "Regular", true)];
	}
	const TSharedRef<SWidget> Plate = SNew(SBorder).BorderImage(Box()).BorderBackgroundColor(C().Plate).Padding(22, 16)[Lines];
	ToastList->AddSlot().AutoHeight().Padding(0, 0, 0, 12)[Plate];
	Toasts.Add({ Plate, FHoamatUiConfig::Get().MessageSeconds });
	constexpr int32 Most = 3;
	if (Toasts.Num() > Most)
	{
		Toasts[0].Left = 0;
	}
}

void SHoamatUiRoot::ClearToasts()
{
	for (const FToast& Toast : Toasts)
	{
		ToastList->RemoveSlot(Toast.Widget.ToSharedRef());
	}
	Toasts.Reset();
}

void SHoamatUiRoot::WatchDrive(float Delta)
{
	if (SubtitleLeft > 0 && Screen == EHoamatScreen::None)
	{
		SubtitleLeft -= Delta;
		if (SubtitleLeft <= 0)
		{
			SubtitleBox->SetContent(SNullWidget::NullWidget);
		}
	}
	for (int32 Index = Toasts.Num() - 1; Index >= 0; --Index)
	{
		Toasts[Index].Left -= Screen == EHoamatScreen::None || Screen == EHoamatScreen::Photo ? Delta : 0;
		if (Toasts[Index].Left <= 0)
		{
			ToastList->RemoveSlot(Toasts[Index].Widget.ToSharedRef());
			Toasts.RemoveAt(Index);
		}
	}
	const FHoamatDrive& Drive = Owner->GetDrive();
	if (!Drive.bPlaying)
	{
		return;
	}
	const FHoamatHudState& Hud = Owner->Hud;
	if (LastMoney >= 0 && Hud.Money >= 0 && Hud.Money != LastMoney)
	{
		MoneyChange = (Now < MoneyShown ? MoneyChange : 0) + Hud.Money - LastMoney;
		MoneyShown = Now + MoneySeconds;
	}
	LastMoney = Hud.Money;
	const UHoamatStandingSubsystem* Standing = UHoamatStandingSubsystem::Get(Owner);
	const int32 Step = Standing ? Standing->GetAttentionStep() : 0;
	if (AttentionStep > 0 && Step == 0)
	{
		AttentionShown = Now + LostInterestSeconds;
	}
	if (Step > AttentionStep)
	{
		Sound(TEXT("attention"));
	}
	AttentionStep = Step;

	// the grade over some metres of road, not between two frames
	const double Way = FVector2D::Distance(FVector2D(Drive.Location), FVector2D(GradeAt)) / 100;
	// put somewhere else, or in the air: that is no road
	const double Rise = FMath::Abs(Drive.Location.Z - GradeAt.Z) / 100;
	// further in one picture than the speed allows, even if the picture took half a second
	const double Hop = FVector::Distance(Drive.Location, WasAt) / 100;
	WasAt = Drive.Location;
	if (Way > 200 || Rise > FMath::Max(3., Way * 0.6) || Hop > 4 + FMath::Abs(Drive.Kmh) / 3.6 * 0.5)
	{
		GradeAt = Drive.Location;
		Grade = 0;
	}
	else if (Way > 8)
	{
		const double Along = FVector2D::DotProduct(FVector2D(Drive.Location - GradeAt), FVector2D(FRotator(0, Drive.Yaw, 0).Vector()));
		const float Fresh = (Drive.Location.Z - GradeAt.Z) / 100 / Way * 100 * (Along < 0 ? -1 : 1);
		Grade = FMath::Lerp(Grade, Fresh, 0.5f);
		GradeAt = Drive.Location;
	}

	NearAge += Delta;
	if (NearAge < 0.25f || Screen != EHoamatScreen::None)
	{
		return;
	}
	NearAge = 0;
	const FMapPoint At = FHoamatMap::FromWorld(Drive.Location);
	Near = FHoamatMap::Get().Nearest(At);
	if (!Route)
	{
		return;
	}
	const FHoamatUiConfig& Config = FHoamatUiConfig::Get();
	if (FVector2D::Distance(At, Route->Goal) < Config.ArrivalMetres)
	{
		ForgetRoute();
		Owner->ShowMessage(T(TEXT("hud.arrived")), FText());
		return;
	}
	int32 Best = 0;
	double BestDistance = UE_BIG_NUMBER;
	for (int32 Index = 1; Index < Route->Points.Num(); ++Index)
	{
		const double Off = FVector2D::Distance(At, FMath::ClosestPointOnSegment2D(At, Route->Points[Index - 1], Route->Points[Index]));
		if (Off < BestDistance)
		{
			BestDistance = Off;
			Best = Index;
		}
	}
	if (BestDistance > Config.LostRouteMetres)
	{
		// keeps the old one when there is no road nearby
		if (TOptional<FHoamatRoute> Again = FHoamatMap::Get().FindRoute(At, Route->Goal))
		{
			Route = MoveTemp(Again);
		}
	}
	else if (Best > 1)
	{
		Route->Points.RemoveAt(0, Best - 1);
	}
}

void SHoamatUiRoot::ForgetRoute()
{
	Route.Reset();
	Plan.Reset();
	Map.Marker.Reset();
	MapPlace = NAME_None;
}

void SHoamatUiRoot::DrawHud(FHoamatPainter& P)
{
	const FString Kind = HudKind();
	const FHoamatDrive& Drive = Owner->GetDrive();
	if (Screen != EHoamatScreen::None || !Drive.bPlaying || Kind == TEXT("off"))
	{
		return;
	}
	const FMargin Edge = HudEdge();
	const FHoamatHudState& Hud = Owner->Hud;
	const bool bReduced = Kind == TEXT("reduced");
	const float Bottom = P.Size.Y - Edge.Bottom;

	// left: where am I, and how am I
	const float MapWidth = MinimapSize.X + 12;
	if (!bReduced)
	{
		FText First, Second;
		FHoamatMap::Get().RoadNames(Near.Distance < 60 ? Near.Road : INDEX_NONE, First, Second);
		if (First.IsEmpty())
		{
			First = Progress() ? FHoamatMap::Get().PlaceName(Progress()->NearestPlace(Drive.Location)) : FText();
		}
		const float Top = Bottom - NameHeight;
		P.Box(FVector2f(Edge.Left, Top), FVector2f(MapWidth, NameHeight), C().Plate);
		const bool bTwo = !Second.IsEmpty();
		P.Text(First, FVector2f(Edge.Left + 16, Top + (bTwo ? 8 : 22)), Font(Size::Medium), C().Text, 0, MapWidth - 32);
		if (bTwo)
		{
			P.Text(Second, FVector2f(Edge.Left + 16, Top + 38), Font(Size::Small), C().Soft, 0, MapWidth - 32);
		}
	}
	const bool bHurt = Hud.Health < 0.6f;
	if (ShowsMinimap() || Hud.Health < (bReduced ? 0.6f : 1.f))
	{
		const float Tall = HealthHeight + 6 + (ShowsMinimap() ? MinimapSize.Y : 6);
		const float Top = Bottom - (bReduced ? 0 : NameHeight + 8) - Tall;
		P.Box(FVector2f(Edge.Left, Top), FVector2f(MapWidth, Tall), C().Plate);
		const FVector2f At(Edge.Left + 10, Top + Tall - HealthHeight + 6);
		const FLinearColor Cross = Hud.Health < 0.3f ? Alarm() : C().Text;
		P.Box(At + FVector2f(6, 0), FVector2f(6, 18), Cross, false);
		P.Box(At + FVector2f(0, 6), FVector2f(18, 6), Cross, false);
		const float Long = MapWidth - 50;
		P.Box(At + FVector2f(30, 5), FVector2f(Long, 9), C().Muted.CopyWithNewOpacity(0.4f));
		P.Box(At + FVector2f(30, 5), FVector2f(Long * FMath::Clamp(Hud.Health, 0.02f, 1.f), 9), Hud.Health < 0.3f ? Alarm() : bHurt ? C().Gold : C().Good);
	}
	DrawCluster(P, FVector2f(P.Size.X - Edge.Right, Bottom), bReduced);

	// top: the police
	if (AttentionStep > 0 || Now < AttentionShown)
	{
		const UHoamatStandingSubsystem* Standing = UHoamatStandingSubsystem::Get(Owner);
		const bool bHidden = Standing && Standing->GetState().HiddenFor > FHoamatUiConfig::Get().HiddenAfterSeconds;
		const FVector2f At(P.Size.X / 2 - 180, Edge.Top - 4);
		HoamatPictures::Fires(P, At, FVector2f(360, 92), AttentionStep, bHidden);
		P.Box(At + FVector2f(0, 91), FVector2f(360, 42), C().Plate, false);
		P.Text(T(AttentionStep > 0 && bHidden ? FString(TEXT("hud.hidden")) : FString::Printf(TEXT("attention.%d"), AttentionStep)), At + FVector2f(180, 97),
			Font(Size::Medium), C().Text, 0.5f, 336);
	}
	if (Now < MoneyShown && Hud.Money >= 0)
	{
		const FSlateFontInfo Big = Digits(Size::Menu);
		const FText Total = Money(Hud.Money);
		const FText Change = FText::Format(INVTEXT("{0}{1}"), MoneyChange < 0 ? INVTEXT("−") : INVTEXT("+"), Money(FMath::Abs(MoneyChange)));
		const float A = P.Measure(Total, Big).X;
		const float B = P.Measure(Change, Big).X;
		const FVector2f At(P.Size.X - Edge.Right - A - B - 58, Edge.Top);
		P.Box(At, FVector2f(A + B + 58, 56), C().Plate);
		P.Text(Total, At + FVector2f(20, 9), Big, C().Text);
		P.Text(Change, At + FVector2f(38 + A, 9), Big, MoneyChange < 0 ? C().Bad : C().Good);
	}
}

void SHoamatUiRoot::DrawCluster(FHoamatPainter& P, FVector2f Corner, bool bReduced)
{
	const FHoamatDrive& Drive = Owner->GetDrive();
	const FHoamatHudState& Hud = Owner->Hud;
	const auto Standing = [&P](const FText& What, float X, float Base, const FSlateFontInfo& Letters, const FLinearColor& Colour, float Align, float Room = 0)
	{
		return P.Text(What, FVector2f(X, Base - P.Measure(What, Letters).Y * BaseLine), Letters, Colour, Align, Room);
	};
	if (!Drive.Vehicle)
	{
		// on foot: money and what is in the hands
		if (Hud.Money < 0 && Hud.Item.IsNone())
		{
			return;
		}
		const FVector2f Extent(400, 112);
		const FVector2f At = Corner - Extent;
		P.Box(At, Extent, C().Plate);
		if (Hud.Money >= 0)
		{
			P.Text(T(TEXT("hud.money")), At + FVector2f(24, 16), Font(Size::Small), C().Muted);
			P.Text(Money(Hud.Money), At + FVector2f(24, 46), Digits(26), C().Text, 0, 170);
		}
		const FText Name = T(TEXT("item.") + (Hud.Item.IsNone() ? FString(TEXT("none")) : Hud.Item.ToString()));
		const bool bMany = !Hud.Item.IsNone() && Hud.ItemCount > 1;
		P.Text(Name, FVector2f(Corner.X - 24, At.Y + (bMany ? 14 : 40)), Font(Size::Body, "Bold"), C().Text, 1, 180);
		if (bMany)
		{
			P.Text(FText::AsNumber(Hud.ItemCount), FVector2f(Corner.X - 24, At.Y + 46), Digits(32), C().Text, 1);
		}
		return;
	}

	const UHoamatVehicleData& Vehicle = *Drive.Vehicle;
	const bool bTractor = FHoamatUiConfig::Get().KindOf(Vehicle.GetFName()) == TEXT("tractor");
	const float Tall = bReduced ? 132 : 254;
	const FVector2f At = Corner - FVector2f(ClusterWidth, Tall);
	const float Left = At.X + 22;
	const float Right = Corner.X - 22;
	P.Box(At, FVector2f(ClusterWidth, Tall), C().Plate);
	if (!bReduced)
	{
		HoamatPictures::Engine(P, FVector2f(Left, At.Y + 14), FVector2f(ClusterWidth - 44, 58), Vehicle, Drive.Rpm, false);
	}
	const float Line = At.Y + (bReduced ? 104 : 178);
	const float Unit = Standing(T(IsImperial() ? TEXT("hud.mph") : TEXT("hud.kmh")), Right, Line, Font(Size::Medium), C().Muted, 1).X;
	const double Value = SpeedValue(FMath::Abs(Drive.Kmh));
	// a tractor is slow enough for one more digit
	Standing(bTractor ? Number(Value, 1) : Number(FMath::RoundToDouble(Value)), Right - Unit - 10, Line, Digits(84), C().Text, 1);
	if (Vehicle.GearRatios.Num() > 1)
	{
		Standing(Drive.Gear < 0 ? T(TEXT("hud.reverse")) : Drive.Gear == 0 ? T(TEXT("hud.neutral")) : FText::AsNumber(Drive.Gear), Left, Line, Digits(46), C().Text, 0);
	}
	if (Drive.bHandbrake && bReduced)
	{
		P.Text(T(TEXT("hud.handbrake")), FVector2f(Left, At.Y + 8), Font(Size::Small), C().Gold, 0, 160);
	}
	if (!bReduced)
	{
		P.Box(FVector2f(Left, At.Y + 206), FVector2f(ClusterWidth - 44, 1), C().Muted.CopyWithNewOpacity(0.3f), false);
		const float Row = At.Y + 214;
		const FSlateFontInfo Small = Font(Size::Medium);
		const int32 Steep = FMath::RoundToInt32(Grade);
		P.Text(Height(Drive.Location.Z / 100), FVector2f(Left, Row), Small, C().Text);
		const FLinearColor Colour = FMath::Abs(Steep) >= FHoamatUiConfig::Get().SteepPercent ? C().Gold : C().Text;
		const float Wide = P.Text(T(TEXT("hud.grade"), FText::AsNumber(FMath::Abs(Steep))), FVector2f(Left + 178, Row), Small, Colour, 0.5f).X;
		if (Steep != 0)
		{
			// a small slope instead of an arrow, which the font does not have
			const FVector2f Foot(Left + 178 - Wide / 2 - 28, Row + 21);
			const float Rise = Steep > 0 ? 1 : 0;
			P.Lines({ Foot - FVector2f(0, 12 * (1 - Rise)), Foot + FVector2f(18, -12 * Rise) }, Colour, 3);
			P.Lines({ Foot, Foot + FVector2f(18, 0) }, Colour.CopyWithNewOpacity(0.5f), 2);
		}
		const FText Last = Drive.bHandbrake ? T(TEXT("hud.handbrake")) : bTractor && Vehicle.SpeedLimitKmh > 0 ? T(TEXT("hud.limit"), Number(FMath::RoundToDouble(SpeedValue(Vehicle.SpeedLimitKmh))))
			: Distance(Progress() ? Progress()->GetOdometer(NAME_None) : 0);
		P.Text(Last, FVector2f(Right, Row), Small, Drive.bHandbrake ? C().Gold : C().Soft, 1, 140);
	}

	const float From = FHoamatUiConfig::Get().DamageShownFrom;
	if (FMath::Max(FMath::Max3(Hud.DamageFront, Hud.DamageRear, Hud.DamageLeft), FMath::Max(Hud.DamageRight, Hud.DamageEngine)) >= From)
	{
		const FVector2f Plate(At.X - 98, Corner.Y - 132);
		P.Box(Plate, FVector2f(90, 132), C().Plate);
		HoamatPictures::Damage(P, Plate + FVector2f(16, 14), FVector2f(58, 104), { Hud.DamageFront, Hud.DamageRear, Hud.DamageLeft, Hud.DamageRight, Hud.DamageEngine });
	}
	if (Hud.bBurning || Hud.DamageEngine >= 0.55f)
	{
		const FVector2f Warn(At.X, At.Y - 60);
		P.Box(Warn, FVector2f(ClusterWidth, 52), C().Plate);
		P.Box(Warn, FVector2f(6, 52), Hud.bBurning ? Alarm() : C().Gold, false);
		P.Text(T(Hud.bBurning ? TEXT("hud.burning") : TEXT("hud.engine_failing")), Warn + FVector2f(24, 11), Font(Size::Body, "Bold"), C().Text, 0, ClusterWidth - 44);
	}
}
