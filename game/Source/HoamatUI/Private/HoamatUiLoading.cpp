#include "HoamatUiLoading.h"

#include "HoamatUiPaint.h"
#include "HoamatUiPictures.h"
#include "HoamatUiText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr float StepSeconds = 0.4f;
	/** The light runs along the whole line in this time */
	constexpr double LightSeconds = 2.6;
}

FHoamatLoading::FHoamatLoading()
{
	Started = FPlatformTime::Seconds();
	StepSince = Started;
	for (int32 Index = 0; Index <= Steps; ++Index)
	{
		const FString Key = TEXT("load.loading_phase.") + StaticEnum<EHoamatLoadPhase>()->GetNameStringByValue(Index);
		StepNames[Index] = HoamatUi::T(HoamatUi::HasText(Key) ? Key : TEXT("loading.title"));
	}
}

void FHoamatLoading::SetPhase(EHoamatLoadPhase Phase)
{
	const int32 To = FMath::Clamp(int32(Phase), 0, Steps);
	if (To != Step)
	{
		StepSince = FPlatformTime::Seconds();
		Step = To;
	}
}

float FHoamatLoading::Done() const
{
	const float Eased = bStill ? 1 : FMath::SmoothStep(0.f, 1.f, float(FPlatformTime::Seconds() - StepSince) / StepSeconds);
	return FMath::Max(0.f, Step - 2 + Eased) / Steps;
}

TSharedRef<SWidget> HoamatUi::LoadingView(const TSharedRef<const FHoamatLoading>& Loading)
{
	const auto Words = [](const FText& Text, int32 Points, const FLinearColor& Colour, const char* Weight = "Regular")
	{
		return SNew(STextBlock).Text(Text).Font(Font(Points, Weight)).ColorAndOpacity(Colour);
	};
	return SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SHoamatPaint).OnDraw_Lambda([](FHoamatPainter& P)
		{
			HoamatPictures::Sky(P, 1, false, 0, 0);
			P.Box(FVector2f(0), P.Size, Hex(TEXT("0E0D0C"), 0.84f), false);
		})]
		+ SOverlay::Slot().VAlign(VAlign_Center).Padding(160, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(Font(Size::Body)).ColorAndOpacity(Colours().Muted).Text_Lambda([Loading] { return Loading->StepNames[Loading->Step]; })
			]
			+ SVerticalBox::Slot().AutoHeight()[Words(Loading->First, 54, Colours().Text, "Light")]
			+ SVerticalBox::Slot().AutoHeight()[Words(Loading->Second, Size::Body, Colours().Muted)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 46, 0, 40)
			[
				SNew(SHoamatPaint).Live(true).Size(FVector2D(100, 190)).OnDraw_Lambda([Loading](FHoamatPainter& P)
				{
					Loading->DrawnAlone += IsInGameThread() ? 0 : 1;
					HoamatPictures::Ridge(P, Loading->Done(), 2.5f);
					if (!Loading->bStill)
					{
						// nobody knows how long a map takes, so the light only says that the game is at work
						HoamatPictures::RidgeLight(P, float(FMath::Fmod((FPlatformTime::Seconds() - Loading->Started) / LightSeconds, 1.0)), 3.9f);
					}
				})
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[SNew(SBox).WidthOverride(1000)
			[
				SNew(STextBlock).Text(Loading->Tip).Font(Font(Size::Body)).ColorAndOpacity(Colours().Text).AutoWrapText(true)
			]]
		];
}
