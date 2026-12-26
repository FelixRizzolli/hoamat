#include "HoamatTrafficTour.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTrafficActor.h"
#include "HoamatTrafficSubsystem.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RHI.h"
#include "UnrealClient.h"

bool UHoamatTrafficTour::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Path;
	return !UE_BUILD_SHIPPING && Super::ShouldCreateSubsystem(Outer) && FParse::Value(FCommandLine::Get(), TEXT("HoamatTrafficTour="), Path);
}

bool UHoamatTrafficTour::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatTrafficTour::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatTrafficTour, STATGROUP_Tickables);
}

UHoamatTrafficSubsystem& UHoamatTrafficTour::Traffic() const
{
	return *UHoamatTrafficSubsystem::Get(GetWorld());
}

void UHoamatTrafficTour::Say(const FString& Text) const
{
	UE_LOG(LogTemp, Display, TEXT("HOAMAT tour %s"), *Text);
}

void UHoamatTrafficTour::Then(float Wait, TFunction<void()> Do, TFunction<bool()> Until)
{
	FStep& Step = Steps.AddDefaulted_GetRef();
	Step.Wait = Wait;
	Step.Do = MoveTemp(Do);
	Step.Until = MoveTemp(Until);
}

FVector UHoamatTrafficTour::GroundAt(FVector Place) const
{
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByObjectType(Hit, Place + FVector(0, 0, 300000), Place - FVector(0, 0, 100000), FCollisionObjectQueryParams(ECC_WorldStatic))
		? Hit.ImpactPoint : Place;
}

void UHoamatTrafficTour::Look(const FVector& From, const FVector& At)
{
	Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
}

/** The player's vehicle comes along without being in the way */
void UHoamatTrafficTour::GoTo(float X, float Y, float Hour, int32 Month, bool bWeekend)
{
	FHoamatTrafficConditions C;
	C.Hour = Hour;
	C.Month = Month;
	C.bWeekend = bWeekend;
	C.bLamps = Hour < 7 || Hour > 18;
	Traffic().SetConditions(C);
	Middle = FVector(X * 100, Y * 100, 0);
	if (APawn* Pawn = GetWorld()->GetFirstPlayerController()->GetPawn())
	{
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Pawn->GetRootComponent()))
		{
			Root->SetSimulatePhysics(false);
		}
		Pawn->SetActorHiddenInGame(true);
		Pawn->SetActorEnableCollision(false);
		Pawn->SetActorLocation(Middle + FVector(0, 0, 45000), false, nullptr, ETeleportType::ResetPhysics);
	}
	Look(Middle + FVector(-3000, -3000, 45000), Middle);
}

void UHoamatTrafficTour::Shot(const FString& Name)
{
	FScreenshotRequest::RequestScreenshot(Folder / Name + TEXT(".png"), false, false);
	Say(FString::Printf(TEXT("picture %s"), *Name));
}

void UHoamatTrafficTour::Measure(const FString& Name)
{
	const FHoamatTrafficStats S = Traffic().GetStats();
	Say(FString::Printf(TEXT("%s: vehicles %d parked %d persons %d, game thread median %.3f ms, 95 of 100 frames below %.3f, mean %.3f (simulation %.3f, drawing %.3f: instances %.3f collision %.3f ground %.3f), worst %.2f, %d frames of %.1f ms"),
		*Name, S.Vehicles, S.Parked, S.Persons, S.Median, S.Most, S.Milliseconds, S.Simulation, S.Drawing, S.DrawingParts.X, S.DrawingParts.Y, S.DrawingParts.Z, S.Worst, FrameCount, FrameSum / FMath::Max(FrameCount, 1) * 1000));
}

