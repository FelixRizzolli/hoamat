#include "HoamatTrafficSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatTrafficActor.h"
#include "HoamatTrafficBox.h"
#include "HoamatTrafficSettings.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Tasks/Task.h"

using namespace HoamatTraffic;

DECLARE_STATS_GROUP(TEXT("HoamatTraffic"), STATGROUP_HoamatTraffic, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("Simulation"), STAT_HoamatTrafficSim, STATGROUP_HoamatTraffic);
DECLARE_CYCLE_STAT(TEXT("Drawing"), STAT_HoamatTrafficDraw, STATGROUP_HoamatTraffic);

namespace
{
	constexpr float PhysicsReach = 150;			// metres around the player in which crashes get real physics
	const FName IgnoreTag(TEXT("HoamatTrafficIgnore"));

	FVector3f ToSim(const FVector& P) { return FVector3f(P / 100); }
	FVector ToWorld(const FVector3f& P) { return FVector(P) * 100; }
	FVector2f Flat(const FVector3f& P) { return FVector2f(P.X, P.Y); }
	FVector2f DirOf(float Yaw) { return FVector2f(FMath::Cos(Yaw), FMath::Sin(Yaw)); }

	bool IsUsed(const FVehicle& V) { return V.State != EDrive::Free; }
	bool IsUsed(const FWalker& W) { return W.State != EWalk::Free; }

	/** Calls a function with one bool or number that a vehicle class may have, whichever version of it this is */
	void CallIfThere(AActor* Actor, const TCHAR* Name, bool bValue)
	{
		if (UFunction* Function = Actor->FindFunction(Name))
		{
			struct { bool bOn; uint8 Pad[15] = {}; } Parms{ bValue };
			if (Function->ParmsSize <= int32(sizeof(Parms)))
			{
				Actor->ProcessEvent(Function, &Parms);
			}
		}
	}
}

/**
 * The simulation works on another thread while the frame is drawn. Whoever touches it from the game thread waits
 * for the step that is running, which happens by itself here.
 */
class FHoamatTrafficSim
{
public:
	~FHoamatTrafficSim() { Wait(); }
	void Make(const FNetwork& Net, const FSettings& Set, int32 Seed) { Sim = MakeUnique<FSim>(Net, Set, Seed); }
	FSim* operator->() const
	{
		Wait();
		return Sim.Get();
	}
	void Launch()
	{
		Wait();
		Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Raw = Sim.Get()] { Raw->Tick(); }, UE::Tasks::ETaskPriority::High);
	}

private:
	void Wait() const
	{
		if (Task.IsValid())
		{
			Task.Wait();
			Task = {};
		}
	}
	TUniquePtr<FSim> Sim;
	mutable UE::Tasks::FTask Task;
};

struct FHoamatTrafficImpl
{
	UHoamatTrafficSubsystem& Owner;
	UWorld& World;
	FNetwork Net;
	FSettings Set;
	TMap<FTableJob*, UE::Tasks::FTask> Tasks;
	FHoamatTrafficSim Sim;
	IHoamatTrafficBodies* Bodies = nullptr;
	FHoamatTrafficConditions Conditions;

	struct FWatched
	{
		TWeakObjectPtr<AActor> Actor;
		FBox Box = FBox(ForceInit);			// in the space of the actor, cm
		bool bPerson = false;
		bool bAdded = false;				// by AddObstacle
	};
	TArray<FWatched> Watched;
	float NextLook = 0;

	/** A vehicle that has become a real one */
	struct FReal
	{
		TWeakObjectPtr<AActor> Actor;
		int32 Index = INDEX_NONE;
		uint32 Id = 0;
		float Age = 0, Still = 0;
		float Crash = 0;					// km/h, the hardest one so far
		FVector Velocity = FVector::ZeroVector;
		bool bOut = false;					// the driver is out
		bool bBox = false;
	};
	TArray<FReal> Reals;

	struct FTrip
	{
		enum class EPart : uint8 { Prepare, Wait, Walk, Drive };
		FHoamatTrip Trip;
		EHoamatTravelState State = EHoamatTravelState::None;
		EPart Part = EPart::Prepare;
		float Start = 0;					// seconds until it is time to go
		float Length = 0;
		bool bHeld = false, bDrive = false;
		TArray<int32> Route;
		int32 FromWay = INDEX_NONE, ToWay = INDEX_NONE;
		float FromS = 0, ToS = 0;
		int32 Goal = INDEX_NONE, Lane = INDEX_NONE, Kind = 0;
		float LaneS = 0;
		int32 Walker = INDEX_NONE, Vehicle = INDEX_NONE;
		uint32 Id = 0;
		float Stood = 0;
		double Ended = 0;
		FHoamatTripStatus Last;
	};
	TMap<FName, FTrip> Trips;
	TMap<uint32, FName> Names;				// of travelling persons, by the id of the walker

	struct FUnit
	{
		FHoamatUnitOrder Order;
		EHoamatUnitState State = EHoamatUnitState::Starting;
		int32 Kind = 0;
		int32 Goal = INDEX_NONE, NextGoal = INDEX_NONE;
		int32 Vehicle = INDEX_NONE;
		uint32 Id = 0;
		float NextLook = 0, Stood = 0;
		int32 Tries = 0;
		/** Seconds until the next try to put it on the road */
		float NextTry = 0;
	};
	TMap<int32, FUnit> Units;
	int32 LastUnit = 0;

	TMap<uint32, uint8> Hooting;
	TSet<uint64> Touching;
	TMap<uint32, bool> Bodied;				// persons that Bodies show
	TArray<FVector4> Closed;
	TArray<float> OldYaw;

	double Accumulated = 0;
	bool bAhead = false;					// the next step is calculated, or is being calculated
	/** Between which places something is drawn, while the simulation is a step further */
	struct FShown
	{
		uint32 Id = 0;
		FPose From, To;
	};
	TArray<FShown> ShownVehicles, ShownWalkers;
	bool bFilled = false;
	FVector3f LastCentre = FVector3f::ZeroVector;
	FVector LastLook = FVector::ZeroVector;
	FVector Eye = FVector::ZeroVector;

	// statistics
	double SumSim = 0, SumDraw = 0, Worst = 0;
	int64 Frames = 0;
	TArray<float> Times;					// of the last frames, ms

	FHoamatTrafficImpl(UHoamatTrafficSubsystem& InOwner, UWorld& InWorld) : Owner(InOwner), World(InWorld) {}

	~FHoamatTrafficImpl()
	{
		Sim->Hits.Reset();		// waits for a running step, which may still start jobs
		for (auto& Pair : Tasks)
		{
			Pair.Value.Wait();
		}
	}

	bool Start(const FString& Name)
	{
		FString Error;
		TMap<FString, FString> Maps;
		if (!ReadSettings(Set, Maps, Error) || !ReadNetwork(Name, Net, Error))
		{
			UE_LOG(LogTemp, Warning, TEXT("Traffic: %s"), *Error);
			return false;
		}
		Set.bFull = FParse::Param(FCommandLine::Get(), TEXT("HoamatTrafficFull"));
		int32 Seed = 1;
		FParse::Value(FCommandLine::Get(), TEXT("HoamatTrafficSeed="), Seed);
		Sim.Make(Net, Set, Seed);
		Sim->StartJob = [this](const TSharedPtr<FTableJob>& Job)
		{
			Tasks.Add(Job.Get(), UE::Tasks::Launch(UE_SOURCE_LOCATION, [Job] { Job->Run(); }, UE::Tasks::ETaskPriority::BackgroundNormal));
		};
		Sim->FinishJob = [this](FTableJob& Job)
		{
			UE::Tasks::FTask Task;
			if (Tasks.RemoveAndCopyValue(&Job, Task))
			{
				Task.Wait();
			}
		};
		SetConditions();
		UE_LOG(LogTemp, Display, TEXT("Traffic: %s with %d lanes, %d ways"), *Name, Net.Lanes.Num(), Net.Ways.Num());
		return true;
	}

	void SetConditions()
	{
		Sim->Now.Hour = FMath::Fmod(FMath::Max(Conditions.Hour, 0.f), 24.f);
		Sim->Now.Month = FMath::Clamp(Conditions.Month, 1, 12) - 1;
		Sim->Now.bWeekend = Conditions.bWeekend;
		Sim->Now.Wet = FMath::Clamp(Conditions.Wet, 0.f, 1.f);
	}

	void Report(FHoamatTrafficReport Report)
	{
		Owner.OnReport.Broadcast(Report);
	}

	FHoamatTrafficReport About(EHoamatTrafficEvent Event, int32 Vehicle, float Strength = 0)
	{
		FHoamatTrafficReport Out;
		Out.Event = Event;
		Out.Strength = Strength;
		if (Vehicle != INDEX_NONE)
		{
			const FVehicle& V = Sim->Vehicles[Vehicle];
			Out.VehicleId = int32(V.Id);
			Out.Kind = Set.Kinds[V.Kind].Name;
			Out.Place = ToWorld(V.Pose.P);
		}
		return Out;
	}

	int32 FindKind(FName Name) const
	{
		return Set.Kinds.IndexOfByPredicate([&](const FKind& Kind) { return Kind.Name == Name; });
	}

	int32 FindVehicle(uint32 Id) const
	{
		return Sim->Vehicles.IndexOfByPredicate([&](const FVehicle& V) { return V.Id == Id && IsUsed(V); });
	}

	int32 FindWalker(uint32 Id) const
	{
		return Sim->Walkers.IndexOfByPredicate([&](const FWalker& W) { return W.Id == Id && IsUsed(W); });
	}

	FReal* RealOf(int32 Vehicle)
	{
		return Reals.FindByPredicate([&](const FReal& R) { return R.Index == Vehicle; });
	}

	// ---- things that the traffic has to mind ---------------------------------------------------------

	void Watch(AActor* Actor, bool bAdded)
	{
		if (!Actor || Actor == Owner.Drawn || Actor->ActorHasTag(IgnoreTag))
		{
			return;
		}
		for (FWatched& W : Watched)
		{
			if (W.Actor == Actor)
			{
				W.bAdded |= bAdded;
				return;
			}
		}
		if (Reals.ContainsByPredicate([&](const FReal& R) { return R.Actor == Actor; }))
		{
			return;
		}
		FWatched W;
		W.Actor = Actor;
		W.bAdded = bAdded;
		W.bPerson = Actor->IsA<ACharacter>();
		// what is solid; without that everything that is seen
		const FTransform ToActor = Actor->GetActorTransform().Inverse();
		for (const bool bSolid : { true, false })
		{
			Actor->ForEachComponent<UPrimitiveComponent>(false, [&](const UPrimitiveComponent* Component)
			{
				if (Component->IsRegistered() && (!bSolid || Component->IsCollisionEnabled()))
				{
					W.Box += Component->CalcBounds(Component->GetComponentTransform() * ToActor).GetBox();
				}
			});
			if (W.Box.IsValid)
			{
				break;
			}
		}
		if (!W.Box.IsValid || W.Box.GetSize().GetMax() > 2500)
		{
			return;
		}
		W.bPerson |= !bAdded && FMath::Max(W.Box.GetSize().X, W.Box.GetSize().Y) < 130 && W.Box.GetSize().Z > 120;
		Watched.Add(W);
	}

