#include "TogetherLink.h"

#if WITH_HOAMAT_TRAFFIC

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatTrafficSubsystem.h"
#include "HoamatTrafficTypes.h"
#if WITH_HOAMAT_ANIMALS
#include "HoamatAnimalsSubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatPlayerWorld.h"
#endif
#if WITH_HOAMAT_SOUND
#include "HoamatSoundSubsystem.h"
#include "HoamatVehicleSound.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif

namespace
{
	/** An officer sees the player this far, cm */
	constexpr float OfficerSees = 9000;
	/** Height of his eyes in the vehicle, cm */
	constexpr float OfficerEyes = 140;
	/** A road block stands this far round, degrees */
	constexpr float Across = 80;
	/** Vehicles of the traffic with engine sounds, and how far away, cm */
	constexpr int32 MostVoices = 8;
	constexpr float VoicesWithin = 12000;
	/** The player's crash is something to talk about from here on, km/h */
	constexpr float WorthATalk = 15;
	/** Strength 1 of a crash, km/h */
	constexpr float FullCrash = 60;

#if WITH_HOAMAT_TASKS
	/** Vehicles of police, fire brigade and ambulance. The first version was written by the owner of HoamatTasks. */
	class FUnits final : public IPoliceUnits
	{
	public:
		FUnits(UHoamatTogetherSubsystem& InHub, UHoamatTrafficSubsystem& InTraffic) : Hub(InHub), Traffic(InTraffic) {}

		virtual int32 Send(const FUnitOrder& Order) override { return Traffic.SendUnit(Make(Order)); }
		virtual void Change(int32 Unit, const FUnitOrder& Order) override { Traffic.ChangeUnit(Unit, Make(Order)); }
		virtual void Dismiss(int32 Unit) override { Traffic.DismissUnit(Unit); }
		virtual FUnitSeen Get(int32 Unit) const override
		{
			const FHoamatUnitStatus Status = Traffic.GetUnit(Unit);
			const FVector At = Status.Vehicle.Transform.GetLocation();
			FUnitSeen Out;
			Out.At = FVector2D(At) / 100;
			Out.bThere = Status.State == EHoamatUnitState::There;
			Out.bLost = Status.State == EHoamatUnitState::Lost || Status.State == EHoamatUnitState::None;
			const APawn* Pawn = Hub.PlayerPawn();
			if (Pawn && !Out.bLost && FVector::Dist(At, Pawn->GetActorLocation()) < OfficerSees)
			{
				FCollisionQueryParams Query;
				Query.AddIgnoredActor(Pawn);
				Query.AddIgnoredActor(Status.Vehicle.Actor.Get());
				Out.bSeesPlayer = !Hub.GetWorld()->LineTraceTestByChannel(At + FVector(0, 0, OfficerEyes), Pawn->GetActorLocation(), ECC_Visibility, Query);
			}
			return Out;
		}
		virtual float RoadWidth(const FVector2D& At) const override { return Traffic.RoadWidth(Ground(At)) / 100; }
		virtual bool FindBlock(const FVector2D& Player, const FVector2D& Velocity, float Near, float Far, FVector2D& Out) const override
		{
			FHoamatRoadSpot Spot;
			if (!Traffic.FindRoadAhead(Ground(Player), FVector(Velocity * 100, 0), Near * 100, Far * 100, Spot))
			{
				return false;
			}
			Found = Spot.Transform;
			Out = FVector2D(Found.GetLocation()) / 100;
			return true;
		}
		virtual void SetBlock(const FVector2D& At, FName What, bool bClosed) override
		{
			const FIntPoint Key(FMath::RoundToInt32(At.X), FMath::RoundToInt32(At.Y));
			const FVector Place = Ground(At);
			Traffic.CloseRoad(Place, 800, bClosed);
			int32 Old = 0;
			if (Blocks.RemoveAndCopyValue(Key, Old))
			{
				Traffic.RemoveVehicle(Old);
			}
			if (bClosed)
			{
				FTransform Road = Found;
				FHoamatRoadSpot Spot;
				if (FVector2D::Distance(FVector2D(Found.GetLocation()), At * 100) > 300)
				{
					// from a saved game: the direction of the road there
					Road = Traffic.FindRoadAhead(Place, FVector(1, 0, 0), 0, 1500, Spot) ? Spot.Transform : FTransform::Identity;
				}
				Blocks.Add(Key, Traffic.PlaceVehicle(What, FTransform(FRotator(0, Road.Rotator().Yaw + Across, 0), Place)));
			}
		}

