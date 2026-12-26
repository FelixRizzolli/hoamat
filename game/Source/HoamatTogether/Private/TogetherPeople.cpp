#include "TogetherLink.h"

#if WITH_HOAMAT_PEOPLE

#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "HoamatPeopleData.h"
#include "HoamatPeopleInterfaces.h"
#include "HoamatPeopleSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "Internationalization/Culture.h"
#if WITH_HOAMAT_DRIVING
#include "HoamatVehicleTypes.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatInteractable.h"
#include "HoamatPerson.h"
#include "HoamatPersonCamera.h"
#include "HoamatPlayerWorld.h"
#endif
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTravel.h"
#endif
#if WITH_HOAMAT_UI
#include "HoamatUiSubsystem.h"
#endif

namespace
{
	/** Clock, weather and ground for the people. The first version was written by their owner. */
	class FPeopleWorld final : public IPeopleWorld
	{
	public:
		explicit FPeopleWorld(UHoamatTogetherSubsystem& InHub) : Hub(InHub) {}

		virtual double Now() const override { return (Hub.Now() - PeopleCalendar::DateOf(0)).GetTotalMinutes(); }
		virtual float ClockSpeed() const override { return Hub.ClockSpeed(); }

		virtual FPeopleWeather WeatherAt(int32 Minute) const override
		{
			const int32 Time = int32(Now());
#if WITH_HOAMAT_SKY
			UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(&Hub);
			if (Sky && FMath::Abs(Minute - Time) >= 10)
			{
				// asked very often while planning, so it is read once per hour of the game
				if (Time / 60 != ReadAt)
				{
					ReadAt = Time / 60;
					Forecast = Sky->GetForecast(60);
				}
				const FDateTime At = PeopleCalendar::DateOf(0) + FTimespan::FromMinutes(Minute);
				for (const FHoamatForecast& One : Forecast)
				{
					if (At < One.Until)
					{
						return Make(FTogetherWeather::KindOf(One.Weather, One.Precipitation, One.Temperature), One.Temperature);
					}
				}
			}
#endif
			const FTogetherWeather Weather = Hub.Weather(FVector::ZeroVector);
			return Make(Weather.Kind, Weather.Celsius);
		}

		virtual float Ground(const FVector2D& At, float Height) const override
		{
			FHitResult Hit;
			const FCollisionObjectQueryParams Fixed(ECC_WorldStatic);
			const UWorld* World = Hub.GetWorld();
			// first close by, so that nobody lands on a roof; then anywhere
			return World->LineTraceSingleByObjectType(Hit, FVector(At, Height + 200), FVector(At, Height - 400), Fixed)
				|| World->LineTraceSingleByObjectType(Hit, FVector(At, Height + 60000), FVector(At, Height - 60000), Fixed) ? Hit.ImpactPoint.Z : Height;
		}

	private:
		UHoamatTogetherSubsystem& Hub;
#if WITH_HOAMAT_SKY
		mutable int32 ReadAt = INDEX_NONE;
		mutable TArray<FHoamatForecast> Forecast;
#endif

		static FPeopleWeather Make(FName Kind, float Celsius)
		{
			FPeopleWeather Out;
			Out.Temperature = Celsius;
			const int64 Value = StaticEnum<EHoamatPeopleWeather>()->GetValueByNameString(Kind.ToString());
			Out.Kind = Value == INDEX_NONE ? EHoamatPeopleWeather::Clear : EHoamatPeopleWeather(Value);
			return Out;
		}
	};

#if WITH_HOAMAT_TRAFFIC
	/** Trips of the people on the ways of HoamatTraffic. Written by the owner of HoamatPeople. */
	class FPeopleWays final : public IPeopleMovement
	{
	public:
		FPeopleWays(IHoamatTravel& InTravel, const FPeopleData& InData) : Travel(InTravel), Data(InData) {}

		virtual bool Start(const FPeopleTrip& In) override
		{
			FHoamatTrip Trip;
			Trip.Person = Data.Persons[In.Person].Id;
			Trip.From = In.From;
			Trip.To = In.To;
			Trip.Mode = In.Way == EPeopleWay::Walk ? EHoamatTravelMode::Walk : EHoamatTravelMode::Drive;
			Trip.ArriveIn = In.ArriveIn;
			Trip.WalkSpeed = In.WalkSpeed;
			return Travel.StartTrip(Trip);
		}