	void LookAround(float DeltaTime)
	{
		NextLook -= DeltaTime;
		if (NextLook <= 0 || FVector::DistSquared2D(LastLook, Eye) > FMath::Square(3000.))
		{
			NextLook = .5f;
			LastLook = Eye;
			for (TActorIterator<APawn> It(&World); It; ++It)
			{
				if (FVector::DistSquared2D(It->GetActorLocation(), Eye) < FMath::Square(60000.) && !It->IsHidden())
				{
					Watch(*It, false);
				}
			}
			Watched.RemoveAll([&](const FWatched& W)
			{
				const AActor* Actor = W.Actor.Get();
				return !Actor || (!W.bAdded && (Actor->IsHidden() || FVector::DistSquared2D(Actor->GetActorLocation(), Eye) > FMath::Square(65000.)));
			});
		}
		Sim->Obstacles.Reset();
		for (int32 i = 0; i < Watched.Num(); ++i)
		{
			const AActor* Actor = Watched[i].Actor.Get();
			if (!Actor || !Actor->GetActorEnableCollision())
			{
				continue;		// for example somebody who sits in a vehicle
			}
			const FTransform& At = Actor->GetActorTransform();
			FObstacle O;
			O.Id = uint32(i + 1);
			const FVector Velocity = Actor->GetVelocity() / 100;
			O.Velocity = FVector2f(float(Velocity.X), float(Velocity.Y));
			FVector Foot = At.TransformPosition(FVector(Watched[i].Box.GetCenter().X, Watched[i].Box.GetCenter().Y, 0));
			Foot.Z += Watched[i].Box.Min.Z;
			O.P = ToSim(Foot);
			O.Yaw = FMath::DegreesToRadians(float(At.Rotator().Yaw));
			O.HalfLength = float(Watched[i].Box.GetExtent().X) / 100;
			O.HalfWidth = float(Watched[i].Box.GetExtent().Y) / 100;
			O.Kind = Watched[i].bPerson ? FObstacle::EKind::Person : Actor->IsA<APawn>() ? FObstacle::EKind::Vehicle : FObstacle::EKind::Thing;
			Sim->Obstacles.Add(O);
		}
	}

	/** Traffic is solid only near the player, so a vehicle of the game can be put where one of the traffic stands. That one goes
	 *  before it becomes solid too, or it would throw the other one over. */
	void GiveWay()
	{
		for (const FObstacle& O : Sim->Obstacles)
		{
			if (O.Kind == FObstacle::EKind::Person || O.Velocity.SizeSquared() > 1)
			{
				continue;
			}
			for (int32 i = 0; i < Sim->Vehicles.Num(); ++i)
			{
				const FVehicle& V = Sim->Vehicles[i];
				if (!IsUsed(V) || V.State == EDrive::Away || V.bGhost || V.bKeep || FMath::Abs(V.Pose.P.Z - O.P.Z) > 3 || Owner.Drawn->HasCollision(i))
				{
					continue;
				}
				const FKind& Kind = Set.Kinds[V.Kind];
				if (Touch(Flat(O.P), DirOf(O.Yaw), O.HalfLength, O.HalfWidth, Flat(V.Pose.P), DirOf(V.Pose.Yaw), Kind.Length / 2, Kind.Width / 2))
				{
					UE_LOG(LogTemp, Display, TEXT("Traffic: %s goes, %s stands in the same place at %.0f %.0f"), *Kind.Name.ToString(), *GetNameSafe(ActorOf(O.Id)), O.P.X, O.P.Y);
					Sim->RemoveVehicle(i);
				}
			}
		}
	}

	AActor* ActorOf(uint32 Obstacle) const
	{
		return Watched.IsValidIndex(int32(Obstacle) - 1) ? Watched[Obstacle - 1].Actor.Get() : nullptr;
	}

	/** Somebody drives into the traffic or into people. Before the sim step, so that nothing goes through anything. */
	void MeetPlayer()
	{
		for (const FObstacle& O : Sim->Obstacles)
		{
			const float Speed = O.Velocity.Size();
			if (O.Kind != FObstacle::EKind::Vehicle || Speed < 1.f)
			{
				continue;
			}
			const FVector2f Dir = DirOf(O.Yaw);
			for (int32 i = 0; i < Sim->Vehicles.Num(); ++i)
			{
				const FVehicle& V = Sim->Vehicles[i];
				if (!IsUsed(V) || V.State == EDrive::Away || V.bGhost || FMath::Abs(V.Pose.P.Z - O.P.Z) > 3 || (Flat(V.Pose.P) - Flat(O.P)).SizeSquared() > 900)
				{
					continue;
				}
				const FKind& Kind = Set.Kinds[V.Kind];
				const FVector2f VDir = DirOf(V.Pose.Yaw);
				bool bMeets = false;
				for (float T = 0; T < .21f && !bMeets; T += .05f)
				{
					bMeets = Touch(Flat(O.P) + O.Velocity * T, Dir, O.HalfLength + .1f, O.HalfWidth + .1f,
						Flat(V.Pose.P) + VDir * (V.Speed * T), VDir, Kind.Length / 2, Kind.Width / 2);
				}
				if (bMeets)
				{
					MakeReal(i);
				}
			}
			for (int32 i = 0; i < Sim->Walkers.Num(); ++i)
			{
				FWalker& W = Sim->Walkers[i];
				if (!IsUsed(W) || W.State == EWalk::Down || W.bGhost || FMath::Abs(W.Pose.P.Z - O.P.Z) > 3)
				{
					continue;
				}
				const FVector2f D = Flat(W.Pose.P) - Flat(O.P);
				const FVector2f Way = O.Velocity * (1 / Speed);
				const float Ahead = D.X * Way.X + D.Y * Way.Y, Across = D.Y * Way.X - D.X * Way.Y;
				if (FMath::Abs(Across) > O.HalfWidth + 1 || Ahead < 0 || Ahead > Speed * 1.2f + O.HalfLength + 1)
				{
					continue;
				}
				if (Speed > 2.5f && Ahead < O.HalfLength + .3f && FMath::Abs(Across) < O.HalfWidth + .25f)
				{
					Hurt(i, Speed * 3.6f, ActorOf(O.Id), INDEX_NONE);
				}
				else if (Speed > 3)
				{
					// jumps aside
					W.State = EWalk::Fleeing;
					W.Fear = Flat(O.P);
					W.Timer = FMath::Max(W.Timer, 2.5f);
					const FVector2f Side(-Way.Y, Way.X);
					const float Step_ = FSim::Step * 3.2f * (Across >= 0 ? 1.f : -1.f);
					W.Pose.P += FVector3f(Side.X * Step_, Side.Y * Step_, 0);
				}
			}
		}
	}

	void Hurt(int32 Walker, float Strength, AActor* By, int32 Vehicle)
	{
		FWalker& W = Sim->Walkers[Walker];
		const FName* Name = Names.Find(W.Id);
		FHoamatTrafficReport R = About(EHoamatTrafficEvent::PersonHit, Vehicle, Strength);
		R.Place = ToWorld(W.Pose.P);
		R.PersonId = int32(W.Id);
		R.Actor = By;
		if (Name)
		{
			R.Kind = *Name;
			if (Owner.CanBeHurt && !Owner.CanBeHurt(*Name))
			{
				// children run home, whatever happens
				W.State = EWalk::Fleeing;
				W.Fear = Flat(W.Pose.P);
				W.Timer = 10;
				return;
			}
		}
		Sim->KnockDown(Walker, 5 + Strength * .3f);
		if (Name)
		{
			End(*Name, EHoamatTravelState::Interrupted);
		}
		Report(R);
		Sim->Frighten(W.Pose.P, 25, .3f);
	}

	// ---- real vehicles -------------------------------------------------------------------------------

	AActor* MakeReal(int32 Index)
	{
		if (FReal* Old = RealOf(Index))
		{
			return Old->Actor.Get();
		}
		FVehicle& V = Sim->Vehicles[Index];
		const FHoamatTrafficModel& Model = Owner.Drawn->GetModel(Owner.Drawn->ModelFor(Set.Kinds[V.Kind].Name, V.Look));
		const FRotator Facing(FMath::RadiansToDegrees(V.Pose.Pitch), FMath::RadiansToDegrees(V.Pose.Yaw), 0);
		const FVector Ground = ToWorld(V.Pose.P) + FVector(0, 0, Owner.Drawn->LiftOf(false, Index) + 4);
		const FVector Velocity = Facing.Vector() * V.Speed * 100;
		Owner.Drawn->RemoveCollision(Index);
		FReal Real;
		if (!Model.Real.IsEmpty())
		{
			// the vehicle class is known by name only, so that both modules can change without each other
			static const TCHAR* ClassName = TEXT("/Script/HoamatVehicles.HoamatVehicle");
			UClass* Class = LoadClass<AActor>(nullptr, ClassName);
			const FObjectProperty* Data = Class ? FindFProperty<FObjectProperty>(Class, TEXT("Data")) : nullptr;
			UObject* Asset = Data ? LoadObject<UObject>(nullptr, *Model.Real) : nullptr;
			if (Asset && Asset->IsA(Data->PropertyClass))
			{
				FVector Centre(0, 0, 85);
				if (const FStructProperty* Box = FindFProperty<FStructProperty>(Asset->GetClass(), TEXT("BoxCentre")))
				{
					Centre = *Box->ContainerPtrToValuePtr<FVector>(Asset);
				}
				const FTransform At(Facing, Ground + Facing.RotateVector(Centre));
				if (AActor* Actor = World.SpawnActorDeferred<AActor>(Class, At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
				{
					Data->SetObjectPropertyValue_InContainer(Actor, Asset);
					Actor->Tags.Add(TEXT("HoamatTraffic"));
					Actor->FinishSpawning(At);
					Real.Actor = Actor;
				}
			}
		}
		if (!Real.Actor.IsValid())
		{
			const FTransform At(Facing, Ground + FVector(0, 0, Model.Box.Z / 2));
			AHoamatTrafficBox* Box = World.SpawnActor<AHoamatTrafficBox>(AHoamatTrafficBox::StaticClass(), At);
			if (!Box)
			{
				return nullptr;
			}
			Box->SetUp(Model.Box);
			Real.Actor = Box;
			Real.bBox = true;
		}
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Real.Actor->GetRootComponent()))
		{
			Root->SetPhysicsLinearVelocity(Velocity);
		}
		CallIfThere(Real.Actor.Get(), TEXT("SetHandbrake"), true);
		Real.Index = Index;
		Real.Id = V.Id;
		Real.Velocity = Velocity;
		Real.bOut = V.State == EDrive::Left || V.State == EDrive::Parked;
		Sim->TakeOut(Index);
		Watched.RemoveAll([&](const FWatched& W) { return W.Actor == Real.Actor; });
		Reals.Add(Real);
		return Real.Actor.Get();
	}

