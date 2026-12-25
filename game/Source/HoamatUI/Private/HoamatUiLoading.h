#pragma once

#include "CoreMinimal.h"
#include "HoamatSaveTypes.h"
#include <atomic>

class SWidget;

/**
 * What the loading screen shows. While a map opens, the game stands still and the movie player of the engine draws the
 * same screen from its own thread. So everything is prepared here, and the picture uses no object of the game.
 */
struct FHoamatLoading
{
	static constexpr int32 Steps = 4;

	FText First;
	FText Second;
	FText Tip;
	FText StepNames[Steps + 1];
	bool bStill = false;
	double Started = 0;

	/** Step in work, from 1. 0 is before the first one. */
	std::atomic<int32> Step = 0;
	std::atomic<double> StepSince = 0;
	/** Pictures drawn while the game stood still */
	mutable std::atomic<int32> DrawnAlone = 0;

	FHoamatLoading();
	void SetPhase(EHoamatLoadPhase Phase);
	/** Part of the line that is finished. It only counts steps that are done. */
	float Done() const;
};

namespace HoamatUi
{
	TSharedRef<SWidget> LoadingView(const TSharedRef<const FHoamatLoading>& Loading);
}
