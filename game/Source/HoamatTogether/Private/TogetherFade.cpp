#include "TogetherFade.h"

#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TogetherLink.h"

#if WITH_HOAMAT_PLAYER
#include "HoamatHealth.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatSaveSubsystem.h"
#endif
#if WITH_HOAMAT_UI
#include "HoamatUiSubsystem.h"
#endif

namespace
{
	/** The sky renews its light half a second after a jump once more, with a cut; then it needs a moment without grain */
	constexpr float LightSeconds = 1.4f;
	/** One long frame while the map comes counts only so much of that */
	constexpr float LongestFrame = 0.1f;
	/** So long it waits to be black. A window that is minimised is not drawn. */
	constexpr float LongestOut = 3;
	/** Then the picture comes back in any case */
	constexpr float LongestBlack = 30;
	/** Above everything that listens to keys in the game */
	constexpr int32 LidPriority = 1000;

#if WITH_HOAMAT_UI
	UHoamatUiSubsystem* Screens(const UHoamatTogetherSubsystem& Hub) { return UHoamatUiSubsystem::Get(&Hub); }
#endif

	/** The picture belongs to HoamatUI and gets black only while it is drawn. Without it everything happens at once. */
	bool CanFade(const UHoamatTogetherSubsystem& Hub)
	{
#if WITH_HOAMAT_UI
		return FApp::CanEverRender() && Screens(Hub) && Hub.GetWorld()->GetFirstPlayerController() && !FParse::Param(FCommandLine::Get(), TEXT("HoamatNoFade"));
#else
		return false;
#endif
	}
}

FTogetherFade::~FTogetherFade()
{
	if (IsActive())
	{
		Protect(false);
	}
}

void FTogetherFade::Begin(TFunction<void()> Jump, const FText& NewLine)
{
	if (!CanFade(Hub))
	{
		Jump();
		return;
	}
	Line = NewLine.IsEmpty() ? Line : NewLine;
	if (Phase == EPhase::Black)
	{
		Jump();
		Time = 0;	// the light begins anew
		return;
	}
	Jumps.Add(MoveTemp(Jump));
	if (Phase != EPhase::Out)
	{
		Go(EPhase::Out);
	}
}

void FTogetherFade::BeginBlack(const FText& NewLine)
{
	if (CanFade(Hub))
	{
		Line = NewLine;
		Go(EPhase::Black);
	}
}

void FTogetherFade::Go(EPhase To)
{
	const bool bWasActive = IsActive();
	Phase = To;
	Time = 0;
#if WITH_HOAMAT_UI
	UHoamatUiSubsystem* Ui = Screens(Hub);
	switch (To)
	{
	case EPhase::Out:
		Protect(true);
		Ui->ShowBlack(Line);
		break;
	case EPhase::Black:
		if (!bWasActive)
		{
			// after loading: the first picture is black already
			Protect(true);
			Ui->ShowBlack(Line, true);
		}
		BlackTime = 0;
		break;
	case EPhase::In:
		Ui->HideBlack();
		Line = FText::GetEmpty();
		Conditions.Reset();
		break;
	case EPhase::None:
		Protect(false);
		break;
	}
#endif
}

void FTogetherFade::Protect(bool bOn)
{
	APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
	if (Player && bOn && !Lid)
	{
		Lid.Reset(NewObject<UInputComponent>(Player));
		Lid->bBlockInput = true;
		Lid->Priority = LidPriority;
		Player->FlushPressedKeys();
		Player->PushInputComponent(Lid.Get());
	}
	else if (!bOn && Lid)
	{
		if (Player)
		{
			Player->PopInputComponent(Lid.Get());
		}
		Lid.Reset();
	}
#if WITH_HOAMAT_SAVE
	// half of a jump must not be saved
	if (UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(&Hub))
	{
		Save->BlockAutoSave(TEXT("Fade"), bOn);
	}
#endif
	APawn* Pawn = Hub.PlayerPawn();
	ProtectBody(bOn ? Pawn : nullptr);
	if (!bOn)
	{
		return;
	}
	if (AHoamatVehicle* Car = Cast<AHoamatVehicle>(Pawn))
	{
		Car->SetThrottle(0);
		Car->SetSteering(0);
	}
}

void FTogetherFade::ProtectBody(AActor* Body)
{
	const auto Set = [](AActor* Whom, bool bSafe)
	{
		Whom->SetCanBeDamaged(!bSafe);
#if WITH_HOAMAT_PLAYER
		if (UHoamatHealth* Health = Whom->FindComponentByClass<UHoamatHealth>())
		{
			Health->bProtected = bSafe;
		}
#endif
	};
	if (Safe == Body)
	{
		return;
	}
	if (Safe.IsValid())
	{
		Set(Safe.Get(), false);
	}
	Safe = nullptr;
	// who is safe already stays so afterwards
	if (Body && Body->CanBeDamaged())
	{
		Set(Body, true);
		Safe = Body;
	}
}

bool FTogetherFade::IsReady() const
{
	if (Time < LightSeconds || Hub.IsJumping() || !Hub.IsGroundLoaded(Hub.PlayerPlace() * 100))
	{
		return false;
	}
	for (const TFunction<bool()>& One : Conditions)
	{
		if (!One())
		{
			return false;
		}
	}
	return true;
}

void FTogetherFade::Tick(float RealSeconds)
{
	if (!IsActive())
	{
		return;
	}
	Time += FMath::Min(RealSeconds, LongestFrame);
	ProtectBody(Hub.PlayerPawn());
#if WITH_HOAMAT_UI
	const UHoamatUiSubsystem* Ui = Screens(Hub);
	if (!Ui)
	{
		Go(EPhase::None);
	}
	else if (Phase == EPhase::Out && (Ui->IsFullyBlack() || Time > LongestOut))
	{
		Go(EPhase::Black);
		for (const TFunction<void()>& Jump : TArray<TFunction<void()>>(MoveTemp(Jumps)))
		{
			Jump();
		}
		Jumps.Reset();
	}
	else if (Phase == EPhase::Black)
	{
		BlackTime += RealSeconds;
		const bool bTooLong = BlackTime > LongestBlack;
		if (bTooLong)
		{
			UE_LOG(LogHoamatTogether, Warning, TEXT("The picture was black for %.0f s, the place is still not ready"), BlackTime);
		}
		if (bTooLong || IsReady())
		{
			Go(EPhase::In);
		}
	}
	else if (Phase == EPhase::In && !Ui->IsBlackShown())
	{
		Go(EPhase::None);
	}
#endif
}