	/** Pose of the drawing under a real vehicle that has no model of its own */
	FTransform UnderBox(const FReal& Real) const
	{
		const AHoamatTrafficBox* Box = CastChecked<AHoamatTrafficBox>(Real.Actor.Get());
		FTransform At = Box->GetActorTransform();
		At.AddToTranslation(-At.GetRotation().GetUpVector() * (Box->Box->GetUnscaledBoxExtent().Z + 9));
		return At;
	}

	void GetOut(int32 Index, bool bFlee)
	{
		const int32 Who = Sim->Abandon(Index, bFlee);
		FHoamatTrafficReport R = About(EHoamatTrafficEvent::DriverOut, Index);
		R.PersonId = Who == INDEX_NONE ? 0 : int32(Sim->Walkers[Who].Id);
		Report(R);
	}

	void FollowReals(float DeltaTime)
	{
		for (int32 i = Reals.Num() - 1; i >= 0; --i)
		{
			FReal& R = Reals[i];
			AActor* Actor = R.Actor.Get();
			FVehicle& V = Sim->Vehicles[R.Index];
			const bool bGone = V.Id != R.Id || V.State != EDrive::Away;
			const APawn* Pawn = Cast<APawn>(Actor);
			// a job has lent it: it is not ours any more
			const bool bLent = Actor && Actor->Tags.ContainsByPredicate([](FName Tag) { return Tag.ToString().StartsWith(TEXT("Lent|")); });
			if (!Actor || bGone || bLent || (Pawn && Pawn->IsPlayerControlled()))
			{
				// removed by the population, destroyed by somebody, or the player drives it now
				if (!bGone)
				{
					Sim->RemoveVehicle(R.Index);
				}
				if (Actor && bGone && !bLent)
				{
					Actor->Destroy();
				}
				Reals.RemoveAt(i);
				continue;
			}
			FVector Velocity = Actor->GetVelocity();
			if (R.bBox && R.Age < 1 && Velocity.Z > 150)
			{
				// the bonnet of a car is a ramp for a box, a real one would crumple
				Velocity.Z = 150;
				CastChecked<UPrimitiveComponent>(Actor->GetRootComponent())->SetPhysicsLinearVelocity(Velocity);
			}
			const FTransform At = R.bBox ? UnderBox(R) : Actor->GetActorTransform();
			R.Age += DeltaTime;
			// more than tyres can do: something hit it
			const float Change = float((Velocity - R.Velocity).Size2D()) - 1200 * DeltaTime;
			R.Velocity = Velocity;
			if (Change > 150 && R.Age > .02f)
			{
				const float Strength = Change * .036f;
				if (Strength > R.Crash)
				{
					if (R.Crash <= 0)
					{
						Report(About(EHoamatTrafficEvent::Crash, R.Index, Strength));
					}
					R.Crash = Strength;
				}
			}
			FVector Foot = At.GetLocation();
			if (!R.bBox)
			{
				FHitResult Hit;
				FCollisionQueryParams Query(NAME_None, false, Actor);
				Foot.Z -= World.LineTraceSingleByObjectType(Hit, Foot, Foot - FVector(0, 0, 400), FCollisionObjectQueryParams(ECC_WorldStatic), Query) ? Hit.Distance : 60;
			}
			V.Pose.P = ToSim(Foot);
			V.Pose.Yaw = FMath::DegreesToRadians(float(At.Rotator().Yaw));
			V.Speed = float(Velocity.Size2D()) / 100;
			const bool bUpright = At.GetRotation().GetUpVector().Z > .7;
			R.Still = Velocity.SizeSquared() < 900 ? R.Still + DeltaTime : 0;
			if (!R.bOut && (R.Crash > 9 || !bUpright) && R.Still > 1.5f)
			{
				R.bOut = true;
				GetOut(R.Index, R.Crash > 45);
			}
			else if (!R.bOut && R.Age > 3 && R.Still > .8f)
			{
				// nothing bad happened: drives on
				if (bUpright && Sim->Rejoin(R.Index))
				{
					Actor->Destroy();
					Reals.RemoveAt(i);
				}
				else
				{
					R.bOut = true;
					GetOut(R.Index, false);
				}
			}
		}
	}

	/** What the sim noticed */
	void TakeHits()
	{
		TSet<uint64> Now;
		const TArray<FHit> Hits = Sim->Hits;
		for (const FHit& Hit : Hits)
		{
			const FVehicle& A = Sim->Vehicles[Hit.A];
			const uint64 Key = uint64(A.Id) << 32 | (Hit.B != INDEX_NONE ? Sim->Vehicles[Hit.B].Id : Hit.Walker != INDEX_NONE ? Sim->Walkers[Hit.Walker].Id : 0x80000000u | Hit.Obstacle);
			Now.Add(Key);
			if (Touching.Contains(Key) || !IsUsed(A))
			{
				continue;
			}
			const float Strength = Hit.Speed * 3.6f;
			const bool bNear = (Flat(A.Pose.P) - Flat(Sim->Centre)).Size() < PhysicsReach;
			if (Hit.Walker != INDEX_NONE)
			{
				if (Hit.Speed > 2 && A.Speed > 2 && Sim->Walkers[Hit.Walker].State != EWalk::Down)
				{
					Hurt(Hit.Walker, Strength, nullptr, Hit.A);
					GetOut(Hit.A, false);
				}
			}
			else if (Hit.Speed > 2.5f && A.Speed > .5f)
			{
				FHoamatTrafficReport R = About(EHoamatTrafficEvent::Crash, Hit.A, Strength);
				R.Actor = ActorOf(Hit.Obstacle);
				Report(R);
				for (const int32 Index : { Hit.A, Hit.B })
				{
					if (Index == INDEX_NONE || Sim->Vehicles[Index].State == EDrive::Away || Sim->Vehicles[Index].State == EDrive::Free)
					{
						continue;
					}
					const bool bDriver = Sim->Vehicles[Index].State != EDrive::Parked && Sim->Vehicles[Index].State != EDrive::Left;
					if (bNear && MakeReal(Index))
					{
						if (FReal* Real = RealOf(Index))
						{
							Real->Crash = Strength;
						}
					}
					else if (bDriver)
					{
						GetOut(Index, false);
					}
				}
			}
		}
		Touching = MoveTemp(Now);
	}

	// ---- trips ---------------------------------------------------------------------------------------

	void Change(FName Person, FTrip& T, EHoamatTravelState State)
	{
		if (T.State != State)
		{
			T.State = State;
			T.Last.State = State;
			Owner.TripChanged.Broadcast(Person, State);
		}
	}

	void ReleaseTrip(FTrip& T, bool bKeepWalker)
	{
		if (T.Goal != INDEX_NONE)
		{
			Sim->ReleaseGoal(T.Goal);
			T.Goal = INDEX_NONE;
		}
		if (T.Vehicle != INDEX_NONE && Sim->Vehicles[T.Vehicle].Id == T.Id)
		{
			// the vehicle drives on like any other
			FVehicle& V = Sim->Vehicles[T.Vehicle];
			V.bKeep = V.bGhost = false;
			V.Goal = INDEX_NONE;
			V.PathCount = V.State == EDrive::Driving ? int8(FMath::Max<int32>(V.On, V.GrantedTo) + 1) : V.PathCount;
		}
		if (T.Walker != INDEX_NONE && Sim->Walkers[T.Walker].Id == T.Id)
		{
			Names.Remove(T.Id);
			if (bKeepWalker)
			{
				Sim->Walkers[T.Walker].bKeep = false;
			}
			else
			{
				Sim->RemoveWalker(T.Walker);
			}
		}
		T.Walker = T.Vehicle = INDEX_NONE;
	}

	void End(FName Person, EHoamatTravelState State)
	{
		if (FTrip* T = Trips.Find(Person))
		{
			T->Last = Status(*T);
			const bool bLies = T->Walker != INDEX_NONE && Sim->Walkers[T->Walker].State == EWalk::Down;
			ReleaseTrip(*T, bLies);
			T->Ended = Sim->Time;
			Change(Person, *T, State);
		}
	}

	FHoamatTripStatus Status(const FTrip& T) const
	{
		FHoamatTripStatus Out = T.Last;
		Out.State = T.State;
		if (T.Walker != INDEX_NONE)
		{
			const FWalker& W = Sim->Walkers[T.Walker];
			Out.Position = ToWorld(W.Pose.P) + FVector(0, 0, Owner.Drawn ? Owner.Drawn->LiftOf(true, T.Walker) : 0);
			Out.Yaw = FMath::RadiansToDegrees(W.Pose.Yaw);
			Out.Speed = W.Speed * 100;
			Out.bInVehicle = false;
			float Left = W.RouteEnd;
			for (const int32 Way : W.Route)
			{
				Left += Net.Ways[Way].Length;
			}
			Out.SecondsLeft = Left / FMath::Max(W.Pace, .5f);
		}
		else if (T.Vehicle != INDEX_NONE)
		{
			const FVehicle& V = Sim->Vehicles[T.Vehicle];
			Out.Position = ToWorld(V.Pose.P);
			Out.Yaw = FMath::RadiansToDegrees(V.Pose.Yaw);
			Out.Speed = V.Speed * 100;
			Out.bInVehicle = true;
			Out.SecondsLeft = V.Path[V.On] >= 0 && T.Goal != INDEX_NONE ? FMath::Max(0.f, Sim->TimeToGoal(V.Path[V.On], V.S, T.Goal, Set.Kinds[V.Kind].Roads)) : 0;
		}
		else if (T.State == EHoamatTravelState::Waiting)
		{
			Out.Position = T.Trip.From;
			Out.SecondsLeft = T.Trip.ArriveIn;
		}
		return Out;
	}

	/** On foot, and with bDrive the vehicle too. False without a way. */
	bool Plan(FTrip& T)
	{
		const FHoamatTrip& Trip = T.Trip;
		const float Straight = float(FVector::Dist2D(Trip.From, Trip.To)) / 100;
		T.bDrive = Trip.Mode == EHoamatTravelMode::Drive || (Trip.Mode == EHoamatTravelMode::Any && Straight > 900);
		T.Kind = FMath::Max(FindKind(Trip.Vehicle), 0);
		if (T.bDrive)
		{
			int32 ToLane = INDEX_NONE;
			float ToS = 0;
			if (Net.NearestLane(ToSim(Trip.From), 150, true, T.Lane, T.LaneS) && Net.NearestLane(ToSim(Trip.To), 150, true, ToLane, ToS))
			{
				ToS = FMath::Clamp(ToS, FMath::Min(8.f, Net.Lanes[ToLane].Length / 2), FMath::Max(Net.Lanes[ToLane].Length - 2, 1.f));
				T.Goal = Sim->AddGoal(ToLane, ToS);
				return true;
			}
			T.bDrive = false;
			if (Trip.Mode == EHoamatTravelMode::Drive)
			{
				return false;
			}
		}
		return Net.NearestWay(ToSim(Trip.From), 120, T.FromWay, T.FromS) && Net.NearestWay(ToSim(Trip.To), 120, T.ToWay, T.ToS)
			&& Sim->RouteOnFoot(T.FromWay, T.FromS, T.ToWay, T.ToS, T.Route, T.Length);
	}