	private:
		UHoamatTogetherSubsystem& Hub;
		UHoamatTrafficSubsystem& Traffic;
		/** The last place that was found for a block */
		mutable FTransform Found;
		/** Metres to the number of the vehicle that stands there */
		TMap<FIntPoint, int32> Blocks;

		FVector Ground(const FVector2D& Metres) const
		{
			FVector Out(Metres * 100, 0);
			Hub.FindGround(Metres * 100, Out);
			return Out;
		}

		FHoamatUnitOrder Make(const FUnitOrder& In) const
		{
			FHoamatUnitOrder Out;
			// an officer on foot is no kind of the traffic: he cannot be sent
			Out.Kind = In.Kind;
			Out.Place = Ground(In.To);
			Out.From = Ground(In.From);
			Out.bBlueLight = In.bBlueLight;
			Out.Target = In.bFollow ? Hub.PlayerPawn() : nullptr;
			return Out;
		}
	};
#endif

	/** Kinds of traffic.json to the horns of tones.json */
	FName HornOf(FName Kind)
	{
		const FString Name = Kind.ToString();
		return Name.Contains(TEXT("Lorry")) || Name.Contains(TEXT("Bus")) || Name.Contains(TEXT("Fire")) ? TEXT("HornTwinDeep")
			: Name.Contains(TEXT("Scooter")) || Name.Contains(TEXT("Ape")) ? TEXT("HornBuzz")
			: Name.Contains(TEXT("Tractor")) || Name.Contains(TEXT("Van")) ? TEXT("HornSingle") : TEXT("HornTwin");
	}

#if WITH_HOAMAT_SOUND
	/** Models of looks.json to the engines of vehicles.json */
	FName EngineOf(const FHoamatTrafficVehicle& Vehicle)
	{
		static const TMap<FName, FName> Same = {
			{ TEXT("Suzuki"), TEXT("Samurai") }, { TEXT("Octavia"), TEXT("Audi") }, { TEXT("OldTractor"), TEXT("Fendt") },
			{ TEXT("PandaCar"), TEXT("Panda") }, { TEXT("PandaForce"), TEXT("Panda") }, { TEXT("PandaVillage"), TEXT("Panda") },
			{ TEXT("Bus"), TEXT("Fendt") }, { TEXT("Lorry"), TEXT("Fendt") }, { TEXT("FireEngine"), TEXT("Fendt") },
			{ TEXT("Ambulance"), TEXT("T3") }, { TEXT("Motorbike"), TEXT("Golf") } };
		const FName* Other = Same.Find(Vehicle.Model);
		return Other ? *Other : Vehicle.Model;
	}

	bool IsHeavy(FName Engine) { return Engine == TEXT("Fendt"); }

	/** An engine that follows a vehicle of the traffic. The simulation has no gearbox, so gear and revs come from the speed. */
	struct FVoice
	{
		TWeakObjectPtr<AActor> Actor;
		int32 Vehicle = 0;
		FHoamatVehicleSoundState State;