		virtual void Cancel(int32 Person) override { Travel.CancelTrip(Data.Persons[Person].Id); }

		virtual FPeopleMove Get(int32 Person) const override
		{
			const FHoamatTripStatus Trip = Travel.GetTrip(Data.Persons[Person].Id);
			FPeopleMove Out;
			switch (Trip.State)
			{
			case EHoamatTravelState::Waiting: Out.State = EPeopleMove::Waiting; break;
			case EHoamatTravelState::Moving: Out.State = EPeopleMove::Moving; break;
			case EHoamatTravelState::Arrived: Out.State = EPeopleMove::Arrived; break;
			case EHoamatTravelState::Blocked: Out.State = EPeopleMove::Blocked; break;
			case EHoamatTravelState::Interrupted: Out.State = EPeopleMove::Interrupted; break;
			case EHoamatTravelState::NoWay: Out.State = EPeopleMove::NoWay; break;
			default: break;
			}
			Out.Position = Trip.Position;
			Out.Yaw = Trip.Yaw;
			Out.Speed = Trip.Speed;
			Out.bInVehicle = Trip.bInVehicle;
			return Out;
		}

		virtual FVector2D OnTheWay(const FVector2D& From, const FVector2D& To, EPeopleWay, float Part) const override { return FMath::Lerp(From, To, Part); }
		virtual bool HasWays() const override { return true; }
		virtual bool Route(const FVector& From, const FVector& To, TArray<FVector>& Points) const override
		{
			FHoamatTrip Trip;
			Trip.From = From;
			Trip.To = To;
			Trip.Mode = EHoamatTravelMode::Walk;
			return Travel.GetRoute(Trip, Points);
		}
		virtual void Tick(float) override {}

	private:
		IHoamatTravel& Travel;
		const FPeopleData& Data;
	};
#endif

#if WITH_HOAMAT_TASKS
	/** What the tasks know and change about persons */
	class FTaskPeople final : public ITaskPeople
	{
	public:
		explicit FTaskPeople(UHoamatPeopleSubsystem& In) : People(In) {}
		virtual FName HookState(FName Hook) const override { return People.GetHookState(Hook); }
		virtual void SetHook(FName Hook, FName State) override { People.SetHookState(Hook, State); }
		virtual FString Flag(FName Name) const override { return People.GetFlag(Name); }
		virtual void SetFlag(FName Name, const FString& Value) override { People.SetFlag(Name, Value); }
		virtual int32 Remembers(FName What, float Days) const override
		{
			const FHoamatDeed* Deed = People.FindDeed(What, Days);
			return Deed ? Deed->Count : 0;
		}
		virtual void ChangeOpinion(FName Person, float Opinion, float InTown) override
		{
			People.ChangeOpinion(Person, Opinion);
			People.ChangeTownOpinion(Person, InTown);
		}
		virtual bool WherePerson(FName Person, FVector2D& Out) const override
		{
			// the tasks only ask for persons who are part of a job
			AskedAt.Add(Person, FPlatformTime::Seconds());
			const FVector At = People.GetPersonLocation(Person);
			Out = FVector2D(At) / 100;
			return !At.IsZero();
		}
		bool WasAskedFor(FName Person) const
		{
			const double* At = AskedAt.Find(Person);
			return At && FPlatformTime::Seconds() - *At < 60;
		}

	private:
		UHoamatPeopleSubsystem& People;
		mutable TMap<FName, double> AskedAt;
	};

	/** Jobs as answers in talks */
	class FTaskOffers final : public IPeopleOffers
	{
	public:
		FTaskOffers(UHoamatTasksSubsystem& In, const FTaskPeople& InFacts) : Tasks(In), Facts(InFacts) {}
		virtual TArray<FPeopleOffer> Offers(FName Person) const override
		{
			TArray<FPeopleOffer> Out;
			for (const FHoamatTaskOffer& One : Tasks.GetOffers(Person))
			{
				Out.Add({ One.Id, FText::Format(NSLOCTEXT("HoamatTogether", "offer.ask", "You need a hand? ({0})"), One.Title), One.Pitch });
			}
			return Out;
		}
		virtual bool IsAwaited(FName Person) const override { return Facts.WasAskedFor(Person) || Tasks.GetOffers(Person).Num() > 0; }
		virtual bool Accept(FName Offer, FText& Answer) override
		{
			const bool bStarted = Tasks.StartJob(Offer);
			Answer = bStarted ? FText::GetEmpty() : Tasks.WhyNot(Offer);
			return bStarted;
		}

