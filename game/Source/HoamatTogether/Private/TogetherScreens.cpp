#include "TogetherLink.h"

#if WITH_HOAMAT_UI

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatUiSubsystem.h"
#include "HoamatVehicle.h"
#if WITH_HOAMAT_DRIVING
#include "HoamatVehicleTypes.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatHealth.h"
#include "HoamatInteractor.h"
#include "HoamatPerson.h"
#include "HoamatPlayerControls.h"
#endif
#if WITH_HOAMAT_SOUND
#include "HoamatRadioSubsystem.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif

namespace
{
	/** Pushed in this far a side counts as gone, cm */
	constexpr float FullDent = 40;

	/** Feeds the display: health, money, damage, prompts, subtitles, news */
	class FScreensLink final : public FTogetherLink
	{
	public:
		FScreensLink(UHoamatTogetherSubsystem& InHub, UHoamatUiSubsystem& InUi) : FTogetherLink(InHub), Ui(&InUi)
		{
			// what is left from the world before
			InUi.Hud = FHoamatHudState();
#if WITH_HOAMAT_PLAYER
			UHoamatPlayerControls::bDrawPrompts = false;
#endif
#if WITH_HOAMAT_SOUND
			if (UHoamatRadioSubsystem* Radio = Hub.GetWorld()->GetSubsystem<UHoamatRadioSubsystem>())
			{
				struct FArgs { FText Speaker; FText Text; float Seconds; };
				Hub.Listen<FArgs>(Radio->OnSubtitle, [this](const FArgs& In) { Say(In.Speaker, In.Text, In.Seconds); });
			}
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub))
			{
				struct FNews { FName Task; FName Event; FText Text; int32 Cents; };
				Hub.Listen<FNews>(Tasks->OnTask, [this](const FNews& In)
				{
					const UHoamatTasksSubsystem* From = UHoamatTasksSubsystem::Get(&Hub);
					if (Ui.IsValid() && !In.Text.IsEmpty())
					{
						Ui->ShowMessage(From ? TitleOf(*From, In.Task) : FText::GetEmpty(), In.Text);
					}
				});
				struct FScene { FName Scene; FText Text; float Seconds; int32 Cents; };
				Hub.Listen<FScene>(Tasks->OnScene, [this](const FScene& In) { Say(FText::GetEmpty(), In.Text, In.Seconds); });
			}
#endif
		}

#if WITH_HOAMAT_PLAYER
		virtual ~FScreensLink() override
		{
			if (Ui.IsValid() && !Shown.IsEmpty())
			{
				Ui->SetPrompt(TEXT("interact"), FText::GetEmpty());
			}
			UHoamatPlayerControls::bDrawPrompts = true;
			if (Heard.IsValid())
			{
				Heard->OnMessage.Remove(Hearing);
			}
		}
#endif

#if WITH_HOAMAT_PLAYER
		/** Passes on what the player should read, for example why he cannot get in */
		void Hear(UHoamatPlayerControls* Controls)
		{
			if (Heard == Controls)
			{
				return;
			}
			if (Heard.IsValid())
			{
				Heard->OnMessage.Remove(Hearing);
			}
			Heard = Controls;
			if (Controls)
			{
				Hearing = Controls->OnMessage.AddWeakLambda(Ui.Get(), [To = Ui](const FText& Text) { To->ShowMessage(Text, FText::GetEmpty()); });
			}
		}
#endif

		virtual void Tick(float DeltaTime) override
		{
			if (!Ui.IsValid())
			{
				return;
			}
			const APawn* Pawn = Hub.PlayerPawn();
			FHoamatHudState& Hud = Ui->Hud;
#if WITH_HOAMAT_PLAYER
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			UHoamatPlayerControls* Controls = Player ? Player->FindComponentByClass<UHoamatPlayerControls>() : nullptr;
			Hear(Controls);
			const AHoamatPerson* Person = Controls ? Controls->GetPerson() : nullptr;
			if (Person && Person->GetHealth())
			{
				Hud.Health = Person->GetHealth()->Get() / 100;
			}

			// the display has room for one prompt, so everything possible stands in one line
			TArray<FString> Can;
			if (Person && Person == Pawn)
			{
				for (const FHoamatPrompt& Prompt : Person->GetInteractor()->GetPrompts())
				{
					// TODO: controls.json has no keys for walking yet, so the key is in the text
					const FString Key = Controls->GetKey(Prompt.Action, false).GetDisplayName(false).ToString();
					FString Text = FString::Printf(TEXT("%s: %s %s"), *Key, *Prompt.Verb.ToString(), *Prompt.Subject.ToString()).TrimEnd();
					if (Prompt.Held > 0)
					{
						Text += FString::Printf(TEXT(" %d %%"), FMath::RoundToInt32(Prompt.Held * 10) * 10);
					}
					Can.Add(Text);
				}
			}
			const FString Now = FString::Join(Can, TEXT("     "));
			if (Now != Shown)
			{
				Shown = Now;
				Ui->SetPrompt(TEXT("interact"), FText::FromString(Now));
			}
#endif
#if WITH_HOAMAT_TASKS
			if (const UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady())
			{
				Hud.Money = Tasks->GetMoney() / 100.;
			}
#endif
#if WITH_HOAMAT_DRIVING
			const AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Pawn);
			Hud.DamageFront = Hud.DamageRear = Hud.DamageLeft = Hud.DamageRight = Hud.DamageEngine = 0;
			Hud.bBurning = false;
			if (Vehicle)
			{
				const FHoamatVehicleDamage& Damage = Vehicle->GetDamage();
				Hud.DamageEngine = 1 - Damage.Engine;
				Hud.bBurning = Damage.Fire > 0;
				for (const auto& Dent : Damage.Dents)
				{
					// the side is where the push comes from
					const bool bLong = FMath::Abs(Dent.Push.X) >= FMath::Abs(Dent.Push.Y);
					float& Side = bLong ? (Dent.Push.X < 0 ? Hud.DamageFront : Hud.DamageRear) : (Dent.Push.Y < 0 ? Hud.DamageRight : Hud.DamageLeft);
					Side = FMath::Min(1.f, Side + float(Dent.Push.Size()) / FullDent);
				}
			}
#endif
		}

		virtual FString Describe() const override
		{
			return Ui.IsValid() ? FString::Printf(TEXT("screens: health %.2f, %.2f euros"), Ui->Hud.Health, Ui->Hud.Money) : FString(TEXT("screens: gone"));
		}

	private:
		TWeakObjectPtr<UHoamatUiSubsystem> Ui;
#if WITH_HOAMAT_PLAYER
		TWeakObjectPtr<UHoamatPlayerControls> Heard;
		FDelegateHandle Hearing;
#endif
		FString Shown;

		void Say(const FText& Speaker, const FText& Text, float Seconds)
		{
			if (Ui.IsValid() && !Text.IsEmpty())
			{
				Ui->ShowSubtitle(Speaker, Text, Seconds);
			}
		}

#if WITH_HOAMAT_TASKS
		static FText TitleOf(const UHoamatTasksSubsystem& From, FName Id)
		{
			for (const FHoamatTaskView& One : From.GetTasks())
			{
				if (One.Id == Id)
				{
					return One.Title;
				}
			}
			return FText::GetEmpty();
		}
#endif
	};
}

TUniquePtr<FTogetherLink> MakeScreensLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(&Hub);
	if (!Ui)
	{
		return nullptr;
	}
	return MakeUnique<FScreensLink>(Hub, *Ui);
}

#else

TUniquePtr<FTogetherLink> MakeScreensLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