void UHoamatTrafficTour::Light()
{
	// 30 of the light models in one view, from 10 to 60 m, and the same view without them
	Then(16, [this] { GoTo(-4060, 16950, 10, 6, false); });
	Then(10, [this]
	{
		GEngine->Exec(GetWorld(), TEXT("t.MaxFPS 0"));
		GEngine->Exec(GetWorld(), TEXT("r.VSync 0"));
		Middle = GroundAt(Middle);
		Look(Middle + FVector(-1500, 0, 400), Middle + FVector(1500, 0, 0));
	});
	Then(8, [this] { GpuSum = FrameSum = FrameCount = 0; Traffic().ResetStats(); });
	Then(8, [this]
	{
		Say(FString::Printf(TEXT("without the 30: frame %.2f ms, graphics %.2f ms, %d frames"), FrameSum / FMath::Max(FrameCount, 1) * 1000, GpuSum / FMath::Max(FrameCount, 1), FrameCount));
		const TArray<FName> Wanted = { TEXT("Suzuki"), TEXT("Niva"), TEXT("Fiat500"), TEXT("Haflinger"), TEXT("T3"), TEXT("Panda"), TEXT("PuchG"), TEXT("Vespa") };
		TMap<FName, int32> Count;
		int32 Placed = 0;
		for (int32 Try = 0; Try < 600 && Placed < 30; ++Try)
		{
			const FVector At = GroundAt(Middle + FVector(-300 + (Placed / 5) * 850, (Placed % 5 - 2) * 420, 0));
			const FName Kind = Try % 7 == 5 ? TEXT("Van") : Try % 7 == 6 ? TEXT("Scooter") : TEXT("Car");
			const int32 Id = Traffic().PlaceVehicle(Kind, FTransform(FRotator(0, 150 + Placed * 11 % 60, 0), At));
			TArray<FHoamatTrafficVehicle> All;
			Traffic().GetVehicles(At, 300, All);
			const FHoamatTrafficVehicle* V = All.FindByPredicate([Id](const FHoamatTrafficVehicle& O) { return O.Id == Id; });
			if (V && Wanted.Contains(V->Model))
			{
				++Count.FindOrAdd(V->Model);
				++Placed;
			}
			else
			{
				Traffic().RemoveVehicle(Id);
			}
		}
		FString Text;
		for (const TPair<FName, int32>& C : Count)
		{
			Text += FString::Printf(TEXT(" %s %d"), *C.Key.ToString(), C.Value);
		}
		Say(FString::Printf(TEXT("%s placed %d light vehicles:%s"), Placed == 30 ? TEXT("OK") : TEXT("FAIL"), Placed, *Text));
	});
	Then(8, [this] { GpuSum = FrameSum = FrameCount = 0; Traffic().ResetStats(); });
	Then(2, [this]
	{
		Say(FString::Printf(TEXT("with the 30: frame %.2f ms, graphics %.2f ms, %d frames"), FrameSum / FMath::Max(FrameCount, 1) * 1000, GpuSum / FMath::Max(FrameCount, 1), FrameCount));
		Measure(TEXT("with the 30"));
		Shot(TEXT("light-30"));
	});
	Then(1, [this] { Look(Middle + FVector(-900, -900, 250), Middle + FVector(300, 0, 60)); });
	Then(2, [this] { Shot(TEXT("light-near")); });
	Then(1, [this] { Say(TEXT("done")); });
	Then(0, [] { FPlatformMisc::RequestExit(false); });
}

void UHoamatTrafficTour::Evening()
{
	// two-wheelers without riders, then a street at night. The clock is the one of HoamatSky, so start it with -Together
	Then(18, [this] { GoTo(-4060, 16950, 10, 6, false); });
	Then(2, [this]
	{
		Middle = GroundAt(Middle);
		TArray<FHoamatTrafficVehicle> All;
		Traffic().GetVehicles(Middle, 90000, All);
		const FHoamatTrafficVehicle* Bike = nullptr;
		int32 Count = 0;
		for (const FHoamatTrafficVehicle& V : All)
		{
			if (V.bParked && (V.Kind == TEXT("Motorcycle") || V.Kind == TEXT("Scooter")))
			{
				++Count;
				Bike = !Bike || FVector::DistSquared(V.Transform.GetLocation(), Middle) < FVector::DistSquared(Bike->Transform.GetLocation(), Middle) ? &V : Bike;
			}
		}
		int32 Bikes = 0, Riders = 0;
		for (TActorIterator<AHoamatTrafficActor> It(GetWorld()); It; ++It)
		{
			Riders += It->RidersOnParked(Bikes);
		}
		Say(FString::Printf(TEXT("%s %d two-wheelers parked, %d drawn, %d riders drawn on them"), Bike && Bikes > 0 && Riders == 0 ? TEXT("OK") : TEXT("FAIL"), Count, Bikes, Riders));
		if (Bike)
		{
			const FTransform& At = Bike->Transform;
			Look(At.TransformPosition(FVector(330, 330, 210)), At.TransformPosition(FVector(0, 0, 70)));
		}
	});
	Then(1, [this] { Shot(TEXT("parked-two-wheeler")); });
	Then(25, [this]
	{
		GEngine->Exec(GetWorld(), TEXT("Hoamat.Sky.Time 2026-06-15T22:40"));
		GEngine->Exec(GetWorld(), TEXT("Hoamat.Sky.Weather Clear"));
		Look(Middle + FVector(-1600, -500, 350), Middle + FVector(3000, 0, 100));
	});
	Then(1, [this] { Shot(TEXT("night-street")); });
	for (const bool bFront : { true, false })
	{
		Then(.4f, [this, bFront]
		{
			FHoamatTrafficVehicle V;
			if (!Nearest(true, 300, V))
			{
				Say(TEXT("FAIL nobody drives at night"));
				return;
			}
			const FTransform& At = V.Transform;
			Look(At.TransformPosition(FVector(bFront ? 1400 + V.Speed * .4f : -900, bFront ? 350 : 250, 230)), At.TransformPosition(FVector(V.Speed * .4f, 0, 60)));
			Say(FString::Printf(TEXT("at night: %s %s %.0f km/h"), *V.Kind.ToString(), *V.Model.ToString(), V.Speed * .036));
		});
		Then(2, [this, bFront] { Shot(bFront ? TEXT("night-front") : TEXT("night-behind")); });
	}
	Then(1, [this] { Measure(TEXT("at night")); Say(TEXT("done")); });
	Then(0, [] { FPlatformMisc::RequestExit(false); });
}