	void RunTrips(float DeltaTime)
	{
		TArray<FName> All;
		Trips.GetKeys(All);
		for (const FName Person : All)
		{
			FTrip* Found = Trips.Find(Person);
			if (!Found)
			{
				continue;		// a listener cancelled it
			}
			FTrip& T = *Found;
			if (T.State == EHoamatTravelState::Arrived || T.State == EHoamatTravelState::NoWay || (T.State == EHoamatTravelState::Interrupted && !T.bHeld))
			{
				if (Sim->Time - T.Ended > 60)
				{
					Trips.Remove(Person);
				}
				continue;
			}
			T.Trip.ArriveIn -= DeltaTime;
			if (T.Part == FTrip::EPart::Prepare)
			{
				float Needs = T.Length / FMath::Max(T.Trip.WalkSpeed, .5f) * 1.1f;
				if (T.bDrive)
				{
					const ERoads Roads = Set.Kinds[T.Kind].Roads;
					if (!Sim->Prepare(T.Goal, Roads))
					{
						continue;
					}
					// the side of the road from which it is quicker
					float Best = Sim->TimeToGoal(T.Lane, T.LaneS, T.Goal, Roads);
					const FLane& Lane = Net.Lanes[T.Lane];
					if (Lane.Opposite != INDEX_NONE)
					{
						const float S = Net.Lanes[Lane.Opposite].Length * (1 - T.LaneS / FMath::Max(Lane.Length, .1f));
						const float Other = Sim->TimeToGoal(Lane.Opposite, S, T.Goal, Roads);
						if (Other >= 0 && (Best < 0 || Other < Best))
						{
							Best = Other;
							T.LaneS = S;
							T.Lane = Lane.Opposite;
						}
					}
					if (Best < 0)
					{
						End(Person, EHoamatTravelState::NoWay);
						continue;
					}
					Needs = Best * 1.35f + 15;
				}
				T.Start = T.Trip.ArriveIn - Needs;
				T.Part = FTrip::EPart::Wait;
			}
			if (T.Part == FTrip::EPart::Wait)
			{
				T.Start -= DeltaTime;
				if (T.Start > 0 || T.bHeld)
				{
					continue;
				}
				if (T.bDrive)
				{
					const FKind& Kind = Set.Kinds[T.Kind];
					const float S = FMath::Clamp(T.LaneS, Kind.Length + .5f, FMath::Max(Kind.Length + .5f, Net.Lanes[T.Lane].Length - 1));
					T.Vehicle = Sim->AddVehicle(T.Kind, T.Lane, S, T.Goal);
					if (T.Vehicle == INDEX_NONE)
					{
						continue;		// somebody is in the way, next time
					}
					FVehicle& V = Sim->Vehicles[T.Vehicle];
					V.bKeep = true;
					V.Speed = 0;
					T.Id = V.Id;
					T.Part = FTrip::EPart::Drive;
				}
				else
				{
					T.Walker = Sim->AddWalker(T.FromWay, T.FromS, 1);
					FWalker& W = Sim->Walkers[T.Walker];
					// a late person walks faster
					const float Late = T.Length / FMath::Max(T.Trip.ArriveIn, 1.f);
					W.Pace = FMath::Clamp(Late, T.Trip.WalkSpeed, T.Trip.WalkSpeed * 1.33f);
					W.Look = uint8(GetTypeHash(Person));
					const FVector3f From = ToSim(T.Trip.From);
					W.Pose.P = W.Last.P = (From - W.Pose.P).Size() < 4 ? FVector3f(From.X, From.Y, W.Pose.P.Z) : W.Pose.P;
					TArray<int32> Route = T.Route;
					Sim->SendWalker(T.Walker, MoveTemp(Route), T.ToS);
					T.Id = W.Id;
					T.Part = FTrip::EPart::Walk;
					Names.Add(T.Id, Person);
				}
				Change(Person, T, EHoamatTravelState::Moving);
				continue;
			}
			bool bMoves = true, bThere = false;
			if (T.Part == FTrip::EPart::Drive)
			{
				FVehicle& V = Sim->Vehicles[T.Vehicle];
				if (V.Id != T.Id || V.State == EDrive::Free || V.State == EDrive::Left || V.State == EDrive::Away)
				{
					End(Person, EHoamatTravelState::Interrupted);
					continue;
				}
				V.bGhost = (Flat(V.Pose.P) - Flat(Sim->Centre)).Size() > Set.VehicleRadius && !Sim->IsSeen(V.Pose.P);
				bMoves = V.Speed > .3f || V.Hold == EHold::Signal || V.Hold == EHold::Junction || V.Hold == EHold::Crossing;
				bThere = Sim->IsAtGoal(T.Vehicle) && V.Speed < 1;
			}
			else
			{
				FWalker& W = Sim->Walkers[T.Walker];
				if (W.Id != T.Id || W.State == EWalk::Free)
				{
					T.Walker = INDEX_NONE;
					End(Person, EHoamatTravelState::Interrupted);
					continue;
				}
				W.bGhost = (Flat(W.Pose.P) - Flat(Sim->Centre)).Size() > Set.WalkerRadius * 1.2f && !Sim->IsSeen(W.Pose.P);
				bMoves = W.Speed > .1f || W.State == EWalk::Waiting || W.State == EWalk::Fleeing;
				bThere = W.bDone;
			}
			if (T.bHeld)
			{
				continue;
			}
			if (bThere)
			{
				T.Last = Status(T);
				if (T.Part == FTrip::EPart::Drive)
				{
					// steps out on the right hand side
					const FVehicle& V = Sim->Vehicles[T.Vehicle];
					const FVector2f D = DirOf(V.Pose.Yaw);
					T.Last.Position += FVector(-D.Y, D.X, 0) * (Set.Kinds[V.Kind].Width * 50 + 60);
				}
				T.Last.bInVehicle = false;
				T.Last.Speed = T.Last.SecondsLeft = 0;
				const FHoamatTripStatus Last = T.Last;
				ReleaseTrip(T, false);
				T.Last = Last;
				T.Ended = Sim->Time;
				Change(Person, T, EHoamatTravelState::Arrived);
				continue;
			}
			T.Stood = bMoves ? 0 : T.Stood + DeltaTime;
			if (T.Stood > T.Trip.Patience)
			{
				Change(Person, T, EHoamatTravelState::Blocked);
			}
			else if (bMoves && T.State == EHoamatTravelState::Blocked)
			{
				Change(Person, T, EHoamatTravelState::Moving);
			}
		}
	}

	// ---- police, ambulance, fire brigade -------------------------------------------------------------

	bool PlaceOf(const FHoamatUnitOrder& Order, ERoads Roads, int32& Lane, float& S) const
	{
		const AActor* Target = Order.Target.Get();
		const FVector3f P = ToSim(Target ? Target->GetActorLocation() : Order.Place);
		if (!Sim->NearestLane(P, 200, Roads, Lane, S))
		{
			return false;
		}
		const int32 Opposite = Net.Lanes[Lane].Opposite;
		if (Target && Opposite != INDEX_NONE)
		{
			// the side on which the other one drives
			const FVector Velocity = Target->GetVelocity();
			const FVector2f Dir = Net.OnLane(Lane, S).Dir;
			if (Velocity.X * Dir.X + Velocity.Y * Dir.Y < -100)
			{
				S = Net.Lanes[Opposite].Length * (1 - S / FMath::Max(Net.Lanes[Lane].Length, .1f));
				Lane = Opposite;
			}
		}
		return true;
	}

	void LoseUnit(int32 Id, FUnit& U)
	{
		U.State = EHoamatUnitState::Lost;
		FHoamatTrafficReport R = About(EHoamatTrafficEvent::UnitLost, U.Vehicle);
		R.UnitId = Id;
		Report(R);
	}

	void RunUnits(float DeltaTime)
	{
		TArray<int32> All;
		Units.GetKeys(All);
		for (const int32 Id : All)
		{
			FUnit* Found = Units.Find(Id);
			if (!Found || Found->State == EHoamatUnitState::Lost)
			{
				continue;
			}
			FUnit& U = *Found;
			const ERoads Roads = Set.Kinds[U.Kind].Roads;
			if (U.Vehicle != INDEX_NONE)
			{
				const FVehicle& V = Sim->Vehicles[U.Vehicle];
				if (V.Id != U.Id || V.State == EDrive::Free || V.State == EDrive::Left || (V.State == EDrive::Away && !RealOf(U.Vehicle)))
				{
					U.Vehicle = V.Id == U.Id ? U.Vehicle : INDEX_NONE;
					LoseUnit(Id, U);
					continue;
				}
			}
			U.NextLook -= DeltaTime;
			if (U.NextLook <= 0 && U.NextGoal == INDEX_NONE)
			{
				U.NextLook = 1.5f;
				int32 Lane = INDEX_NONE;
				float S = 0;
				if (U.Goal == INDEX_NONE || U.Order.Target.IsValid())
				{
					if (!PlaceOf(U.Order, Roads, Lane, S))
					{
						if (U.Goal == INDEX_NONE && ++U.Tries > 10)
						{
							LoseUnit(Id, U);
						}
						continue;
					}
					U.NextGoal = Sim->AddGoal(Lane, S);
				}
			}
			if (U.NextGoal != INDEX_NONE && Sim->Prepare(U.NextGoal, Roads))
			{
				if (U.Goal != INDEX_NONE)
				{
					Sim->ReleaseGoal(U.Goal);
				}
				U.Goal = U.NextGoal;
				U.NextGoal = INDEX_NONE;
				if (U.Vehicle != INDEX_NONE)
				{
					Sim->SetGoal(U.Vehicle, U.Goal);
				}
			}
			if (U.Vehicle == INDEX_NONE)
			{
				U.NextTry -= DeltaTime;
				if (U.Goal != INDEX_NONE && U.NextTry <= 0)
				{
					U.NextTry = .5f;
					StartUnit(Id, U);
				}
				continue;
			}
			FVehicle& V = Sim->Vehicles[U.Vehicle];
			V.bGhost = false;
			const AActor* Target = U.Order.Target.Get();
			const FVector3f Aim = ToSim(Target ? Target->GetActorLocation() : U.Order.Place);
			const float Distance = (Flat(Aim) - Flat(V.Pose.P)).Size();
			const bool bThere = Target ? Distance < 25 : (Sim->IsAtGoal(U.Vehicle) && V.Speed < 1) || (Distance < 18 && V.Speed < 1);
			if (bThere && U.State != EHoamatUnitState::There)
			{
				U.State = EHoamatUnitState::There;
				FHoamatTrafficReport R = About(EHoamatTrafficEvent::UnitThere, U.Vehicle);
				R.UnitId = Id;
				Report(R);
			}
			else if (!bThere && Distance > 45)
			{
				U.State = EHoamatUnitState::Driving;
			}
			U.Stood = V.Speed < .5f && U.State == EHoamatUnitState::Driving ? U.Stood + DeltaTime : 0;
			if (U.Stood > 20)
			{
				U.Stood = 0;
				FHoamatTrafficReport R = About(EHoamatTrafficEvent::UnitBlocked, U.Vehicle);
				R.UnitId = Id;
				Report(R);
			}
		}
	}

