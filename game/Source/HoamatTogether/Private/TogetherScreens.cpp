#include "TogetherLink.h"

#if WITH_HOAMAT_UI

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatUiSubsystem.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "HoamatVehicle.h"
#if WITH_HOAMAT_DRIVING
#include "HoamatVehicleTypes.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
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
					bTaskNews = true;
					const UHoamatTasksSubsystem* From = UHoamatTasksSubsystem::Get(&Hub);
					if (Ui.IsValid() && !In.Text.IsEmpty())
					{
						Ui->ShowMessage(From ? TitleOf(*From, In.Task) : FText::GetEmpty(), In.Text);
					}
				});
				struct FScene { FName Scene; FText Text; float Seconds; int32 Cents; };
				Hub.Listen<FScene>(Tasks->OnScene, [this](const FScene& In) { Say(FText::GetEmpty(), In.Text, In.Seconds); });
				struct FPick { FName Task; };
				Hub.Listen<FPick>(InUi.OnTaskPicked, [this](const FPick& In)
				{
					if (UHoamatTasksSubsystem* From = UHoamatTasksSubsystem::Get(&Hub))
					{
						From->TrackTask(In.Task);
						bTaskNews = true;
					}
				});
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

			// the display has room for one prompt and draws its key; what else is possible stands behind it, with its key
			TArray<FString> Can;
			FName Control = TEXT("interact");
			FName First;
			if (Person && Person == Pawn)
			{
				for (const FHoamatPrompt& Prompt : Person->GetInteractor()->GetPrompts())
				{
					FString Text = FString::Printf(TEXT("%s %s"), *Prompt.Verb.ToString(), *Prompt.Subject.ToString()).TrimEnd();
					if (Can.IsEmpty())
					{
						First = Prompt.Action;
						Control = Prompt.Action == TEXT("IA_Vehicle") ? TEXT("get_in") : TEXT("interact");
					}
					else if (Prompt.Action != First)
					{
						Text = Controls->GetKey(Prompt.Action, false).GetDisplayName(false).ToString() + TEXT(": ") + Text;
					}
					if (Prompt.Held > 0)
					{
						Text += FString::Printf(TEXT(" %d %%"), FMath::RoundToInt32(Prompt.Held * 10) * 10);
					}
					Can.Add(Text);
				}
			}
			const FString Now = FString::Join(Can, TEXT("     "));
			if (Now != Shown || (Control != ShownControl && !Now.IsEmpty()))
			{
				Shown = Now;
				ShownControl = Control;
				Ui->SetPrompt(Control, FText::FromString(Now));
			}
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady())
			{
				Hud.Money = Tasks->GetMoney() / 100.;
				if (bTaskNews)
				{
					ShowTasks(*Tasks);
				}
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

#if WITH_HOAMAT_TASKS
		virtual void TickSlow() override { bTaskNews = true; }
#endif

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
		FName ShownControl;
		bool bTaskNews = true;

		void Say(const FText& Speaker, const FText& Text, float Seconds)
		{
			if (Ui.IsValid() && !Text.IsEmpty())
			{
				Ui->ShowSubtitle(Speaker, Text, Seconds);
			}
		}

#if WITH_HOAMAT_TASKS
		/** Finished jobs in the notebook */
		static constexpr int32 MaxFinished = 30;
		/** The jobs as the maps and the notebook have them now */
		TMap<FName, FString> Targets;
		FString Listed;

		static FName Language() { return *FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName(); }

		/** The running jobs on the maps and all jobs in the notebook. Does nothing if nothing has changed. */
		void ShowTasks(UHoamatTasksSubsystem& From)
		{
			bTaskNews = false;
			TArray<FHoamatTaskView> Now = From.GetTasks();
			ShowPages(From, Now);

			// the tracked one last: the display points to that
			Now.StableSort([](const FHoamatTaskView& A, const FHoamatTaskView& B) { return !A.bTracked && B.bTracked; });
			TMap<FName, FString> Next;
			for (const FHoamatTaskView& One : Now)
			{
				FString& State = Next.Add(One.Id, One.Title.ToString() + One.Step.ToString() + (One.bTracked ? TEXT("*") : TEXT("")));
				for (const FVector2D& Place : One.Locations)
				{
					State += FString::Printf(TEXT(" %.0f/%.0f"), Place.X / 100, Place.Y / 100);	// a new marker after a metre
				}
			}
			for (const TPair<FName, FString>& Old : Targets)
			{
				if (!Next.Contains(Old.Key))
				{
					Ui->ClearTarget(Old.Key);
				}
			}
			// the screens forget them when a map opens
			const bool bForgotten = !Next.IsEmpty() && Ui->GetTargets().IsEmpty();
			if (bForgotten || !Next.OrderIndependentCompareEqual(Targets))
			{
				for (const FHoamatTaskView& One : Now)
				{
					Ui->SetTarget(One.Id, One.Title, One.Step, One.Locations);
				}
			}
			Targets = MoveTemp(Next);
		}

		void ShowPages(UHoamatTasksSubsystem& From, const TArray<FHoamatTaskView>& Now)
		{
			const FTaskRunner& Runner = From.GetRunner();
			const FTaskData& Data = From.GetData();
			const FName In = Language();
			FString State = In.ToString();

			TArray<FHoamatUiTask> Open;
			for (const FHoamatTaskView& One : Now)
			{
				FHoamatUiTask& Row = Open.AddDefaulted_GetRef();
				Row.Id = One.Id;
				Row.Title = One.Title;
				Row.Step = One.Step;
				Row.Done = One.Done;
				Row.Needed = One.Needed;
				Row.SecondsLeft = One.SecondsLeft;
				Row.bTracked = One.bTracked;
				Row.Person = NameOf(Runner.GiverOf(One.Id));
				const FTaskDef* Task = Data.Find(One.Id);
				Row.Euros = Task ? Task->Reward.Euro : 0;
				const FTaskRun* Run = Runner.FindRun(One.Id);
				if (const FTaskStep* Step = Run ? Runner.CurrentStep(*Run) : nullptr)
				{
					const FTaskPlace* Place = Data.Place(Step->To.IsNone() ? Step->At : Step->To);
					Row.Place = Place ? FText::FromString(Place->Name.In(In)) : FText::GetEmpty();
				}
				State += FString::Printf(TEXT("|%s %s %d/%d %d %d"), *One.Id.ToString(), *One.Step.ToString(), One.Done, One.Needed, FMath::FloorToInt32(One.SecondsLeft), One.bTracked);
			}

			TArray<FHoamatUiTask> Finished;
			for (const FTaskDef& Task : Data.Tasks)
			{
				const FTaskHistory* Past = Runner.GetHistory(Task.Id);
				if (!Past || Past->Done + Past->Mischief + Past->Failed == 0)
				{
					continue;
				}
				FHoamatUiTask& Row = Finished.AddDefaulted_GetRef();
				Row.Id = Task.Id;
				Row.Title = FText::FromString(Task.Title.In(In));
				Row.Person = NameOf(Runner.GiverOf(Task.Id));
				Row.Euros = Past->bLastFailed ? 0 : Task.Reward.Euro;
				Row.bFailed = Past->bLastFailed;
				Row.When = FDateTime(2000, 1, 1) + FTimespan::FromMinutes(double(Past->LastMinute));
			}
			Finished.StableSort([](const FHoamatUiTask& A, const FHoamatUiTask& B) { return A.When > B.When; });
			Finished.SetNum(FMath::Min(Finished.Num(), MaxFinished));
			for (const FHoamatUiTask& One : Finished)
			{
				State += FString::Printf(TEXT("|%s %lld %d"), *One.Id.ToString(), One.When.GetTicks(), One.bFailed);
			}
			const bool bForgotten = Ui->GetOpenTasks().Num() != Open.Num() || Ui->GetFinishedTasks().Num() != Finished.Num();
			if (bForgotten || State != Listed)
			{
				Listed = MoveTemp(State);
				Ui->SetTasks(Open, Finished);
			}
		}

		FText NameOf(FName Person) const
		{
#if WITH_HOAMAT_PEOPLE
			if (const UHoamatPeopleSubsystem* People = Hub.GetWorld()->GetSubsystem<UHoamatPeopleSubsystem>(); People && !Person.IsNone())
			{
				return People->GetPersonName(Person);
			}
#endif
			return FText::GetEmpty();
		}

		static FText TitleOf(const UHoamatTasksSubsystem& From, FName Id)
		{
			// a finished one is no longer in the list of the running ones
			const FTaskDef* Task = From.GetData().Find(Id);
			return Task ? FText::FromString(Task->Title.In(Language())) : FText::GetEmpty();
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