		void Drive(const FHoamatTrafficVehicle& From, float DeltaTime)
		{
			static const float Upto[] = { 0, 18, 35, 55, 80, 130 };
			const float Speed = FMath::Abs(From.Speed) * .036f;
			int32 Gear = 1;
			while (Gear < 5 && Speed > Upto[Gear])
			{
				++Gear;
			}
			State.Sound = EngineOf(From);
			const float Part = FMath::Clamp((Speed - Upto[Gear - 1]) / (Upto[Gear] - Upto[Gear - 1]), 0.f, 1.f);
			const float Revs = (Gear == 1 ? 850 + Part * 2000 : 1700 + Part * 1300) * (IsHeavy(State.Sound) ? .65f : 1.f);
			const FVector Velocity = From.Transform.GetUnitAxis(EAxis::X) * From.Speed;
			const float Push = DeltaTime > 0 ? float(FVector::DotProduct(Velocity - State.Velocity, From.Transform.GetUnitAxis(EAxis::X))) / DeltaTime : 0;
			State.Rpm = FMath::FInterpTo(State.Rpm, Revs, DeltaTime, 6);
			State.Load = FMath::FInterpTo(State.Load, Speed < 1 ? .08f : FMath::Clamp(.3f + Push / 300, 0.f, 1.f), DeltaTime, 5);
			State.Gear = Speed < 1 ? 0 : Gear;
			State.Velocity = Velocity;
			State.bEngineOn = From.bHasDriver;
		}
	};
#endif

	class FTrafficLink final : public FTogetherLink
	{
	public:
		FTrafficLink(UHoamatTogetherSubsystem& InHub, UHoamatTrafficSubsystem& InTraffic) : FTogetherLink(InHub), Traffic(&InTraffic)
		{
			Reported = InTraffic.OnReport.AddLambda([this](const FHoamatTrafficReport& Report) { Hear(Report); });
#if WITH_HOAMAT_PEOPLE
			InTraffic.CanBeHurt = [this](FName Person)
			{
				const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(&Hub);
				return !People || !People->GetData() || People->CanBeHurt(Person);
			};
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady())
			{
				Units = MakeUnique<FUnits>(Hub, InTraffic);
				Tasks->ConnectUnits(Units.Get());
			}
#endif
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Danger = Persons->OnDanger.AddLambda([this](const FVector& Where, float Radius, AActor*)
				{
					if (Traffic.IsValid())
					{
						Traffic->Frighten(Where, Radius);
					}
				});
			}
#endif
		}

		virtual ~FTrafficLink() override
		{
			UE_LOG(LogHoamatTogether, Log, TEXT("Traffic at the end: %d engines at once, %d horns, %d crashes, %d persons hit"), MostHeard, Horns, Crashes, Hits);
#if WITH_HOAMAT_SOUND
			for (const TUniquePtr<FVoice>& Voice : Voices)
			{
				if (AActor* Actor = Voice->Actor.Get())
				{
					if (UHoamatVehicleSound* Sound = Actor->FindComponentByClass<UHoamatVehicleSound>())
					{
						Sound->Reader = nullptr;
					}
					Actor->Destroy();
				}
			}
#endif
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Persons->OnDanger.Remove(Danger);
			}
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Units)
			{
				Tasks->ConnectUnits(nullptr);
			}
#endif
			if (Traffic.IsValid())
			{
				Traffic->OnReport.Remove(Reported);
				Traffic->CanBeHurt = nullptr;
			}
		}

		virtual void TickSlow() override
		{
			if (!Traffic.IsValid())
			{
				return;
			}
			const FDateTime Now = Hub.Now();
			const APawn* Pawn = Hub.PlayerPawn();
			const FTogetherWeather Weather = Hub.Weather(Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector);
			FHoamatTrafficConditions To;
			To.Hour = Now.GetTimeOfDay().GetTotalHours();
			To.Month = Now.GetMonth();
			To.bWeekend = Now.GetDayOfWeek() == EDayOfWeek::Saturday || Now.GetDayOfWeek() == EDayOfWeek::Sunday;
			To.Wet = FMath::Max3(Weather.Rain, Weather.Wet, Weather.Snow);
			To.bLamps = Weather.SunHeight > 90 ? To.Hour < 6 || To.Hour > 20 : Weather.SunHeight < 3 || Weather.Kind == TEXT("fog");
			Traffic->SetConditions(To);
		}