	void StartUnit(int32 Id, FUnit& U)
	{
		const FKind& Kind = Set.Kinds[U.Kind];
		const bool bFrom = !U.Order.From.IsZero();
		const AActor* Target = U.Order.Target.Get();
		const FVector3f Aim = ToSim(Target ? Target->GetActorLocation() : U.Order.Place);
		const FVector2f Around = bFrom ? Flat(ToSim(U.Order.From)) : Flat(Aim);
		TArray<int32> Near;
		Net.LanesNear(Around, bFrom ? 120.f : FMath::Min(700.f, Set.VehicleRadius), Near);
		struct FStart
		{
			float Time, S;
			int32 Lane;
			bool operator<(const FStart& O) const { return Time != O.Time ? Time < O.Time : Lane < O.Lane; }
		};
		TArray<FStart> Starts;
		for (const int32 i : Near)
		{
			const FLane& Lane = Net.Lanes[i];
			if (Lane.bPath || Lane.Length < Kind.Length + 6)
			{
				continue;
			}
			const float S = FMath::Min(Lane.Length * .6f + Kind.Length * .4f, Lane.Length - 3);
			const FVector3f P = Net.OnLane(i, S).P;
			if (!bFrom && ((Flat(P) - Flat(Aim)).Size() < 300 || (Flat(P) - Flat(Sim->Centre)).Size() < 250 || Sim->IsSeen(P)))
			{
				continue;
			}
			float Time = Sim->TimeToGoal(i, S, U.Goal, Kind.Roads);
			if (Time < 0)
			{
				continue;
			}
			Time += bFrom ? (Flat(P) - Around).Size() : 0;
			Starts.Add({ Time, S, i });
		}
		// the quickest one may be taken by a queue
		Starts.Sort();
		for (int32 i = 0; i < Starts.Num() && U.Vehicle == INDEX_NONE; ++i)
		{
			U.Vehicle = Sim->AddVehicle(U.Kind, Starts[i].Lane, Starts[i].S, U.Goal);
		}
		if (U.Vehicle == INDEX_NONE)
		{
			if (++U.Tries > 200)
			{
				LoseUnit(Id, U);
			}
			return;
		}
		FVehicle& V = Sim->Vehicles[U.Vehicle];
		V.bKeep = true;
		V.bBlueLight = U.Order.bBlueLight;
		U.Id = V.Id;
		U.State = EHoamatUnitState::Driving;
	}

	/** A vehicle without a driver. bKeep: until RemoveVehicle */
	int32 PutThere(int32 Kind, int32 Look, const FVector& Place, float Yaw, bool bKeep)
	{
		int32 Lane = INDEX_NONE;
		float S = 0;
		if (!Net.NearestLane(ToSim(Place), 60, false, Lane, S))
		{
			return 0;
		}
		FVehicle& V = Sim->Vehicles[Sim->AddVehicle(Kind, Lane, S, INDEX_NONE, true)];
		V.State = EDrive::Left;
		V.Speed = 0;
		V.Look = Look != INDEX_NONE ? uint8(Look) : V.Look;
		V.bKeep = bKeep;
		V.Pose.P = ToSim(Place);
		V.Pose.Yaw = Yaw;
		V.Last = V.Pose;
		return int32(V.Id);
	}

	// ---- every frame ---------------------------------------------------------------------------------

	void Tick(float DeltaTime)
	{
		const double T0 = FPlatformTime::Seconds();
		const APlayerController* Player = World.GetFirstPlayerController();
		const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
		FVector View = Eye;
		FRotator Facing = FRotator::ZeroRotator;
		if (Player && Player->PlayerCameraManager)
		{
			Player->GetPlayerViewPoint(View, Facing);
			const FVector D = Facing.Vector();
			Sim->EyeDir = FVector2f(float(D.X), float(D.Y)).SizeSquared() > .01f ? FVector2f(float(D.X), float(D.Y)) * (1 / FVector2f(float(D.X), float(D.Y)).Size()) : FVector2f(1, 0);
		}
		Eye = View;
		Sim->Eye = ToSim(Eye);
		Sim->Centre = Pawn ? ToSim(Pawn->GetActorLocation()) : Sim->Eye;
		if (!Player)
		{
			return;
		}
		const bool bJumped = bFilled && (Sim->Centre - LastCentre).Size() > 500;
		LastCentre = Sim->Centre;
		LookAround(DeltaTime);
		if (!bFilled || bJumped)
		{
			for (int32 i = 0; bJumped && i < Sim->Vehicles.Num(); ++i)
			{
				if (IsUsed(Sim->Vehicles[i]) && !Sim->Vehicles[i].bKeep)
				{
					Sim->RemoveVehicle(i);
				}
			}
			for (int32 i = 0; bJumped && i < Sim->Walkers.Num(); ++i)
			{
				if (IsUsed(Sim->Walkers[i]) && !Sim->Walkers[i].bKeep)
				{
					Sim->RemoveWalker(i);
				}
			}
			Sim->Fill();
			Sim->Hits.Reset();
			bFilled = true;
			bAhead = false;
			KeepPoses();
		}
		GiveWay();

		{
			SCOPE_CYCLE_COUNTER(STAT_HoamatTrafficSim);
			FollowReals(DeltaTime);
			Accumulated = FMath::Min(Accumulated + DeltaTime, .25);
			while (Accumulated >= FSim::Step)
			{
				Accumulated -= FSim::Step;
				if (!bAhead)
				{
					MeetPlayer();
					Sim->Tick();
				}
				bAhead = false;
				TakeHits();
				KeepPoses();
			}
			RunTrips(DeltaTime);
			RunUnits(DeltaTime);
			Hoot();
		}
		const double T1 = FPlatformTime::Seconds();
		{
			SCOPE_CYCLE_COUNTER(STAT_HoamatTrafficDraw);
			Draw(DeltaTime);
			if (!bAhead)
			{
				MeetPlayer();
				Sim.Launch();
				bAhead = true;
			}
		}
		const double T2 = FPlatformTime::Seconds();
		SumSim += T1 - T0;
		SumDraw += T2 - T1;
		Worst = FMath::Max(Worst, T2 - T0);
		if (Times.Num() < 4000)
		{
			Times.Add(float((T2 - T0) * 1000));
		}
		else
		{
			Times[Frames % 4000] = float((T2 - T0) * 1000);
		}
		++Frames;
	}

	void Hoot()
	{
		for (int32 i = 0; i < Sim->Vehicles.Num(); ++i)
		{
			const FVehicle& V = Sim->Vehicles[i];
			if (IsUsed(V) && V.bHorn && !V.bGhost)
			{
				if (!Hooting.Contains(V.Id))
				{
					Hooting.Add(V.Id, 1);
					Report(About(EHoamatTrafficEvent::Horn, i));
				}
			}
			else if (Hooting.Num() > 0)
			{
				Hooting.Remove(V.Id);
			}
		}
	}

	EHoamatPosture PostureOf(const FWalker& W) const
	{
		return W.State == EWalk::Down ? EHoamatPosture::Lie : W.State == EWalk::Sitting ? EHoamatPosture::Sit
			: W.State == EWalk::Fleeing ? EHoamatPosture::Run : W.Speed > .1f ? EHoamatPosture::Walk : EHoamatPosture::Stand;
	}

	FTransform PoseOf(const FPose& Last, const FPose& Pose, float Alpha) const
	{
		const float Turn = FMath::Atan2(FMath::Sin(Pose.Yaw - Last.Yaw), FMath::Cos(Pose.Yaw - Last.Yaw));
		const FVector3f P = Last.P + (Pose.P - Last.P) * Alpha;
		const FRotator R(FMath::RadiansToDegrees(FMath::Lerp(Last.Pitch, Pose.Pitch, Alpha)), FMath::RadiansToDegrees(Last.Yaw + Turn * Alpha), 0);
		return FTransform(R, ToWorld(P));
	}

	void KeepPoses()
	{
		const auto Keep = [](const auto& From, TArray<FShown>& To)
		{
			To.SetNum(From.Num());
			for (int32 i = 0; i < From.Num(); ++i)
			{
				To[i].Id = From[i].Id;
				To[i].From = From[i].Last;
				To[i].To = From[i].Pose;
			}
		};
		Keep(Sim->Vehicles, ShownVehicles);
		Keep(Sim->Walkers, ShownWalkers);
	}

	/** Something that has just appeared stands still for the rest of this step */
	template <typename T>
	static FShown ShownOf(const TArray<FShown>& Shown, int32 Index, const T& Of)
	{
		if (Shown.IsValidIndex(Index) && Shown[Index].Id == Of.Id)
		{
			return Shown[Index];
		}
		FShown Out;
		Out.Id = Of.Id;
		Out.From = Out.To = Of.Last;
		return Out;
	}

