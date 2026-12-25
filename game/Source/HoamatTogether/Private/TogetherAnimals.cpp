#include "TogetherLink.h"

#if WITH_HOAMAT_ANIMALS

#include "Engine/World.h"
#include "HoamatAnimalsSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#if WITH_HOAMAT_SOUND
#include "HoamatSoundSubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatHealth.h"
#include "HoamatPerson.h"
#include "HoamatPlayerWorld.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleData.h"
#include "HoamatPeopleSim.h"
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_DESTRUCTION
#include "HoamatDestructionSubsystem.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatDamage.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTrafficSubsystem.h"
#endif

namespace
{
	/** The same herd complains at most this often, seconds */
	constexpr double ComplainEvery = 120;
	/** Vehicles and persons farther away do not matter to any animal, cm */
	constexpr float MoversWithin = 25000;
	/** Parked vehicles are only in the way */
	constexpr float ParkedWithin = 6000;

	/** The word for the dogs: they do not like the sound of these two */
	FName WordOf(const FString& Name)
	{
		for (const TCHAR* Word : { TEXT("ape"), TEXT("vespa") })
		{
			if (Name.Contains(Word))
			{
				return FName(Word);
			}
		}
		return FName(*Name);
	}

	class FAnimalsLink final : public FTogetherLink
	{
	public:
		FAnimalsLink(UHoamatTogetherSubsystem& InHub, UHoamatAnimalsSubsystem& InAnimals) : FTogetherLink(InHub), Animals(&InAnimals)
		{
			InAnimals.KindOf = [](const AActor& Actor)
			{
				// the name of the data asset, for example DA_Ape50
				const AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(&Actor);
				const FString Name = Vehicle && Vehicle->Data ? Vehicle->Data->GetName() : Actor.GetClass()->GetName();
				return WordOf(Name);
			};
#if WITH_HOAMAT_PLAYER
			InAnimals.IsProtected = [](const AActor& Actor)
			{
				const UHoamatHealth* Health = Actor.FindComponentByClass<UHoamatHealth>();
				return Health && Health->bProtected;
			};
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Danger = Persons->OnDanger.AddLambda([this](const FVector& Where, float Radius, AActor*)
				{
					if (Animals.IsValid())
					{
						Animals->ReportBang(Where, FMath::Clamp(Radius / 3000, 0.3f, 2.f));
					}
				});
			}
#endif
			struct FArgs { FHoamatAnimalEvent Event; };
			Hub.Listen<FArgs>(InAnimals.OnAnimalEvent, [this](const FArgs& In) { Heard(In.Event); });
#if WITH_HOAMAT_SOUND
			struct FSoundArgs { FName Sound; FVector Location; float Strength; };
			Hub.Listen<FSoundArgs>(InAnimals.OnAnimalSound, [this](const FSoundArgs& In)
			{
				if (UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>())
				{
					Sound->PlayShot(In.Sound, In.Location, In.Strength);
				}
			});
#endif
			InAnimals.MoreMovers = [this](TArray<FAnimalMover>& Movers) { AddMovers(Movers); };
#if WITH_HOAMAT_DESTRUCTION
			if (UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(&Hub))
			{
				struct FBroke { FName Kind; int64 Id; FVector Place; int32 Stage; bool bByPlayer; };
				Hub.Listen<FBroke>(Break->OnBroke, [this](const FBroke& In) { Broke(In.Kind, In.Place, In.Stage, In.bByPlayer); });
			}
#endif
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				Repaired = List->OnChanged.AddLambda([this](const FHoamatBroken& Thing)
				{
					// it does nothing where there is no hole, so the kind of the thing does not matter
					if (Thing.Stage == 0 && Animals.IsValid())
					{
						Animals->CloseFence(Thing.Location);
					}
				});
			}
#endif
		}

		virtual ~FAnimalsLink() override
		{
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Persons->OnDanger.Remove(Danger);
			}
#endif
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				List->OnChanged.Remove(Repaired);
			}