	private:
		UHoamatTasksSubsystem& Tasks;
		const FTaskPeople& Facts;
	};
#endif

	class FPeopleLink final : public FTogetherLink
	{
	public:
		FPeopleLink(UHoamatTogetherSubsystem& InHub, UHoamatPeopleSubsystem& InPeople) : FTogetherLink(InHub), People(&InPeople), Around(InHub)
		{
			InPeople.ConnectWorld(&Around);
#if WITH_HOAMAT_TRAFFIC
			if (IHoamatTravel* Travel = IHoamatTravel::Get(Hub.GetWorld()))
			{
				Ways = MakeUnique<FPeopleWays>(*Travel, *InPeople.GetData());
				InPeople.ConnectMovement(Ways.Get());
			}
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady())
			{
				Facts = MakeUnique<FTaskPeople>(InPeople);
				Tasks->ConnectPeople(Facts.Get());
				Offers = MakeUnique<FTaskOffers>(*Tasks, *Facts);
				InPeople.ConnectOffers(Offers.Get());
				struct FSeen { FHoamatCrimeSeen Seen; };
				Hub.Listen<FSeen>(InPeople.OnCrimeSeen, [this](const FSeen& In)
				{
					UHoamatTasksSubsystem* To = UHoamatTasksSubsystem::Get(&Hub);
					if (To && In.Seen.Crime.bByPlayer)
					{
						const FName Kind(*StaticEnum<EHoamatCrime>()->GetNameStringByValue(int64(In.Seen.Crime.Kind)));
						To->ReportOffence(Kind, In.Seen.Crime.Location, In.Seen.Crime.Severity, In.Seen.Certainty, In.Seen.bCalledPolice, In.Seen.bOfficer);
					}
				});
			}
#endif
			struct FNothing {};
			Hub.Listen<FNothing>(InPeople.OnTalkChanged, [this](const FNothing&) { ShowTalk(); });
#if WITH_HOAMAT_UI
			if (UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(&Hub))
			{
				struct FAnswer { int32 Answer; };
				Hub.Listen<FAnswer>(Ui->OnTalkAnswer, [this](const FAnswer& In) { Answered(In.Answer); });
				struct FSaid { FName Person; FText Name; FText Text; };
				Hub.Listen<FSaid>(InPeople.OnRemark, [this](const FSaid& In)
				{
					if (UHoamatUiSubsystem* To = UHoamatUiSubsystem::Get(&Hub))
					{
						To->ShowSubtitle(In.Name, In.Text, 2 + In.Text.ToString().Len() * 0.06f);
					}
				});
			}
#endif
#if WITH_HOAMAT_DRIVING
			Hub.ForVehicles([this](AHoamatVehicle& Vehicle)
			{
				struct FHit { AHoamatVehicle* Vehicle; FHoamatImpact Impact; };
				Hub.Listen<FHit>(Vehicle.OnImpact, [this](const FHit& In)
				{
					if (People.IsValid())
					{
						People->ReportCrash(In.Impact.Location, In.Impact.Strength / 3.6f, In.Vehicle == Hub.PlayerPawn());
					}
				});
			});
#endif
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Danger = Persons->OnDanger.AddLambda([this](const FVector& Where, float Radius, AActor*)
				{
					if (People.IsValid())
					{
						People->ReportDanger(Where, Radius / 100);
					}
				});
			}
#endif
		}

		virtual ~FPeopleLink() override
		{
#if WITH_HOAMAT_PLAYER
			if (AActor* Old = Talker.IsValid() ? Talker->GetOwner() : nullptr)
			{
				Old->Destroy();
			}
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Persons->OnDanger.Remove(Danger);
			}
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Facts)
			{
				Tasks->ConnectPeople(nullptr);
			}