	void Draw(float DeltaTime)
	{
		AHoamatTrafficActor& Drawn = *Owner.Drawn;
		const float Alpha = float(Accumulated / FSim::Step);
		Drawn.Begin(Eye, DeltaTime, Sim->Time + Accumulated);
		for (int32 i = 0; i < Sim->Vehicles.Num(); ++i)
		{
			const FVehicle& V = Sim->Vehicles[i];
			if (!IsUsed(V) || V.bGhost)
			{
				Drawn.HideVehicle(i);
				continue;
			}
			FHoamatTrafficDraw D;
			D.Id = V.Id;
			D.Look = V.Look;
			D.Model = Drawn.ModelFor(Set.Kinds[V.Kind].Name, V.Look);
			D.Speed = V.Speed * 100;
			D.Lights = V.Lights;
			D.bLamps = Conditions.bLamps && V.State != EDrive::Parked;
			D.bParked = V.State == EDrive::Parked;
			D.bDriver = !D.bParked && V.State != EDrive::Left;
			if (V.State == EDrive::Away)
			{
				const FReal* Real = Reals.FindByPredicate([&](const FReal& R) { return R.Index == i; });
				if (!Real || !Real->bBox || !Real->Actor.IsValid())
				{
					Drawn.HideVehicle(i);		// it has its own meshes
					continue;
				}
				D.bDriver = !Real->bOut;
				D.At = UnderBox(*Real);
				Drawn.DrawVehicle(i, D);
				Drawn.RemoveCollision(i);
				continue;
			}
			const FShown At = ShownOf(ShownVehicles, i, V);
			D.At = PoseOf(At.From, At.To, Alpha);
			D.YawRate = FMath::Atan2(FMath::Sin(At.To.Yaw - At.From.Yaw), FMath::Cos(At.To.Yaw - At.From.Yaw)) / FSim::Step;
			Drawn.DrawVehicle(i, D);
		}
		for (int32 i = 0; i < Sim->Walkers.Num(); ++i)
		{
			const FWalker& W = Sim->Walkers[i];
			if (!IsUsed(W) || W.bGhost)
			{
				Drawn.HidePerson(i);
				continue;
			}
			FHoamatTrafficDraw D;
			D.Id = W.Id;
			D.Look = W.Look;
			const FShown At = ShownOf(ShownWalkers, i, W);
			D.At = PoseOf(At.From, At.To, Alpha);
			D.At.SetRotation(FRotator(0, D.At.Rotator().Yaw, 0).Quaternion());
			D.Speed = W.Speed * 100;
			D.Posture = uint8(PostureOf(W));
			if (Bodies && ShowBody(i, W, D))
			{
				Drawn.HidePerson(i);
				continue;
			}
			Drawn.DrawPerson(i, D);
		}
		if (Bodies)
		{
			for (auto It = Bodied.CreateIterator(); It; ++It)
			{
				if (!It->Value)
				{
					Bodies->HidePerson(int32(It->Key));
					It.RemoveCurrent();
				}
				else
				{
					It->Value = false;
				}
			}
		}
		Drawn.Finish();
	}

	bool ShowBody(int32 Index, const FWalker& W, const FHoamatTrafficDraw& D)
	{
		bool* Shown = Bodied.Find(W.Id);
		const double Distance = FVector::Dist(D.At.GetLocation(), Eye);
		if (Distance > (Shown ? 6000 : 5000))
		{
			return false;
		}
		FHoamatTrafficPerson Person = Describe(Index);
		Person.Transform = D.At;
		Person.Transform.AddToTranslation(FVector(0, 0, Owner.Drawn->LiftOf(true, Index)));
		if (!Shown)
		{
			if (!Bodies->ShowPerson(Person))
			{
				return false;
			}
			Shown = &Bodied.Add(W.Id, true);
		}
		*Shown = true;
		Bodies->MovePerson(Person);
		return true;
	}

	FHoamatTrafficPerson Describe(int32 Index) const
	{
		const FWalker& W = Sim->Walkers[Index];
		FHoamatTrafficPerson Out;
		Out.Id = int32(W.Id);
		Out.Seed = int32(W.Look) + int32(W.Id) * 256;
		if (const FName* Name = Names.Find(W.Id))
		{
			Out.Person = *Name;
			Out.Seed = int32(GetTypeHash(*Name));
		}
		Out.Transform = PoseOf(W.Last, W.Pose, 1);
		Out.Speed = W.Speed * 100;
		Out.Posture = PostureOf(W);
		return Out;
	}

	FHoamatTrafficVehicle DescribeVehicle(int32 Index) const
	{
		const FVehicle& V = Sim->Vehicles[Index];
		FHoamatTrafficVehicle Out;
		Out.Id = int32(V.Id);
		Out.Kind = Set.Kinds[V.Kind].Name;
		const FHoamatTrafficModel& Model = Owner.Drawn->GetModel(Owner.Drawn->ModelFor(Out.Kind, V.Look));
		Out.Model = Model.Name;
		Out.Size = Model.Box;
		Out.Transform = PoseOf(V.Last, V.Pose, 1);
		Out.Speed = V.Speed * 100;
		const FReal* Real = Reals.FindByPredicate([&](const FReal& R) { return R.Index == Index; });
		Out.bHasDriver = V.State == EDrive::Driving || V.State == EDrive::Moving || (Real && !Real->bOut);
		Out.bParked = V.State == EDrive::Parked;
		Out.Actor = Real ? Real->Actor : nullptr;
		return Out;
	}
};

// ---- the subsystem -----------------------------------------------------------------------------------

namespace
{
	TAutoConsoleVariable<int32> SwitchVariable(TEXT("Hoamat.Traffic.On"), 1,
		TEXT("1 traffic runs, 0 it stops and is not drawn, 2 it stops and is drawn. To measure what it costs"));
}

UHoamatTrafficSubsystem::UHoamatTrafficSubsystem() = default;
UHoamatTrafficSubsystem::UHoamatTrafficSubsystem(FVTableHelper& Helper) : Super(Helper) {}
UHoamatTrafficSubsystem::~UHoamatTrafficSubsystem() = default;

UHoamatTrafficSubsystem* UHoamatTrafficSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UHoamatTrafficSubsystem>() : nullptr;
}

IHoamatTravel* IHoamatTravel::Get(const UWorld* World)
{
	UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(World);
	return Traffic && Traffic->IsRunning() ? Traffic : nullptr;
}

bool UHoamatTrafficSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UHoamatTrafficSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	FString Name;
	if (!FParse::Value(FCommandLine::Get(), TEXT("HoamatTraffic="), Name))
	{
		FSettings Set;
		TMap<FString, FString> Maps;
		FString Error;
		if (!ReadSettings(Set, Maps, Error))
		{
			UE_LOG(LogTemp, Warning, TEXT("Traffic: %s"), *Error);
			return;
		}
		const FString Map = UWorld::RemovePIEPrefix(World.GetMapName());
		const FString* Found = Maps.Find(Map);
		if (!Found)
		{
			return;
		}
		Name = *Found;
	}
	if (Name.IsEmpty() || Name == TEXT("off"))
	{
		return;
	}
	TUniquePtr<FHoamatTrafficImpl> New = MakeUnique<FHoamatTrafficImpl>(*this, World);
	if (!New->Start(Name))
	{
		return;
	}
	FActorSpawnParameters Parameters;
	Parameters.ObjectFlags |= RF_Transient;
	Drawn = World.SpawnActor<AHoamatTrafficActor>(Parameters);
	if (Drawn)
	{
		Drawn->Load(DataFolder() / TEXT("looks.json"));
		Impl = MoveTemp(New);
	}
}

void UHoamatTrafficSubsystem::Deinitialize()
{
	Impl.Reset();
	Drawn = nullptr;
	Super::Deinitialize();
}

void UHoamatTrafficSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const int32 Switch = SwitchVariable.GetValueOnGameThread();
	if (Drawn && Drawn->IsHidden() != (Switch == 0))
	{
		Drawn->SetActorHiddenInGame(Switch == 0);
	}
	if (Impl && Drawn && DeltaTime > 0 && Switch == 1)
	{
		Impl->Tick(DeltaTime);
	}
}

TStatId UHoamatTrafficSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatTrafficSubsystem, STATGROUP_Tickables);
}

bool UHoamatTrafficSubsystem::IsRunning() const
{
	return Impl.IsValid() && SwitchVariable.GetValueOnGameThread() != 0;
}

void UHoamatTrafficSubsystem::SetConditions(const FHoamatTrafficConditions& Conditions)
{
	if (Impl)
	{
		Impl->Conditions = Conditions;
		Impl->SetConditions();
	}
}

void UHoamatTrafficSubsystem::SetBodies(IHoamatTrafficBodies* Bodies)
{
	if (Impl)
	{
		if (Impl->Bodies)
		{
			for (const auto& Pair : Impl->Bodied)
			{
				Impl->Bodies->HidePerson(int32(Pair.Key));
			}
		}
		Impl->Bodied.Reset();
		Impl->Bodies = Bodies;
	}
}

void UHoamatTrafficSubsystem::GetVehicles(FVector Place, float Radius, TArray<FHoamatTrafficVehicle>& Vehicles) const
{
	Vehicles.Reset();
	for (int32 i = 0; Impl && i < Impl->Sim->Vehicles.Num(); ++i)
	{
		const FVehicle& V = Impl->Sim->Vehicles[i];
		if (IsUsed(V) && !V.bGhost && FVector::DistSquared(ToWorld(V.Pose.P), Place) < double(Radius) * Radius)
		{
			Vehicles.Add(Impl->DescribeVehicle(i));
		}
	}
}

void UHoamatTrafficSubsystem::GetPersons(FVector Place, float Radius, TArray<FHoamatTrafficPerson>& Persons) const
{
	Persons.Reset();
	for (int32 i = 0; Impl && i < Impl->Sim->Walkers.Num(); ++i)
	{
		const FWalker& W = Impl->Sim->Walkers[i];
		if (IsUsed(W) && !W.bGhost && FVector::DistSquared(ToWorld(W.Pose.P), Place) < double(Radius) * Radius)
		{
			Persons.Add(Impl->Describe(i));
		}
	}
}

AActor* UHoamatTrafficSubsystem::TakeVehicle(int32 Id, bool bDriverOut)
{
	const int32 Index = Impl ? Impl->FindVehicle(uint32(Id)) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		return nullptr;
	}
	AActor* Actor = Impl->MakeReal(Index);
	FHoamatTrafficImpl::FReal* Real = Impl->RealOf(Index);
	if (Real && bDriverOut && !Real->bOut)
	{
		Real->bOut = true;
		Impl->GetOut(Index, false);
	}
	return Actor;
}

void UHoamatTrafficSubsystem::AddObstacle(AActor* Actor)
{
	if (Impl)
	{
		Impl->Watch(Actor, true);
	}
}

void UHoamatTrafficSubsystem::RemoveObstacle(AActor* Actor)
{
	if (Impl)
	{
		Impl->Watched.RemoveAll([&](const FHoamatTrafficImpl::FWatched& W) { return W.Actor == Actor; });
	}
}

void UHoamatTrafficSubsystem::Frighten(FVector Place, float Radius, float Strength)
{
	if (Impl)
	{
		Impl->Sim->Frighten(ToSim(Place), Radius / 100, FMath::Clamp(Strength, 0.f, 1.f));
		FHoamatTrafficReport Report;
		Report.Event = EHoamatTrafficEvent::Panic;
		Report.Place = Place;
		Report.Strength = Strength;
		OnReport.Broadcast(Report);
	}
}

bool UHoamatTrafficSubsystem::KnockDown(int32 PersonId, float Seconds)
{
	const int32 Index = Impl ? Impl->FindWalker(uint32(PersonId)) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FName* Name = Impl->Names.Find(uint32(PersonId));
	if (Name && CanBeHurt && !CanBeHurt(*Name))
	{
		return false;
	}
	Impl->Sim->KnockDown(Index, Seconds);
	if (Name)
	{
		Impl->End(FName(*Name), EHoamatTravelState::Interrupted);
	}
	return true;
}

bool UHoamatTrafficSubsystem::RemovePerson(int32 PersonId)
{
	const int32 Index = Impl ? Impl->FindWalker(uint32(PersonId)) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		return false;
	}
	if (const FName* Found = Impl->Names.Find(uint32(PersonId)))
	{
		const FName Name = *Found;
		Impl->End(Name, EHoamatTravelState::Interrupted);
	}
	Impl->Sim->RemoveWalker(Index);
	return true;
}

