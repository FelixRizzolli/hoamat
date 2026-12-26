#include "HoamatFadeTest.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HoamatTogetherSubsystem.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TogetherFade.h"
#include "TogetherLink.h"
#include "UnrealClient.h"
#if WITH_HOAMAT_PLAYER
#include "HoamatHealth.h"
#include "HoamatPerson.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatSaveSubsystem.h"
#endif
#if WITH_HOAMAT_UI
#include "HoamatUiSubsystem.h"
#endif

bool UHoamatFadeTest::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Unused;
	return !UE_BUILD_SHIPPING && FParse::Value(FCommandLine::Get(), TEXT("HoamatFadeTest="), Unused);
}

TStatId UHoamatFadeTest::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatFadeTest, STATGROUP_Tickables);
}

void UHoamatFadeTest::Check(bool bOk, const FString& What)
{
	Failed += bOk ? 0 : 1;
	Report.Add((bOk ? TEXT("PASS ") : TEXT("FAIL ")) + What);
	UE_LOG(LogHoamatTogether, Display, TEXT("FADE %s"), *Report.Last());
}

void UHoamatFadeTest::Do(TFunction<void()> Work)
{
	Steps.Add({ FString(), [Work] { Work(); return true; }, 0 });
}

void UHoamatFadeTest::Until(const FString& Name, float Timeout, TFunction<bool()> Condition)
{
	Steps.Add({ Name, MoveTemp(Condition), Timeout });
}

void UHoamatFadeTest::Wait(float Seconds)
{
	Steps.Add({ TEXT("waiting"), [this, Seconds] { return FPlatformTime::Seconds() - Since >= Seconds; }, Seconds + 60 });
}

void UHoamatFadeTest::Finish()
{
	Steps.Reset();
	if (const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this))
	{
		Check(Hub->Rescues == 0, FString::Printf(TEXT("the player fell through the ground %d times"), Hub->Rescues));
	}
	Report.Add(FString::Printf(TEXT("%d checks failed"), Failed));
	FFileHelper::SaveStringArrayToFile(Report, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8);
	FPlatformMisc::RequestExitWithStatus(false, Failed ? 1 : 0);
}

void UHoamatFadeTest::Tick(float DeltaSeconds)
{
	const FStep Step = Steps[Next];
	if (!Step.Do())
	{
		if (FPlatformTime::Seconds() - Since > Step.Timeout)
		{
			Check(false, FString::Printf(TEXT("%s: not in %.0f s"), *Step.Name, Step.Timeout));
			Finish();
		}
		return;
	}
	++Next;
	Since = FPlatformTime::Seconds();
	if (Next >= Steps.Num())
	{
		Finish();
	}
}

void UHoamatFadeTest::Key(FName Name, bool bDown) const
{
	if (APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController())
	{
		Player->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(Name), bDown ? IE_Pressed : IE_Released, bDown ? 1 : 0, 1));
	}
}

void UHoamatFadeTest::Shoot(const FString& Name) const
{
	if (FApp::CanEverRender())
	{
		FScreenshotRequest::RequestScreenshot(FPaths::GetPath(ReportFile) / Name + TEXT(".png"), true, false);
	}
}

APawn* UHoamatFadeTest::Pawn() const
{
	const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
	return Player ? Player->GetPawn() : nullptr;
}

void UHoamatFadeTest::CheckStands(const FString& Where, const FVector2D& Place)
{
	const UHoamatTogetherSubsystem* Hub = UHoamatTogetherSubsystem::Get(this);
	const FVector At = Pawn()->GetActorLocation();
	const double Feet = At.Z - Pawn()->GetSimpleCollisionHalfHeight();
	FVector Ground = FVector::ZeroVector;
	const bool bGround = Hub->FindGround(FVector2D(At), Ground, Pawn(), nullptr, Feet + 100);
	const double Off = FVector2D::Distance(FVector2D(At), Place) / 100;
	Check(bGround && Off < 1.5 && FMath::Abs(Feet - Ground.Z) < 30, FString::Printf(TEXT("%s: he stands %.1f m from the place and %.2f m above the ground"), *Where, Off, (Feet - Ground.Z) / 100));
}

void UHoamatFadeTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatFadeTest="), ReportFile);
	Since = FPlatformTime::Seconds();