#endif
			if (People.IsValid())
			{
				People->ConnectOffers(nullptr);
				People->ConnectMovement(nullptr);
				People->ConnectWorld(nullptr);
			}
		}

		virtual void Tick(float DeltaTime) override
		{
			if (People.IsValid())
			{
				People->SetPlayerInVehicle(Cast<AHoamatVehicle>(Hub.PlayerPawn()) != nullptr);
#if WITH_HOAMAT_PLAYER
				OfferTalk();
#endif
			}
		}

		virtual void TickSlow() override
		{
#if WITH_HOAMAT_TASKS && WITH_HOAMAT_UI
			HintAtJobs();
#endif
		}

		virtual FString Describe() const override
		{
			return FString::Printf(TEXT("people: %d persons"), People.IsValid() && People->GetData() ? People->GetData()->Persons.Num() : 0);
		}

	private:
		TWeakObjectPtr<UHoamatPeopleSubsystem> People;
		FPeopleWorld Around;
#if WITH_HOAMAT_TRAFFIC
		TUniquePtr<FPeopleWays> Ways;
#endif
#if WITH_HOAMAT_TASKS
		TUniquePtr<FTaskPeople> Facts;
		TUniquePtr<FTaskOffers> Offers;
#endif
		FDelegateHandle Danger;
		FName TalksWith;