void UHoamatTrafficSubsystem::CloseRoad(FVector Place, float Radius, bool bClosed)
{
	if (!Impl)
	{
		return;
	}
	const FVector4 Circle(Place, Radius);
	const int32 Known = Impl->Closed.IndexOfByPredicate([&](const FVector4& C) { return C.Equals(Circle, 1.); });
	if (bClosed == (Known != INDEX_NONE))
	{
		return;
	}
	if (bClosed)
	{
		Impl->Closed.Add(Circle);
	}
	else
	{
		Impl->Closed.RemoveAt(Known);
	}
	Impl->Sim->SetClosed(Flat(ToSim(Place)), Radius / 100, bClosed);
}

float UHoamatTrafficSubsystem::RoadWidth(FVector Place) const
{
	int32 Lane = INDEX_NONE;
	float S = 0;
	return Impl && Impl->Net.NearestLane(ToSim(Place), 30, false, Lane, S) ? Impl->Net.WidthAt(Lane, S) * 100 : 0;
}

bool UHoamatTrafficSubsystem::IsOnLane(FVector Place, float Within) const
{
	return Impl && Impl->Net.IsLaneWithin(ToSim(Place), Within / 100);
}

bool UHoamatTrafficSubsystem::FindRoadAhead(FVector Place, FVector Velocity, float Near, float Far, FHoamatRoadSpot& Spot) const
{
	int32 At = INDEX_NONE;
	float S = 0;
	if (!Impl || !Impl->Net.NearestLane(ToSim(Place), 30, false, At, S))
	{
		return false;
	}
	const FNetwork& Net = Impl->Net;
	const FVector2f Way(float(Velocity.X), float(Velocity.Y));
	if (Net.Lanes[At].Opposite != INDEX_NONE && FVector2f::DotProduct(Net.OnLane(At, S).Dir, Way) < 0)
	{
		S = Net.Lanes[Net.Lanes[At].Opposite].Length * (1 - S / FMath::Max(Net.Lanes[At].Length, .1f));
		At = Net.Lanes[At].Opposite;
	}
	float Behind = -S, Narrowest = 1e9f;		// from the beginning to the start of this lane
	for (int32 k = 0; k < 60 && Behind < Far / 100; ++k)
	{
		const FLane& Lane = Net.Lanes[At];
		for (float T = FMath::Max(Near / 100 - Behind, 0.f); !Lane.bPath && T < FMath::Min(Lane.Length, Far / 100 - Behind); T += 4)
		{
			const float Width = Net.WidthAt(At, T);
			// one that is a little narrower but much further away is not better
			if (Width < Narrowest - .5f && T > 6 && T < Lane.Length - 6)
			{
				Narrowest = Width;
				const FSpotOnLine On = Net.OnLane(At, T);
				const float Side = Lane.Opposite != INDEX_NONE || Lane.Left != INDEX_NONE ? -.25f : Lane.Right != INDEX_NONE ? .25f : 0.f;
				const FVector2f Middle = Flat(On.P) + FVector2f(-On.Dir.Y, On.Dir.X) * (Side * Width);
				Spot.Transform = FTransform(FRotator(FMath::RadiansToDegrees(FMath::Atan(On.Slope)), FMath::RadiansToDegrees(FMath::Atan2(On.Dir.Y, On.Dir.X)), 0),
					ToWorld(FVector3f(Middle.X, Middle.Y, On.P.Z)));
				Spot.Width = Width * 100;
				Spot.Distance = (Behind + T) * 100;
				Spot.bOneWay = Lane.Opposite == INDEX_NONE;
			}
		}
		if (Lane.NextCount == 0)
		{
			break;
		}
		// the straightest way
		int32 Best = Net.Next[Lane.FirstNext];
		const FVector2f End = Net.OnLane(At, Lane.Length).Dir;
		float Straight = -2;
		for (int32 i = Lane.FirstNext; i < Lane.FirstNext + Lane.NextCount; ++i)
		{
			const FLane& Next = Net.Lanes[Net.Next[i]];
			const float Ahead = FVector2f::DotProduct(End, Net.OnLane(Net.Next[i], Next.Length).Dir);
			if (Ahead > Straight)
			{
				Straight = Ahead;
				Best = Net.Next[i];
			}
		}
		Behind += Lane.Length;
		At = Best;
	}
	return Narrowest < 1e8f;
}

int32 UHoamatTrafficSubsystem::PlaceVehicle(FName Kind, const FTransform& At)
{
	const int32 Which = Impl ? Impl->FindKind(Kind) : INDEX_NONE;
	return Which != INDEX_NONE ? Impl->PutThere(Which, INDEX_NONE, At.GetLocation(), float(FMath::DegreesToRadians(At.Rotator().Yaw)), true) : 0;
}

bool UHoamatTrafficSubsystem::HasBlueLight(int32 VehicleId) const
{
	const FVehicle* V = Impl ? Impl->Sim->Vehicles.FindByPredicate([VehicleId](const FVehicle& O) { return O.State != EDrive::Free && int32(O.Id) == VehicleId; }) : nullptr;
	return V && (V->Lights & LightBlue) != 0;
}

bool UHoamatTrafficSubsystem::RemoveVehicle(int32 Id)
{
	const int32 Index = Impl ? Impl->Sim->Vehicles.IndexOfByPredicate([Id](const FVehicle& V) { return V.State == EDrive::Left && int32(V.Id) == Id; }) : INDEX_NONE;
	if (Index != INDEX_NONE)
	{
		Impl->Sim->RemoveVehicle(Index);
	}
	return Index != INDEX_NONE;
}

void UHoamatTrafficSubsystem::SetFull(bool bFull)
{
	if (Impl)
	{
		Impl->Set.bFull = bFull;
		Impl->bFilled = false;
	}
}

int32 UHoamatTrafficSubsystem::SendUnit(const FHoamatUnitOrder& Order)
{
	const int32 Kind = Impl ? Impl->FindKind(Order.Kind) : INDEX_NONE;
	if (Kind == INDEX_NONE)
	{
		return 0;
	}
	FHoamatTrafficImpl::FUnit& Unit = Impl->Units.Add(++Impl->LastUnit);
	Unit.Order = Order;
	Unit.Kind = Kind;
	return Impl->LastUnit;
}

bool UHoamatTrafficSubsystem::ChangeUnit(int32 UnitId, const FHoamatUnitOrder& Order)
{
	FHoamatTrafficImpl::FUnit* Unit = Impl ? Impl->Units.Find(UnitId) : nullptr;
	if (!Unit || Unit->State == EHoamatUnitState::Lost)
	{
		return false;
	}
	Unit->Order.Place = Order.Place;
	Unit->Order.Target = Order.Target;
	Unit->Order.bBlueLight = Order.bBlueLight;
	Unit->NextLook = 0;
	Unit->State = Unit->Vehicle == INDEX_NONE ? EHoamatUnitState::Starting : EHoamatUnitState::Driving;
	if (Unit->Vehicle != INDEX_NONE)
	{
		Impl->Sim->Vehicles[Unit->Vehicle].bBlueLight = Order.bBlueLight;
	}
	if (Unit->NextGoal != INDEX_NONE)
	{
		Impl->Sim->ReleaseGoal(Unit->NextGoal);
		Unit->NextGoal = INDEX_NONE;
	}
	int32 Lane = INDEX_NONE;
	float S = 0;
	if (Impl->PlaceOf(Unit->Order, Impl->Set.Kinds[Unit->Kind].Roads, Lane, S))
	{
		Unit->NextGoal = Impl->Sim->AddGoal(Lane, S);
	}
	return true;
}

FHoamatUnitStatus UHoamatTrafficSubsystem::GetUnit(int32 UnitId) const
{
	FHoamatUnitStatus Out;
	if (const FHoamatTrafficImpl::FUnit* Unit = Impl ? Impl->Units.Find(UnitId) : nullptr)
	{
		Out.State = Unit->State;
		if (Unit->Vehicle != INDEX_NONE && Impl->Sim->Vehicles[Unit->Vehicle].Id == Unit->Id)
		{
			const FVehicle& V = Impl->Sim->Vehicles[Unit->Vehicle];
			Out.Vehicle = Impl->DescribeVehicle(Unit->Vehicle);
			Out.SecondsLeft = Unit->Goal != INDEX_NONE ? Impl->Sim->TimeToGoal(V.Path[V.On], V.S, Unit->Goal, Impl->Set.Kinds[V.Kind].Roads) : -1;
		}
	}
	return Out;
}

void UHoamatTrafficSubsystem::DismissUnit(int32 UnitId)
{
	FHoamatTrafficImpl::FUnit Unit;
	if (!Impl || !Impl->Units.RemoveAndCopyValue(UnitId, Unit))
	{
		return;
	}
	for (const int32 Goal : { Unit.Goal, Unit.NextGoal })
	{
		if (Goal != INDEX_NONE)
		{
			Impl->Sim->ReleaseGoal(Goal);
		}
	}
	if (Unit.Vehicle != INDEX_NONE && Impl->Sim->Vehicles[Unit.Vehicle].Id == Unit.Id)
	{
		FVehicle& V = Impl->Sim->Vehicles[Unit.Vehicle];
		V.bKeep = V.bBlueLight = false;
		V.Lights &= ~LightBlue;
		Impl->Sim->SetGoal(Unit.Vehicle, INDEX_NONE);
	}
}

FHoamatTrafficSave UHoamatTrafficSubsystem::GetSave() const
{
	FHoamatTrafficSave Save;
	if (Impl)
	{
		for (const FVehicle& V : Impl->Sim->Vehicles)
		{
			if (V.State == EDrive::Left && !V.bKeep)
			{
				Save.LeftKinds.Add(Impl->Set.Kinds[V.Kind].Name);
				Save.LeftLooks.Add(V.Look);
				Save.LeftPlaces.Add(ToWorld(V.Pose.P));
				Save.LeftYaws.Add(V.Pose.Yaw);
			}
		}
		Save.Closed = Impl->Closed;
	}
	return Save;
}

void UHoamatTrafficSubsystem::SetSave(const FHoamatTrafficSave& Save)
{
	if (!Impl)
	{
		return;
	}
	const TArray<FVector4> Old = Impl->Closed;
	for (const FVector4& C : Old)
	{
		CloseRoad(FVector(C), float(C.W), false);
	}
	for (const FVector4& C : Save.Closed)
	{
		CloseRoad(FVector(C), float(C.W), true);
	}
	for (int32 i = 0; i < Impl->Sim->Vehicles.Num(); ++i)
	{
		if (IsUsed(Impl->Sim->Vehicles[i]) && !Impl->Sim->Vehicles[i].bKeep)
		{
			Impl->Sim->RemoveVehicle(i);
		}
	}
	const int32 Count = FMath::Min(FMath::Min(Save.LeftKinds.Num(), Save.LeftLooks.Num()), FMath::Min(Save.LeftPlaces.Num(), Save.LeftYaws.Num()));
	for (int32 i = 0; i < Count; ++i)
	{
		const int32 Kind = Impl->FindKind(Save.LeftKinds[i]);
		if (Kind != INDEX_NONE)
		{
			Impl->PutThere(Kind, Save.LeftLooks[i], Save.LeftPlaces[i], Save.LeftYaws[i], false);
		}
	}
	Impl->bFilled = false;
}