bool UHoamatTrafficTour::Nearest(bool bMoving, float MinSpeed, FHoamatTrafficVehicle& Out) const
{
	TArray<FHoamatTrafficVehicle> All;
	Traffic().GetVehicles(Middle, 40000, All);
	double Best = 1e18;
	for (const FHoamatTrafficVehicle& V : All)
	{
		const double Distance = FVector::DistSquared2D(V.Transform.GetLocation(), Middle);
		if (Distance < Best && !V.Actor.IsValid() && (bMoving ? V.bHasDriver && V.Speed >= MinSpeed : V.bParked))
		{
			Best = Distance;
			Out = V;
		}
	}
	return Best < 1e17;
}

void UHoamatTrafficTour::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	FParse::Value(FCommandLine::Get(), TEXT("HoamatTrafficTour="), Folder);
	Camera = World.SpawnActor<ACameraActor>();
	Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
	Camera->GetCameraComponent()->SetFieldOfView(70);

	Then(3, [this]
	{
		if (!Traffic().IsRunning())
		{
			Say(TEXT("FAIL no traffic in this map"));
			FPlatformMisc::RequestExit(false);
			return;
		}
		GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
		Traffic().OnReport.AddWeakLambda(this, [this](const FHoamatTrafficReport& R)
		{
			++Reports.FindOrAdd(uint8(R.Event));
			if (R.Event != EHoamatTrafficEvent::Horn)
			{
				Say(FString::Printf(TEXT("report %s %s %.0f km/h at %.0f %.0f"), *UEnum::GetValueAsString(R.Event), *R.Kind.ToString(), R.Strength, R.Place.X / 100, R.Place.Y / 100));
			}
		});
	});

	struct FPlace { const TCHAR* Name; float X, Y, Hour; int32 Month; bool bWeekend; };
	static const FPlace Places[] = {
		{ TEXT("auer-17h"), -4060, 16950, 17, 6, false },
		{ TEXT("montan-17h-harvest"), -3560, 18450, 17, 9, false },
		{ TEXT("auer-20h"), -4060, 16950, 20, 6, false },
	};
	int32 Part = 0;
	FParse::Value(FCommandLine::Get(), TEXT("HoamatTrafficTourPart="), Part);
	if (Part == 3)
	{
		Light();
		return;
	}
	if (Part == 4)
	{
		Evening();
		return;
	}
	for (const FPlace& P : Places)
	{
		if (Part == 2)
		{
			break;
		}
		const FString Name = P.Name;
		Then(16, [this, P] { GoTo(P.X, P.Y, P.Hour, P.Month, P.bWeekend); });
		Then(15, [this]
		{
			Middle = GroundAt(Middle);
			Look(Middle + FVector(-3500, -3000, 3000), Middle);
			Traffic().ResetStats();
			GpuSum = FrameSum = FrameCount = 0;
		});
		Then(1, [this, Name] { Shot(Name + TEXT("-above")); });
		Then(.3f, [this, Name]
		{
			Measure(Name);
			FHoamatTrafficVehicle V;
			if (Nearest(true, 400, V))
			{
				const FTransform& At = V.Transform;
				Look(At.TransformPosition(FVector(V.Speed * .1 + 650, 420, 190)), At.TransformPosition(FVector(V.Speed * .1, 0, 70)));
				Say(FString::Printf(TEXT("nearest driving: %s %s %.0f km/h"), *V.Kind.ToString(), *V.Model.ToString(), V.Speed * .036));
			}
		});
		Then(1, [this, Name] { Shot(Name + TEXT("-driving")); });
		Then(1, [this, Name]
		{
			TArray<FHoamatTrafficPerson> All;
			Traffic().GetPersons(Middle, 30000, All);
			All.Sort([this](const FHoamatTrafficPerson& A, const FHoamatTrafficPerson& B)
			{
				return FVector::DistSquared(A.Transform.GetLocation(), Middle) < FVector::DistSquared(B.Transform.GetLocation(), Middle);
			});
			if (All.Num() > 0)
			{
				const FTransform& At = All[0].Transform;
				Look(At.TransformPosition(FVector(420, 180, 165)), At.TransformPosition(FVector(0, 0, 95)));
			}
		});
		Then(1, [this, Name] { Shot(Name + TEXT("-person")); });
		for (const bool bMoving : { false, true })
		{
			Then(.3f, [this, bMoving]
			{
				FHoamatTrafficVehicle V;
				if (Nearest(bMoving, 300, V))
				{
					const FTransform& At = V.Transform;
					Look(At.TransformPosition(FVector(-620 + V.Speed * .1, -330, 170)), At.TransformPosition(FVector(V.Speed * .1, 0, 60)));
				}
			});
			Then(1, [this, Name, bMoving] { Shot(Name + (bMoving ? TEXT("-behind") : TEXT("-parked"))); });
		}
	}

	// as many as there may be, in the middle of both villages
	for (int32 i = 0; i < 2 && Part != 2; ++i)
	{
		const FPlace P = Places[i];
		Then(16, [this, P]
		{
			Traffic().SetFull(true);
			GoTo(P.X, P.Y, P.Hour, P.Month, P.bWeekend);
		});
		Then(15, [this]
		{
			Middle = GroundAt(Middle);
			Look(Middle + FVector(-3500, -3000, 3000), Middle);
			Traffic().ResetStats();
			GpuSum = FrameSum = FrameCount = 0;
		});
		Then(1, [this, P] { Measure(FString(P.Name) + TEXT(" full")); Shot(FString(P.Name) + TEXT("-full")); });
	}
	Then(0, [this] { Traffic().SetFull(false); });

	if (Part == 1)
	{
		Then(1, [this] { Say(TEXT("done")); });
		Then(0, [] { FPlatformMisc::RequestExit(false); });
		return;
	}

	// a bus on its way and a fire engine that is called
	Then(16, [this] { GoTo(-4060, 16950, 17, 6, false); });
	Then(90, [this] { Middle = GroundAt(Middle); }, [this]
	{
		TArray<FHoamatTrafficVehicle> All;
		Traffic().GetVehicles(Middle, 150000, All);
		return All.ContainsByPredicate([](const FHoamatTrafficVehicle& V) { return V.Kind == TEXT("Bus") && V.Speed > 300; });
	});
	Then(.3f, [this]
	{
		TArray<FHoamatTrafficVehicle> All;
		Traffic().GetVehicles(Middle, 150000, All);
		const FHoamatTrafficVehicle* Bus = All.FindByPredicate([](const FHoamatTrafficVehicle& V) { return V.Kind == TEXT("Bus") && V.Speed > 300; });
		Say(FString::Printf(TEXT("%s bus: %.0f km/h"), Bus ? TEXT("OK") : TEXT("FAIL"), Bus ? Bus->Speed * .036 : 0));
		if (Bus)
		{
			const FTransform& At = Bus->Transform;
			Look(At.TransformPosition(FVector(Bus->Speed * .3 + 1300, 650, 280)), At.TransformPosition(FVector(Bus->Speed * .3, 0, 140)));
		}
	});
	Then(1, [this] { Shot(TEXT("bus")); });
	Then(1, [this]
	{
		FHoamatUnitOrder Order;
		Order.Kind = TEXT("FireEngine");
		Order.Place = Middle;
		Unit = Traffic().SendUnit(Order);
	});
	Then(240, [this] {}, [this]
	{
		const EHoamatUnitState State = Traffic().GetUnit(Unit).State;
		return State == EHoamatUnitState::There || State == EHoamatUnitState::Lost;
	});
	Then(1, [this]
	{
		const FHoamatUnitStatus S = Traffic().GetUnit(Unit);
		Say(FString::Printf(TEXT("%s fire engine: state %d, %.0f m away"), S.State == EHoamatUnitState::There ? TEXT("OK") : TEXT("FAIL"), int32(S.State), FVector::Dist2D(S.Vehicle.Transform.GetLocation(), Middle) / 100));
		const FTransform& At = S.Vehicle.Transform;
		Look(At.TransformPosition(FVector(1100, 650, 320)), At.TransformPosition(FVector(0, 0, 130)));
	});
	Then(1, [this] { Shot(TEXT("fire-engine")); Traffic().DismissUnit(Unit); });

	// somebody drives into the traffic: a real one stands in the way, the next one comes with speed
	Then(20, [this] { GoTo(-4060, 16950, 17, 6, false); });
	Then(1, [this] { Middle = GroundAt(Middle); });
	Then(1, [this]
	{
		FHoamatTrafficVehicle V;
		APawn* Pawn = GetWorld()->GetFirstPlayerController()->GetPawn();
		if (!Nearest(true, 500, V) || !Pawn)
		{
			Say(TEXT("FAIL nobody to crash into"));
			return;
		}
		Chosen = V.Id;
		Lowest = Highest = V.Transform.GetLocation().Z - GroundAt(V.Transform.GetLocation()).Z;
		const FTransform& At = V.Transform;
		const FRotator Facing(0, At.Rotator().Yaw + 180, 0);
		const FVector From = At.TransformPosition(FVector(V.Size.X / 2 + V.Speed + 900, 0, 0));
		Pawn->SetActorLocationAndRotation(GroundAt(From) + FVector(0, 0, 100), Facing, false, nullptr, ETeleportType::ResetPhysics);
		Pawn->SetActorHiddenInGame(false);
		Pawn->SetActorEnableCollision(true);
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Pawn->GetRootComponent()))
		{
			Root->SetSimulatePhysics(true);
			Root->SetPhysicsLinearVelocity(Facing.Vector() * 1400);
		}
		Look(At.TransformPosition(FVector(500, 1100, 500)), At.TransformPosition(FVector(500, 0, 60)));
		Say(FString::Printf(TEXT("crash into %s %s at %.0f km/h"), *V.Kind.ToString(), *V.Model.ToString(), V.Speed * .036));
	});
	Then(15, [this] { Shot(TEXT("crash")); }, [this]
	{
		// how high it is thrown, over the ground: it may drive on along a slope
		TArray<FHoamatTrafficVehicle> All;
		Traffic().GetVehicles(Middle, 30000, All);
		for (const FHoamatTrafficVehicle& V : All)
		{
			if (V.Id == Chosen)
			{
				const double Height = V.Transform.GetLocation().Z - GroundAt(V.Transform.GetLocation()).Z;
				Lowest = FMath::Min(Lowest, Height);
				Highest = FMath::Max(Highest, Height);
			}
		}
		return false;
	});
	Then(2, [this]
	{
		APawn* Pawn = GetWorld()->GetFirstPlayerController()->GetPawn();
		TArray<FHoamatTrafficVehicle> All;
		Traffic().GetVehicles(Pawn->GetActorLocation(), 6000, All);
		for (const FHoamatTrafficVehicle& V : All)
		{
			Say(FString::Printf(TEXT("near the crash: %s %.0f km/h driver %d real %d%s"), *V.Kind.ToString(), V.Speed * .036, V.bHasDriver, V.Actor.IsValid(), V.Id == Chosen ? TEXT(" <- the one that was hit") : TEXT("")));
		}
		Say(FString::Printf(TEXT("%s crash reports %d"), Reports.FindRef(uint8(EHoamatTrafficEvent::Crash)) > 0 ? TEXT("OK") : TEXT("FAIL"), Reports.FindRef(uint8(EHoamatTrafficEvent::Crash))));
		Say(FString::Printf(TEXT("%s the one that was hit moved %.0f cm up and down"), Highest - Lowest < 60 ? TEXT("OK") : TEXT("FAIL"), Highest - Lowest));
		Shot(TEXT("crash-later"));
	});

	// panic, then the police come
	Then(4, [this]
	{
		Middle = GetWorld()->GetFirstPlayerController()->GetPawn()->GetActorLocation();
		Look(Middle + FVector(-2200, -1800, 1500), Middle);
		Traffic().Frighten(Middle, 8000, 1);
		FHoamatUnitOrder Order;
		Order.Target = GetWorld()->GetFirstPlayerController()->GetPawn();
		Unit = Traffic().SendUnit(Order);
	});
	Then(120, [this] { Shot(TEXT("panic")); }, [this]
	{
		const EHoamatUnitState State = Traffic().GetUnit(Unit).State;
		return State == EHoamatUnitState::There || State == EHoamatUnitState::Lost;
	});
	Then(1, [this]
	{
		const FHoamatUnitStatus S = Traffic().GetUnit(Unit);
		Say(FString::Printf(TEXT("%s police: state %d, %.0f m away"), S.State == EHoamatUnitState::There ? TEXT("OK") : TEXT("FAIL"), int32(S.State), FVector::Dist(S.Vehicle.Transform.GetLocation(), Middle) / 100));
		const FTransform& At = S.Vehicle.Transform;
		Look(At.TransformPosition(FVector(800, 500, 300)), At.TransformPosition(FVector(0, 0, 80)));
	});
	Then(1, [this] { Shot(TEXT("police")); });

	// a road block
	Then(4, [this]
	{
		FHoamatRoadSpot Spot;
		// the road may end one way
		const bool bFound = Traffic().FindRoadAhead(Middle, FVector(100, 0, 0), 5000, 20000, Spot)
			|| Traffic().FindRoadAhead(Middle, FVector(-100, 0, 0), 5000, 20000, Spot);
		const FTransform& At = Spot.Transform;
		const int32 Block = bFound ? Traffic().PlaceVehicle(TEXT("PoliceCity"), FTransform(FRotator(0, At.Rotator().Yaw + 80, 0), At.GetLocation())) : 0;
		Say(FString::Printf(TEXT("%s road block: %.0f m ahead, road %.1f m wide, at the place asked for %.1f m"), Block ? TEXT("OK") : TEXT("FAIL"), Spot.Distance / 100, Spot.Width / 100, Traffic().RoadWidth(Middle) / 100));
		Traffic().CloseRoad(At.GetLocation(), 400, true);
		Look(At.TransformPosition(FVector(-1100, 500, 380)), At.TransformPosition(FVector(0, 0, 60)));
	});
	Then(1, [this] { Shot(TEXT("road-block")); });

	// one trip on foot
	Then(60, [this]
	{
		TArray<FHoamatTrafficPerson> All;
		Traffic().GetPersons(Middle, 20000, All);
		FHoamatTrip Trip;
		Trip.Person = TEXT("tour");
		Trip.Mode = EHoamatTravelMode::Walk;
		Trip.From = All.Num() > 0 ? All[0].Transform.GetLocation() : Middle;
		Trip.To = All.Num() > 1 ? All.Last().Transform.GetLocation() : Middle + FVector(5000, 0, 0);
		const float Expected = Traffic().EstimateTrip(Trip);
		Say(FString::Printf(TEXT("%s trip of %.0f m, expected %.0f s"), Traffic().StartTrip(Trip) ? TEXT("OK") : TEXT("FAIL"), FVector::Dist2D(Trip.From, Trip.To) / 100, Expected));
	}, [this] { return Traffic().GetTrip(TEXT("tour")).State == EHoamatTravelState::Arrived; });
	Then(1, [this]
	{
		const FHoamatTripStatus S = Traffic().GetTrip(TEXT("tour"));
		Say(FString::Printf(TEXT("trip: %s, %.0f s left"), *UEnum::GetValueAsString(S.State), S.SecondsLeft));
		Say(TEXT("done"));
	});
	Then(0, [] { FPlatformMisc::RequestExit(false); });
}

void UHoamatTrafficTour::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	FrameSum += DeltaTime;
	++FrameCount;
	GpuSum += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	Waited -= DeltaTime;
	if (Next > 0 && Waited > 0 && Steps[Next - 1].Until && Steps[Next - 1].Until())
	{
		Waited = 0;
	}
	if (Waited <= 0 && Steps.IsValidIndex(Next))
	{
		Waited = Steps[Next].Wait;
		Steps[Next++].Do();
	}
}