#endif
			if (Animals.IsValid())
			{
				Animals->KindOf = nullptr;
				Animals->IsProtected = nullptr;
				Animals->MoreMovers = nullptr;
			}
		}

		virtual void TickSlow() override
		{
			if (Animals.IsValid())
			{
				const FDateTime Now = Hub.Now();
				const APawn* Player = Hub.PlayerPawn();
				const FTogetherWeather Weather = Hub.Weather(Player ? Player->GetActorLocation() : FVector::ZeroVector);
				Animals->SetConditions(Now.GetHour() + Now.GetMinute() / 60.f, Now.GetMonth(), Weather.Celsius, Weather.Rain);
			}
		}

		virtual FString Describe() const override
		{
			return FString::Printf(TEXT("animals: %d herds near, %d animals"), Animals.IsValid() ? Animals->GetCore().GetHerds().Num() : 0, Animals.IsValid() ? Animals->GetCore().Count() : 0);
		}

	private:
		TWeakObjectPtr<UHoamatAnimalsSubsystem> Animals;
		FDelegateHandle Danger, Repaired;
		TMap<FName, double> Complained;

		void Broke(FName Kind, const FVector& Place, int32 Stage, bool bByPlayer)
		{
			const FString Name = Kind.ToString();
			if (!Animals.IsValid() || Stage <= 0)
			{
				return;
			}
			if (Name.StartsWith(TEXT("fence_")) || Name.StartsWith(TEXT("gate_")))
			{
				Animals->OpenFence(Place);
			}
			else if (Kind == TEXT("hive"))
			{
				Animals->DisturbBees(Place, bByPlayer ? Hub.PlayerPawn() : nullptr);
			}
		}

		/** Those of traffic and people that are no pawns; the animals find pawns themselves */
		void AddMovers(TArray<FAnimalMover>& Movers)
		{
			const APawn* Player = Hub.PlayerPawn();
			if (!Player)
			{
				return;
			}
			const FVector From = Player->GetActorLocation();
#if WITH_HOAMAT_TRAFFIC
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(Hub.GetWorld()))
			{
				Vehicles.Reset();
				Traffic->GetVehicles(From, MoversWithin, Vehicles);
				for (const FHoamatTrafficVehicle& One : Vehicles)
				{
					const FVector At = One.Transform.GetLocation();
					if (Cast<APawn>(One.Actor.Get()) || (One.bParked && FVector::Dist(At, From) > ParkedWithin))
					{
						continue;
					}
					FAnimalMover& New = Add(Movers, 1, One.Id, At, One.Transform.GetUnitAxis(EAxis::X), One.Speed);
					New.bVehicle = true;
					New.Length = float(One.Size.X / 200);
					New.Width = float(One.Size.Y / 200);
					New.Kind = WordOf(One.Model.ToString());
				}
				Walkers.Reset();
				Traffic->GetPersons(From, MoversWithin, Walkers);
				for (const FHoamatTrafficPerson& One : Walkers)
				{
					// those with a name come from the people below. Passers-by are adults.
					if (One.Person.IsNone())
					{
						Add(Movers, 2, One.Id, One.Transform.GetLocation(), One.Transform.GetUnitAxis(EAxis::X), One.Speed);
					}
				}
			}
#endif
#if WITH_HOAMAT_PEOPLE
			const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(Hub.GetWorld());
			const FPeopleSim* Sim = People ? People->GetSim() : nullptr;
			const FPeopleData* Data = People ? People->GetData() : nullptr;
			if (Sim && Data)
			{
				const double Now = Hub.GetWorld()->GetTimeSeconds();
				for (int32 i = 0; i < Data->Persons.Num(); ++i)
				{
					if (!Sim->HasBody(i))
					{
						Seen.Remove(i);
						continue;
					}
					const FVector At = Sim->PositionOf(i);
					FSeen& Last = Seen.FindOrAdd(i, FSeen{ At, FVector::ZeroVector, Now });
					if (Now > Last.Time)
					{
						// a jump is no speed: they were put to another place
						const FVector Speed = (At - Last.At) / (Now - Last.Time);
						Last = { At, Speed.Size() < 1000 ? Speed : FVector::ZeroVector, Now };
					}
					if (FVector::Dist(At, From) > MoversWithin || IsTaken(Movers, At))
					{
						continue;
					}
					FAnimalMover& New = Add(Movers, 3, i, At, Last.Speed.GetSafeNormal2D(), float(Last.Speed.Size2D()));
					New.bProtected = !Sim->CanBeHurt(i);
				}
			}