FHoamatTrafficStats UHoamatTrafficSubsystem::GetStats() const
{
	FHoamatTrafficStats Out;
	if (Impl)
	{
		Out.Vehicles = Impl->Sim->NumVehicles;
		Out.Persons = Impl->Sim->NumWalkers;
		for (const FVehicle& V : Impl->Sim->Vehicles)
		{
			Out.Parked += V.State == EDrive::Parked;
		}
		const double Frames = double(FMath::Max<int64>(Impl->Frames, 1));
		Out.Simulation = float(Impl->SumSim / Frames * 1000);
		Out.Drawing = float(Impl->SumDraw / Frames * 1000);
		Out.Milliseconds = Out.Simulation + Out.Drawing;
		Out.Worst = float(Impl->Worst * 1000);
		Out.Real = Impl->Reals.Num();
		TArray<float> Times = Impl->Times;
		Times.Sort();
		if (Times.Num() > 0)
		{
			Out.Median = Times[Times.Num() / 2];
			Out.Most = Times[Times.Num() * 95 / 100];
		}
		if (Drawn)
		{
			Out.DrawingParts = Drawn->Seconds / Frames * 1000;
		}
	}
	return Out;
}

void UHoamatTrafficSubsystem::ResetStats()
{
	if (Impl)
	{
		Impl->SumSim = Impl->SumDraw = Impl->Worst = 0;
		Impl->Frames = 0;
		Impl->Times.Reset();
		if (Drawn)
		{
			Drawn->Seconds = FVector::ZeroVector;
		}
	}
}

// ---- IHoamatTravel ---------------------------------------------------------------------------------------

bool UHoamatTrafficSubsystem::StartTrip(const FHoamatTrip& Trip)
{
	if (!Impl || Trip.Person.IsNone())
	{
		return false;
	}
	const FHoamatTrafficImpl::FTrip* Old = Impl->Trips.Find(Trip.Person);
	if (Old && (Old->State == EHoamatTravelState::Waiting || Old->State == EHoamatTravelState::Moving || Old->State == EHoamatTravelState::Blocked || Old->bHeld))
	{
		Impl->End(Trip.Person, EHoamatTravelState::Interrupted);
	}
	FHoamatTrafficImpl::FTrip New;
	New.Trip = Trip;
	const bool bWay = Impl->Plan(New);
	New.State = bWay ? EHoamatTravelState::Waiting : EHoamatTravelState::NoWay;
	New.Last.State = New.State;
	New.Last.Position = Trip.From;
	New.Ended = Impl->Sim->Time;
	Impl->Trips.Add(Trip.Person, MoveTemp(New));
	if (!bWay)
	{
		TripChanged.Broadcast(Trip.Person, EHoamatTravelState::NoWay);
	}
	return bWay;
}

void UHoamatTrafficSubsystem::InterruptTrip(FName Person)
{
	FHoamatTrafficImpl::FTrip* T = Impl ? Impl->Trips.Find(Person) : nullptr;
	if (!T || T->bHeld || (T->State != EHoamatTravelState::Moving && T->State != EHoamatTravelState::Waiting && T->State != EHoamatTravelState::Blocked))
	{
		return;
	}
	T->bHeld = true;
	if (T->Walker != INDEX_NONE)
	{
		Impl->Sim->Walkers[T->Walker].State = EWalk::Held;
	}
	Impl->Change(Person, *T, EHoamatTravelState::Interrupted);
}

bool UHoamatTrafficSubsystem::ResumeTrip(FName Person)
{
	FHoamatTrafficImpl::FTrip* T = Impl ? Impl->Trips.Find(Person) : nullptr;
	if (!T || !T->bHeld)
	{
		return false;
	}
	T->bHeld = false;
	const bool bGone = T->Walker == INDEX_NONE && T->Vehicle == INDEX_NONE;
	if (T->Walker != INDEX_NONE && Impl->Sim->Walkers[T->Walker].State == EWalk::Held)
	{
		Impl->Sim->Walkers[T->Walker].State = EWalk::Walking;
	}
	Impl->Change(Person, *T, bGone ? EHoamatTravelState::Waiting : EHoamatTravelState::Moving);
	return true;
}

void UHoamatTrafficSubsystem::CancelTrip(FName Person)
{
	FHoamatTrafficImpl::FTrip* T = Impl ? Impl->Trips.Find(Person) : nullptr;
	if (T)
	{
		Impl->ReleaseTrip(*T, false);
		Impl->Trips.Remove(Person);
	}
}

FHoamatTripStatus UHoamatTrafficSubsystem::GetTrip(FName Person) const
{
	const FHoamatTrafficImpl::FTrip* T = Impl ? Impl->Trips.Find(Person) : nullptr;
	return T ? Impl->Status(*T) : FHoamatTripStatus();
}

float UHoamatTrafficSubsystem::EstimateTrip(const FHoamatTrip& Trip) const
{
	if (!Impl)
	{
		return -1;
	}
	const FNetwork& Net = Impl->Net;
	const float Straight = float(FVector::Dist2D(Trip.From, Trip.To)) / 100;
	if (Trip.Mode == EHoamatTravelMode::Drive || (Trip.Mode == EHoamatTravelMode::Any && Straight > 900))
	{
		// the length by road is about 1.35 times the straight one here, more towards the mountains
		int32 A = INDEX_NONE, B = INDEX_NONE;
		float SA = 0, SB = 0;
		if (Net.NearestLane(ToSim(Trip.From), 150, true, A, SA) && Net.NearestLane(ToSim(Trip.To), 150, true, B, SB))
		{
			const float Climb = FMath::Abs(float(Trip.To.Z - Trip.From.Z)) / 100;
			return (Straight * 1.35f + Climb * 8) / 11 * 1.35f + 30;
		}
		if (Trip.Mode == EHoamatTravelMode::Drive)
		{
			return -1;
		}
	}
	int32 From = INDEX_NONE, To = INDEX_NONE;
	float FromS = 0, ToS = 0, Length = 0;
	TArray<int32> Route;
	if (!Net.NearestWay(ToSim(Trip.From), 120, From, FromS) || !Net.NearestWay(ToSim(Trip.To), 120, To, ToS)
		|| !Impl->Sim->RouteOnFoot(From, FromS, To, ToS, Route, Length))
	{
		return -1;
	}
	return Length / FMath::Max(Trip.WalkSpeed, .5f) * 1.1f;
}

bool UHoamatTrafficSubsystem::GetRoute(const FHoamatTrip& Trip, TArray<FVector>& Points) const
{
	Points.Reset();
	int32 From = INDEX_NONE, To = INDEX_NONE;
	float FromS = 0, ToS = 0, Length = 0;
	TArray<int32> Route;
	if (!Impl || !Impl->Net.NearestWay(ToSim(Trip.From), 120, From, FromS) || !Impl->Net.NearestWay(ToSim(Trip.To), 120, To, ToS)
		|| !Impl->Sim->RouteOnFoot(From, FromS, To, ToS, Route, Length))
	{
		return false;
	}
	TArray<FVector3f> Line;
	Impl->Net.RoutePoints(From, FromS, To, ToS, Route, Line);
	Points.Add(Trip.From);
	for (const FVector3f& P : Line)
	{
		// ways share their ends
		const FVector Next = ToWorld(P);
		if (!Next.Equals(Points.Last(), 1))
		{
			Points.Add(Next);
		}
	}
	if (!Points.Last().Equals(Trip.To, 1))
	{
		Points.Add(Trip.To);
	}
	return true;
}

bool UHoamatTrafficSubsystem::IsOnRoad(const FVector& Point, bool& bCrossing) const
{
	bCrossing = false;
	return Impl && Impl->Net.IsOnRoad(ToSim(Point), bCrossing);
}

// ---- console ---------------------------------------------------------------------------------------------

#if !UE_BUILD_SHIPPING
namespace
{
	FVector PlayerPlace(const UWorld* World)
	{
		const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		return Player && Player->GetPawn() ? Player->GetPawn()->GetActorLocation() : FVector::ZeroVector;
	}

	FAutoConsoleCommandWithWorld StatsCommand(TEXT("Hoamat.Traffic.Stats"), TEXT("Logs numbers and times of the traffic and starts counting again"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(World))
			{
				const FHoamatTrafficStats S = Traffic->GetStats();
				UE_LOG(LogTemp, Display, TEXT("HOAMAT traffic vehicles %d parked %d persons %d ms %.3f (sim %.3f draw %.3f) median %.3f 95%% %.3f worst %.2f real %d"),
					S.Vehicles, S.Parked, S.Persons, S.Milliseconds, S.Simulation, S.Drawing, S.Median, S.Most, S.Worst, S.Real);
				Traffic->ResetStats();
				for (TActorIterator<AHoamatTrafficActor> It(World); It; ++It)
				{
					int32 Bikes = 0;
					const int32 Riders = It->RidersOnParked(Bikes);
					UE_LOG(LogTemp, Display, TEXT("HOAMAT traffic %s %d riders drawn on %d parked two-wheelers"), Riders == 0 ? TEXT("OK") : TEXT("FAIL"), Riders, Bikes);
				}
			}
		}));

	FAutoConsoleCommandWithWorld PanicCommand(TEXT("Hoamat.Traffic.Panic"), TEXT("Frightens everybody within 80 m"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(World))
			{
				Traffic->Frighten(PlayerPlace(World), 8000, 1);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs UnitCommand(TEXT("Hoamat.Traffic.Unit"), TEXT("Sends a unit after the player: Police, Ambulance, FireEngine"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(World))
			{
				FHoamatUnitOrder Order;
				Order.Kind = Args.Num() > 0 ? FName(*Args[0]) : FName(TEXT("Police"));
				Order.Target = World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr;
				UE_LOG(LogTemp, Display, TEXT("Traffic: unit %d"), Traffic->SendUnit(Order));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs HourCommand(TEXT("Hoamat.Traffic.Hour"), TEXT("Hour, month 1 to 12, weekend 0 or 1, wet 0 to 1"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(World))
			{
				FHoamatTrafficConditions C;
				C.Hour = Args.Num() > 0 ? FCString::Atof(*Args[0]) : C.Hour;
				C.Month = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : C.Month;
				C.bWeekend = Args.Num() > 2 && FCString::Atoi(*Args[2]) != 0;
				C.Wet = Args.Num() > 3 ? FCString::Atof(*Args[3]) : 0;
				C.bLamps = C.Hour < 7 || C.Hour > 18;
				Traffic->SetConditions(C);
			}
		}));
}
#endif
