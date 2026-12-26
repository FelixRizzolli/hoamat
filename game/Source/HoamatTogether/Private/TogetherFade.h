#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UHoamatTogetherSubsystem;
class UInputComponent;

/**
 * Hides what must not be seen: a jump in time, or the player being put somewhere else. The picture goes black, then the
 * jump is made, and it comes back when the light and the ground at the new place are ready. While it is black the player
 * can do nothing and nothing can happen to him.
 */
class FTogetherFade
{
public:
	explicit FTogetherFade(UHoamatTogetherSubsystem& InHub) : Hub(InHub) {}
	~FTogetherFade();

	/**
	 * Does Jump when the picture is black. A second call before that joins the first. Line stands on the black, the last
	 * one that is not empty counts. Without a player, with -HoamatNoFade and without a picture (-nullrhi), Jump is done at once.
	 */
	void Begin(TFunction<void()> Jump, const FText& Line = FText::GetEmpty());
	/** For a saved game that has just been loaded: black from now on */
	void BeginBlack(const FText& Line = FText::GetEmpty());
	/** More that has to be true before the picture comes back */
	void WaitFor(TFunction<bool()> Ready) { Conditions.Add(MoveTemp(Ready)); }

	void Tick(float RealSeconds);
	bool IsActive() const { return Phase != EPhase::None; }
	bool IsBlack() const { return Phase == EPhase::Black; }
	/** Real seconds for which it was black the last time, for the tests */
	float LastBlack() const { return BlackTime; }

private:
	enum class EPhase : uint8 { None, Out, Black, In };

	UHoamatTogetherSubsystem& Hub;
	EPhase Phase = EPhase::None;
	float Time = 0;
	float BlackTime = 0;
	TArray<TFunction<void()>> Jumps;
	TArray<TFunction<bool()>> Conditions;
	FText Line;
	/** Takes all keys as long as it lies on top */
	TStrongObjectPtr<UInputComponent> Lid;
	/** Who could be hurt before */
	TWeakObjectPtr<AActor> Safe;

	void Go(EPhase To);
	void Protect(bool bOn);
	/** The player can have another body after the jump */
	void ProtectBody(AActor* Body);
	bool IsReady() const;
};