#if WITH_HOAMAT_SOUND
		virtual void Tick(float DeltaTime) override
		{
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			if (!Traffic.IsValid() || !Traffic->IsRunning() || !Player || !Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>())
			{
				return;
			}
			FVector Ear;
			FRotator Facing;
			Player->GetPlayerViewPoint(Ear, Facing);
			Near.Reset();
			Traffic->GetVehicles(Ear, VoicesWithin, Near);
			// a real one that is a vehicle of the game has its own sound
			Near.RemoveAll([](const FHoamatTrafficVehicle& One) { return !One.bHasDriver || Cast<APawn>(One.Actor.Get()); });
			Near.Sort([&Ear](const FHoamatTrafficVehicle& A, const FHoamatTrafficVehicle& B)
			{
				return FVector::DistSquared(A.Transform.GetLocation(), Ear) < FVector::DistSquared(B.Transform.GetLocation(), Ear);
			});
			Near.SetNum(FMath::Min(Near.Num(), MostVoices));
			const auto IsNear = [this](int32 Id) { return Near.ContainsByPredicate([Id](const FHoamatTrafficVehicle& One) { return One.Id == Id; }); };
			for (const TUniquePtr<FVoice>& Voice : Voices)
			{
				if (!IsNear(Voice->Vehicle))
				{
					Voice->Vehicle = 0;
					Voice->State.bEngineOn = false;
					Voice->State.Siren = NAME_None;
				}
			}
			MostHeard = FMath::Max(MostHeard, Near.Num());
			for (const FHoamatTrafficVehicle& One : Near)
			{
				const TUniquePtr<FVoice>* Mine = Voices.FindByPredicate([&One](const TUniquePtr<FVoice>& V) { return V->Vehicle == One.Id; });
				if (!Mine)
				{
					Mine = Voices.FindByPredicate([](const TUniquePtr<FVoice>& V) { return V->Vehicle == 0; });
					Mine = Mine ? Mine : AddVoice();
					(*Mine)->Vehicle = One.Id;
					(*Mine)->State = FHoamatVehicleSoundState();
				}
				(*Mine)->Drive(One, DeltaTime);
				(*Mine)->State.Siren = Traffic->HasBlueLight(One.Id) ? One.Kind.ToString().StartsWith(TEXT("Police")) ? FName(TEXT("PoliceSiren")) : FName(TEXT("RescueSiren")) : FName();
				if (AActor* Actor = (*Mine)->Actor.Get())
				{
					Actor->SetActorTransform(One.Transform);
				}
			}
		}
#endif

		virtual FString Describe() const override
		{
			const FHoamatTrafficStats Now = Traffic.IsValid() ? Traffic->GetStats() : FHoamatTrafficStats();
			return FString::Printf(TEXT("traffic: %d vehicles, %d parked, %d persons, %.2f ms, %d engines heard"), Now.Vehicles, Now.Parked, Now.Persons, Now.Milliseconds, CountVoices());
		}

	private:
		TWeakObjectPtr<UHoamatTrafficSubsystem> Traffic;
#if WITH_HOAMAT_TASKS
		TUniquePtr<FUnits> Units;
#endif
		FDelegateHandle Reported, Danger;
		int32 MostHeard = 0, Horns = 0, Crashes = 0, Hits = 0;