#if WITH_HOAMAT_TASKS && WITH_HOAMAT_UI
		/** Seconds until the next hint, and who has been named already */
		int32 HintIn = 20;
		TSet<FName> Named;

		/** Tells the player who has a job nearby, how far away and in which direction. There are no markers yet. */
		void HintAtJobs()
		{
			constexpr double Near = 600;
			UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(&Hub);
			const UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub);
			if (--HintIn > 0 || !Ui || !Tasks || !People.IsValid() || !Hub.PlayerPawn() || Ui->GetScreen() != EHoamatScreen::None || Tasks->GetTasks().Num() > 0)
			{
				return;
			}
			HintIn = 5;
			const FVector2D Me = Hub.PlayerPlace();
			FHoamatTaskOffer Best;
			FVector2D To = FVector2D::ZeroVector;
			double Least = Near;
			for (const FHoamatTaskOffer& One : Tasks->GetOffers(NAME_None))
			{
				if (One.Giver.IsNone() || Named.Contains(One.Giver) || !People->CanMeet(One.Giver))
				{
					continue;
				}
				const FVector2D Way = FVector2D(People->GetPersonLocation(One.Giver)) / 100 - Me;
				if (Way.Size() < Least)
				{
					Least = Way.Size();
					To = Way;
					Best = One;
				}
			}
			if (Best.Giver.IsNone())
			{
				// all have been named; after a while from the beginning
				HintIn = Named.Num() > 0 ? 300 : 10;
				Named.Reset();
				return;
			}
			Named.Add(Best.Giver);
			HintIn = 120;
			static const TCHAR* const De[8] = { TEXT("O"), TEXT("SO"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW"), TEXT("N"), TEXT("NO") };
			static const TCHAR* const It[8] = { TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SO"), TEXT("O"), TEXT("NO"), TEXT("N"), TEXT("NE") };
			static const TCHAR* const En[8] = { TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW"), TEXT("N"), TEXT("NE") };
			const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
			// x to the east, y to the south
			const int32 Part = (FMath::RoundToInt32(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)) / 45) + 8) % 8;
			const TCHAR* Direction = Language == TEXT("de") ? De[Part] : Language == TEXT("it") ? It[Part] : En[Part];
			Ui->ShowMessage(People->GetPersonName(Best.Giver), FText::FromString(FString::Printf(TEXT("%s (%d m %s)"), *Best.Title.ToString(), FMath::RoundToInt32(Least / 10) * 10, Direction)));
			UE_LOG(LogHoamatTogether, Log, TEXT("Hint: %s has the job %s, %.0f m %s"), *Best.Giver.ToString(), *Best.Id.ToString(), Least, Direction);
		}
#endif
#if WITH_HOAMAT_PLAYER
		/** One thing to use, it goes along with the person whom the player could talk to */
		TWeakObjectPtr<UHoamatInteractable> Talker;
		FName Partner;

		void OfferTalk()
		{
			const AHoamatPerson* Me = Cast<AHoamatPerson>(Hub.PlayerPawn());
			if (!Me || !Me->GetController())
			{
				Partner = NAME_None;
			}
			else
			{
				FVector Eye;
				FRotator View;
				Me->GetController()->GetPlayerViewPoint(Eye, View);
				Partner = People->GetTalk().Person.IsNone() ? People->FindTalkPartner(Me->GetBodyLocation(), View.Vector()) : FName();
				if (!Talker.IsValid() && !Partner.IsNone())
				{
					AActor* Owner = Hub.GetWorld()->SpawnActor<AActor>();
					UHoamatInteractable* New = NewObject<UHoamatInteractable>(Owner, TEXT("Talk"));
					New->SetMobility(EComponentMobility::Movable);
					New->Kind = TEXT("person");
					New->bMoves = true;
					New->OnUsed.AddLambda([this](UHoamatInteractable&, AHoamatPerson&)
					{
						if (People.IsValid() && !Partner.IsNone())
						{
							if (!People->StartTalk(Partner))
							{
								UE_LOG(LogHoamatTogether, Warning, TEXT("%s does not talk now, although the prompt was there"), *Partner.ToString());
							}
						}
					});
					Owner->SetRootComponent(New);
					New->RegisterComponent();
					Talker = New;
				}
			}
			if (AHoamatPerson* Body = Cast<AHoamatPerson>(Hub.PlayerPawn()))
			{
				const FName Other = People->GetTalk().Person;
				Body->GetPersonCamera()->SetTalk(Other.IsNone() ? TOptional<FVector>() : People->GetPersonLocation(Other) + FVector(0, 0, 160));
			}
			if (!Talker.IsValid())
			{
				return;
			}
			Talker->bEnabled = !Partner.IsNone();
			if (Talker->bEnabled)
			{
				// a little in front of the chest, so that the body itself is not in the way
				const FVector Chest = People->GetPersonLocation(Partner) + FVector(0, 0, 125);
				Talker->SetWorldLocation(Chest + (Me->GetBodyLocation() - Chest).GetSafeNormal2D() * 40);
				Talker->Subject = People->GetPersonName(Partner);
			}
		}
#endif

		void ShowTalk()
		{
			if (!People.IsValid())
			{
				return;
			}
			const FHoamatTalkView Now = People->GetTalk();
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Now.Person.IsNone() && !TalksWith.IsNone())
			{
				Tasks->Talked(TalksWith);
			}
#endif
			[[maybe_unused]] const bool bBegins = Now.Person != TalksWith;
			TalksWith = Now.Person;
			FText Said = Now.Text;
#if WITH_HOAMAT_TASKS
			// who has work says so himself, with his first words
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && bBegins && !Now.Person.IsNone() && Tasks->GetOffers(Now.Person).Num() > 0)
			{
				const FText Lines[] = {
					NSLOCTEXT("HoamatTogether", "offer.hint0", "I could use somebody with two hands."),
					NSLOCTEXT("HoamatTogether", "offer.hint1", "You look as if you had time. I have work."),
					NSLOCTEXT("HoamatTogether", "offer.hint2", "Good that you are here. There is something to do.") };
				Said = FText::Format(INVTEXT("{0} {1}"), Said, Lines[GetTypeHash(Now.Person.ToString()) % UE_ARRAY_COUNT(Lines)]);
			}
#endif
#if WITH_HOAMAT_UI
			if (UHoamatUiSubsystem* Ui = UHoamatUiSubsystem::Get(&Hub))
			{
				Now.Person.IsNone() ? Ui->CloseTalk() : Ui->ShowTalk(Now.Name, Said, Now.Answers);
			}
#endif
		}

		void Answered(int32 Answer)
		{
			if (!People.IsValid())
			{
				return;
			}
			if (Answer < 0)
			{
				People->EndTalk();
			}
			else if (People->GetTalk().Answers.IsEmpty())
			{
				People->ContinueTalk();
			}
			else
			{
				People->ChooseAnswer(Answer);
			}
		}
	};
}

TUniquePtr<FTogetherLink> MakePeopleLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(&Hub);
	if (!People || !People->GetData() || !People->GetSim())
	{
		return nullptr;
	}
	return MakeUnique<FPeopleLink>(Hub, *People);
}

#else

TUniquePtr<FTogetherLink> MakePeopleLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