#endif
		}

		static FAnimalMover& Add(TArray<FAnimalMover>& Movers, int64 List, int32 Id, const FVector& At, const FVector& Front, float Speed)
		{
			FAnimalMover& New = Movers.AddDefaulted_GetRef();
			// pawns have small numbers
			New.Id = (List << 40) + Id;
			New.At = FVector2D(At) / 100;
			New.Up = float(At.Z / 100);
			New.Front = Front.IsNearlyZero() ? FVector2D(1, 0) : FVector2D(Front).GetSafeNormal();
			New.Velocity = New.Front * double(Speed / 100);
			return New;
		}

		/** Sits in a vehicle, or has a pawn of its own that is counted already */
		static bool IsTaken(const TArray<FAnimalMover>& Movers, const FVector& At)
		{
			return Movers.ContainsByPredicate([Here = FVector2D(At) / 100, Up = At.Z / 100](const FAnimalMover& One)
			{
				// another person of the people or a passer-by may well stand close
				const bool bPawn = One.Id < (int64(1) << 40);
				return (One.bVehicle || bPawn) && FMath::Abs(One.Up - Up) < 2 && FVector2D::Distance(One.At, Here) < (One.bVehicle ? FMath::Max(One.Width, 0.5f) : 0.3f);
			});
		}

#if WITH_HOAMAT_TRAFFIC
		TArray<FHoamatTrafficVehicle> Vehicles;
		TArray<FHoamatTrafficPerson> Walkers;
#endif
#if WITH_HOAMAT_PEOPLE
		struct FSeen { FVector At; FVector Speed; double Time; };
		TMap<int32, FSeen> Seen;
#endif

		/** Jobs may begin and end by these, see event_jobs.json of HoamatTasks */
		void TellTasks(const FHoamatAnimalEvent& Event)
		{
#if WITH_HOAMAT_TASKS
			FName Name;
			switch (Event.What)
			{
			case EHoamatAnimalEvent::Escaped: Name = Event.Species == TEXT("goat") ? TEXT("goats_escaped") : TEXT("herd_escaped"); break;
			case EHoamatAnimalEvent::Returned: Name = TEXT("animals_returned"); break;
			case EHoamatAnimalEvent::OnRoad: Name = TEXT("cows_on_road"); break;
			case EHoamatAnimalEvent::OffRoad: Name = TEXT("cows_off_road"); break;
			default: return;
			}
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady())
			{
				Tasks->ReportEvent(Name, Event.Group, Event.Location, Event.Owner, Event.bByPlayer);
			}
#endif
		}

		void Heard(const FHoamatAnimalEvent& Event)
		{
			TellTasks(Event);
			if (!Event.bByPlayer)
			{
				return;
			}
			switch (Event.What)
			{
			case EHoamatAnimalEvent::Escaped: Complain(Event, TEXT("animals_escaped"), 3); break;
			case EHoamatAnimalEvent::Frightened: Complain(Event, TEXT("animals_frightened"), 1); break;
			case EHoamatAnimalEvent::Bumped: Complain(Event, TEXT("animal_bumped"), 3); break;
			case EHoamatAnimalEvent::BeesAngry: Complain(Event, TEXT("hive_broken"), 2); break;
			// something good that people may remember
			case EHoamatAnimalEvent::Returned: Hub.ReportDeed(TEXT("animals_returned"), Event.Location); break;
			case EHoamatAnimalEvent::Rammed: Hub.ReportDeed(TEXT("rammed_by_goat"), Event.Location); break;
			default: break;
			}
		}

		/** The owner, if there is one, and whoever sees it remember it and may call the police. Nobody minds for wild animals. */
		void Complain(const FHoamatAnimalEvent& Event, FName What, float Severity)
		{
#if WITH_HOAMAT_PEOPLE
			static const TSet<FName> Tame = { TEXT("cow"), TEXT("calf"), TEXT("haflinger"), TEXT("donkey"), TEXT("sheep"), TEXT("goat"), TEXT("hen"), TEXT("cockerel"), TEXT("farm_dog"), TEXT("dachshund"), TEXT("cat"), TEXT("bees") };
			double& Last = Complained.FindOrAdd(Event.Group, -ComplainEvery);
			const double Now = Hub.GetWorld()->GetTimeSeconds();
			UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(Hub.GetWorld());
			if (People && Tame.Contains(Event.Species) && Now - Last >= ComplainEvery)
			{
				Last = Now;
				FHoamatCrime Crime;
				Crime.Kind = EHoamatCrime::Nuisance;
				Crime.Location = Event.Location;
				Crime.Severity = Severity;
				Crime.Victim = Event.Owner;
				Crime.What = What;
				People->ReportCrime(Crime);
			}
#endif
		}
	};
}

TUniquePtr<FTogetherLink> MakeAnimalsLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(&Hub);
	return Animals ? TUniquePtr<FTogetherLink>(new FAnimalsLink(Hub, *Animals)) : nullptr;
}

#else

TUniquePtr<FTogetherLink> MakeAnimalsLink(UHoamatTogetherSubsystem& Hub)
{
	return nullptr;
}

#endif