#if WITH_HOAMAT_SOUND
		TArray<TUniquePtr<FVoice>> Voices;
		TArray<FHoamatTrafficVehicle> Near;

		const TUniquePtr<FVoice>* AddVoice()
		{
			FVoice& New = *Voices.Add_GetRef(MakeUnique<FVoice>());
			FActorSpawnParameters How;
			How.ObjectFlags |= RF_Transient;
			AActor* Actor = Hub.GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, How);
			USceneComponent* Root = NewObject<USceneComponent>(Actor);
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
			UHoamatVehicleSound* Sound = NewObject<UHoamatVehicleSound>(Actor);
			Sound->bImpactsReported = true;
			// the actor goes before this link does
			Sound->Reader = [Voice = &New](FHoamatVehicleSoundState& State) { State = Voice->State; };
			New.Actor = Actor;
			Sound->RegisterComponent();
			return &Voices.Last();
		}
#endif

		int32 CountVoices() const
		{
#if WITH_HOAMAT_SOUND
			int32 Out = 0;
			for (const TUniquePtr<FVoice>& Voice : Voices)
			{
				Out += Voice->Vehicle != 0;
			}
			return Out;
#else
			return 0;
#endif
		}

		void Hear(const FHoamatTrafficReport& Report)
		{
			const bool bPlayer = Report.Actor.IsValid() && Report.Actor == Hub.PlayerPawn();
			const bool bHorn = Report.Event == EHoamatTrafficEvent::Horn;
			const bool bCrash = Report.Event == EHoamatTrafficEvent::Crash;
			const bool bHit = Report.Event == EHoamatTrafficEvent::PersonHit;
			Horns += bHorn;
			Crashes += bCrash;
			Hits += bHit;
			if (bCrash)
			{
				UE_LOG(LogHoamatTogether, Log, TEXT("Traffic: %s crashes with %.0f km/h into %s at %s"), *Report.Kind.ToString(), Report.Strength, *GetNameSafe(Report.Actor.Get()), *Report.Place.ToCompactString());
			}
			if (bPlayer && (bHit || (bCrash && Report.Strength > WorthATalk)))
			{
				Hub.ReportDeed(bHit ? TEXT("reckless_driving") : TEXT("car_damaged"), Report.Place);
			}
#if WITH_HOAMAT_SOUND
			if (UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>())
			{
				if (bHorn)
				{
					Sound->PlayHorn(HornOf(Report.Kind), Report.Place);
				}
				else if (bCrash && !bPlayer)
				{
					// the player's own vehicle reports its crash itself
					Sound->PlayImpact(TEXT("Metal"), Report.Place, Report.Strength / FullCrash);
				}
			}
#endif
#if WITH_HOAMAT_ANIMALS
			if (UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(&Hub); Animals && bHorn)
			{
				Animals->ReportHorn(Report.Place, false);
			}
			else if (Animals && bCrash)
			{
				Animals->ReportBang(Report.Place, FMath::Clamp(Report.Strength / FullCrash, .2f, 1.f), bPlayer);
			}
#endif
#if WITH_HOAMAT_PEOPLE
			if (UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(&Hub); People && People->GetSim())
			{
				if (bHorn)
				{
					People->ReportHorn(Report.Place, false);
				}
				else if (bCrash)
				{
					People->ReportCrash(Report.Place, Report.Strength / 3.6f, bPlayer);
				}
				else if (bHit && bPlayer)
				{
					FHoamatCrime Crime;
					Crime.Kind = EHoamatCrime::HitAndRun;
					Crime.Location = Report.Place;
					Crime.Severity = FMath::Clamp(3 + Report.Strength / 10, 3.f, 9.f);
					People->ReportCrime(Crime);
				}
			}
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady() && bHit)
			{
				// passers-by are adults
				Tasks->ReportHurt(Report.PersonId, Report.Place, false, true);
			}
#endif
		}
	};
}

TUniquePtr<FTogetherLink> MakeTrafficLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(Hub.GetWorld());
	if (!Traffic || !Traffic->IsRunning())
	{
		return nullptr;
	}
	return MakeUnique<FTrafficLink>(Hub, *Traffic);
}

#else

TUniquePtr<FTogetherLink> MakeTrafficLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