#if WITH_HOAMAT_PLAYER && WITH_HOAMAT_SAVE && WITH_HOAMAT_UI
	Collection.InitializeDependency<UHoamatSaveSubsystem>();
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::GetPath(ReportFile) / TEXT("saves"));
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->UseForTest(Folder, FHoamatSaveFormat());

	const auto Hub = [this]() -> UHoamatTogetherSubsystem& { return *UHoamatTogetherSubsystem::Get(this); };
	const auto Ui = [this]() -> UHoamatUiSubsystem& { return *UHoamatUiSubsystem::Get(this); };
	Until(TEXT("the player has a body"), 180, [this] { return Pawn() && UHoamatTogetherSubsystem::Get(this) && UHoamatTogetherSubsystem::Get(this)->Describe().Num() > 0; });
	Wait(5);
	Do([this] { Key(TEXT("F"), true); });
	Wait(0.2f);
	Do([this] { Key(TEXT("F"), false); });
	Until(TEXT("the player is on foot"), 20, [this] { return Cast<AHoamatPerson>(Pawn()) != nullptr; });
	Wait(2);

	// a jump in time and place
	Do([this, Hub, Ui]
	{
		From = Pawn()->GetActorLocation();
		To = FVector2D(-361230, 1903170);	// the church square of Montan
		Before = Hub().Now();
		Health = Pawn()->FindComponentByClass<UHoamatHealth>()->Get();
		bJumped = false;
		Hub().Fade().Begin([this, Hub, Ui]
		{
			bJumped = true;
			bWasBlack = Ui().IsFullyBlack();
			Hub().JumpTo(To);
			Hub().SkipMinutes(180);
		}, UHoamatUiSubsystem::TimeLine(180, Before + FTimespan::FromHours(3)));
		Check(!bJumped && (Hub().Now() - Before).GetTotalMinutes() < 5, TEXT("nothing happens before it is black"));
		Key(TEXT("W"), true);
	});
	Until(TEXT("it gets black"), 10, [Hub] { return Hub().Fade().IsBlack(); });
	Do([this, Hub]
	{
		Check(bJumped && bWasBlack, TEXT("the jump is made when it is fully black"));
		Check(FMath::Abs((Hub().Now() - Before).GetTotalMinutes() - 180) < 10, FString::Printf(TEXT("the clock went on by %.0f minutes"), (Hub().Now() - Before).GetTotalMinutes()));
		UGameplayStatics::ApplyDamage(Pawn(), 50, nullptr, nullptr, nullptr);
	});
	Wait(0.6f);
	Do([this] { Shoot(TEXT("black_time")); });
	Until(TEXT("the picture comes back"), 40, [Hub] { return !Hub().Fade().IsActive(); });
	Do([this, Hub]
	{
		Check(Hub().Fade().LastBlack() >= 1.3f, FString::Printf(TEXT("it was black for %.1f s"), Hub().Fade().LastBlack()));
		Check(Hub().Fade().LastBlack() < 15, TEXT("and not too long"));
		const UHoamatHealth* His = Pawn()->FindComponentByClass<UHoamatHealth>();
		Check(His->Get() >= Health && !His->bProtected, FString::Printf(TEXT("he was not hurt, %.0f before and %.0f now, and he is no longer protected"), Health, His->Get()));
		CheckStands(TEXT("after the jump"), To);
		Shoot(TEXT("after_time"));
		Key(TEXT("W"), false);
	});
	Wait(0.5f);
	Do([this] { From = Pawn()->GetActorLocation(); Key(TEXT("W"), true); });
	Wait(2);
	Do([this]
	{
		Key(TEXT("W"), false);
		Check(FVector::Dist2D(From, Pawn()->GetActorLocation()) > 100, FString::Printf(TEXT("then his keys work again, he walks %.1f m"), FVector::Dist2D(From, Pawn()->GetActorLocation()) / 100));
	});
	Wait(2);

	// two at once: the second joins the first
	Do([this, Hub]
	{
		Before = Hub().Now();
		Hub().Fade().Begin([Hub] { Hub().SkipMinutes(60); });
		Hub().Fade().Begin([Hub] { Hub().SkipMinutes(60); });
	});
	Until(TEXT("two jumps in one black"), 40, [Hub] { return !Hub().Fade().IsActive(); });
	Do([this, Hub] { Check(FMath::Abs((Hub().Now() - Before).GetTotalMinutes() - 120) < 10, FString::Printf(TEXT("two jumps of an hour: %.0f minutes"), (Hub().Now() - Before).GetTotalMinutes())); });

	// a saved game
	Do([this]
	{
		From = Pawn()->GetActorLocation();
		Slot = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->SaveNew(TEXT("fade"));
		GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->Flush();
	});
	Wait(2);
	Do([this]
	{
		UHoamatSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>();
		Save->LoadSlot(Slot);
		Check(Save->IsLoading(), TEXT("the saved game is loading"));
	});
	Until(TEXT("the saved game is there"), 120, [this]
	{
		return !GetGameInstance()->GetSubsystem<UHoamatSaveSubsystem>()->IsLoading() && Pawn();
	});
	Do([this, Hub, Ui]
	{
		Check(Hub().Fade().IsActive() && Ui().IsFullyBlack(), TEXT("after loading it is black at once"));
		Shoot(TEXT("black_load"));
	});
	Until(TEXT("the picture comes back after loading"), 40, [Hub] { return !Hub().Fade().IsActive(); });
	Do([this, Hub]
	{
		Check(Hub().Fade().LastBlack() < 15, FString::Printf(TEXT("after loading it was black for %.1f s"), Hub().Fade().LastBlack()));
		CheckStands(TEXT("after loading"), FVector2D(From));
		Shoot(TEXT("after_load"));
	});
	Wait(3);
	Do([this] { CheckStands(TEXT("3 s later"), FVector2D(From)); });
#else
	Do([this] { Check(false, TEXT("HoamatPlayer, HoamatSave or HoamatUI is missing")); });
#endif
}
