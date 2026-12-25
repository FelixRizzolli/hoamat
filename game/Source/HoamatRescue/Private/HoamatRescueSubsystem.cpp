#include "HoamatRescueSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"
#include "HoamatRescueStage.h"
#include "HoamatRescueView.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	constexpr double Cm = 100;
}

/** Answers from this world; the rest is passed on to the game */
class UHoamatRescueSubsystem::FWorldLink final : public IRescueWorld
{
public:
	explicit FWorldLink(UWorld& InWorld) : World(InWorld) {}

	virtual int32 Drive(const FRescueOrder& Order) override { return Game ? Game->Drive(Order) : 0; }
	virtual void Redirect(int32 Id, const FRescueOrder& Order) override { if (Game) { Game->Redirect(Id, Order); } }
	virtual FRescueVehicle Vehicle(int32 Id) const override
	{
		FRescueVehicle Out;
		Out.bLost = true;
		return Game ? Game->Vehicle(Id) : Out;
	}
	virtual void Leave(int32 Id) override { if (Game) { Game->Leave(Id); } }
	virtual void CallVolunteers(const FVector& Station) override { if (Game) { Game->CallVolunteers(Station); } }
	virtual float Hour() const override { return Game ? Game->Hour() : 12; }
	virtual bool Weekend() const override { return Game && Game->Weekend(); }
	virtual bool Patient(const FVector& At, float Radius, FVector& Out) const override { return Game && Game->Patient(At, Radius, Out); }
	virtual void Carried(const FVector& At, bool bGone) override { if (Game) { Game->Carried(At, bGone); } }
	virtual void Way(const FVector& From, const FVector& To, TArray<FVector>& Out) const override { if (Game) { Game->Way(From, To, Out); } }

	virtual void Fires(const FVector& At, float Radius, TArray<FRescueFire>& Out) const override
	{
		if (const UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(&World))
		{
			for (const FFireSpot& Spot : Fire->GetCore().GetSpots())
			{
				if (FVector::Dist2D(Spot.At, At) < Radius)
				{
					Out.Add({ Spot.At + FVector(0, 0, FMath::Min(0.5 * Spot.Size.Z, 1.2)), Spot.Power });
				}
			}
		}
	}
	virtual void Water(const FVector& At, float Radius, float Litres) override
	{
		if (UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(&World))
		{
			Fire->Water(At * Cm, Radius * float(Cm), Litres);
		}
	}
	virtual FVector Wind() const override
	{
		UHoamatDestructionSubsystem* Break = World.GetSubsystem<UHoamatDestructionSubsystem>();
		return Break ? Break->GetGame().FireWeather(Player() * Cm).Wind : FVector::ZeroVector;
	}
	virtual bool Hydrant(const FVector& At, float Radius, FVector& Out) const override
	{
		UHoamatDestructionSubsystem* Break = World.GetSubsystem<UHoamatDestructionSubsystem>();
		double Best = Radius;
		if (Break)
		{
			// asked once by each engine, so all things may be looked at
			const FBreakCore& Things = Break->GetCore();
			const int32 Kind = Break->GetData().FindKind(TEXT("hydrant"));
			for (int32 i = 0; i < Things.NumSlots(); ++i)
			{
				const FBreakThing& One = Things.Get(i);
				const double Far = FVector::Dist2D(One.At, At);
				if (One.Kind == Kind && One.Stage < 2 && Far < Best)
				{
					Best = Far;
					Out = One.At;
				}
			}
		}
		return Best < Radius;
	}
	virtual float Ground(const FVector& At) const override
	{
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatRescueGround), false);
		// from just above the head: under a roof he stays on the floor
		const bool bHit = World.LineTraceSingleByObjectType(Hit, FVector(At.X * Cm, At.Y * Cm, At.Z * Cm + 180), FVector(At.X * Cm, At.Y * Cm, At.Z * Cm - 1500), FCollisionObjectQueryParams(ECC_WorldStatic), Query);
		return bHit ? float(Hit.ImpactPoint.Z / Cm) : float(At.Z);
	}
	virtual bool Threat(const FVector& At, FVector& Out) const override
	{
		bool bFound = false;
		for (const TPair<FVector, FVector>& One : Fast)
		{
			// metres it needs to get here, and how far it goes past
			const FVector To = At - One.Key;
			const double Speed = One.Value.Size2D();
			const FVector Way(One.Value.X / Speed, One.Value.Y / Speed, 0);
			const double Ahead = To.X * Way.X + To.Y * Way.Y;
			const double Side = To.Y * Way.X - To.X * Way.Y;
			if (Ahead > -1 && Ahead < 2 + 1.3 * Speed && FMath::Abs(Side) < 2)
			{
				Out = FVector(-Way.Y, Way.X, 0) * (Side < 0 ? -1.0 : 1.0);
				bFound = true;
			}
		}
		return bFound;
	}
	virtual FVector Player() const override
	{
		const APlayerController* One = World.GetFirstPlayerController();
		return Game && !One ? Game->Player() : One && One->GetPawn() ? One->GetPawn()->GetActorLocation() / Cm : FVector::ZeroVector;
	}

	/** Vehicles that move, once a frame */
	void LookAround()
	{
		Fast.Reset();
		if (const UHoamatDestructionSubsystem* Break = World.GetSubsystem<UHoamatDestructionSubsystem>())
		{
			Break->EachVehicle([this](const AActor* Actor, const FVector& At)
			{
				const FVector Speed = Actor ? Actor->GetVelocity() / Cm : FVector::ZeroVector;
				if (Speed.Size2D() > 2)
				{
					Fast.Add({ At / Cm, Speed });
				}
			});
		}
	}

	IRescueWorld* Game = nullptr;

private:
	UWorld& World;
	/** Place and speed */
	TArray<TPair<FVector, FVector>> Fast;
};

UHoamatRescueSubsystem::UHoamatRescueSubsystem() = default;
UHoamatRescueSubsystem::UHoamatRescueSubsystem(FVTableHelper& Helper) : Super(Helper) {}
UHoamatRescueSubsystem::~UHoamatRescueSubsystem() = default;

UHoamatRescueSubsystem* UHoamatRescueSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UHoamatRescueSubsystem>() : nullptr;
}

bool UHoamatRescueSubsystem::DoesSupportWorldType(const EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

void UHoamatRescueSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	Link = MakeUnique<FWorldLink>(InWorld);
	Core.Init(*Link);
	FActorSpawnParameters How;
	How.ObjectFlags |= RF_Transient;
	View = InWorld.SpawnActor<AHoamatRescueView>(How);
	View->Init(*this);
	FString Folder;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatRescueStage="), Folder))
	{
		InWorld.SpawnActor<AHoamatRescueStage>()->Play(Folder);
	}
}

void UHoamatRescueSubsystem::Deinitialize()
{
	Core = FRescueCore();
	Link.Reset();
	Super::Deinitialize();
}

void UHoamatRescueSubsystem::Connect(IRescueWorld* InGame)
{
	if (Link)
	{
		Link->Game = InGame;
	}
}

bool UHoamatRescueSubsystem::Takes(FName Kind)
{
	return Kind == TEXT("FireEngine") || Kind == TEXT("Ambulance") || Kind == TEXT("Officer");
}

namespace
{
	/** The map gives no height: from high above down to the first ground */
	FVector OnGround(const UWorld& World, const FVector2D& At)
	{
		FHitResult Hit;
		const FVector Top(At.X * Cm, At.Y * Cm, 400000);
		const bool bHit = World.LineTraceSingleByObjectType(Hit, Top, FVector(Top.X, Top.Y, -100000), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(HoamatRescueGround), false));
		return FVector(At.X, At.Y, bHit ? Hit.ImpactPoint.Z / Cm : 0);
	}
}

int32 UHoamatRescueSubsystem::Send(FName Kind, const FVector2D& From, const FVector2D& To, bool bFollow, bool bBlueLight)
{
	FRescueOrder Order;
	Order.Kind = Kind;
	Order.From = OnGround(*GetWorld(), From);
	Order.To = OnGround(*GetWorld(), To);
	Order.bFollow = bFollow;
	Order.bBlueLight = bBlueLight;
	return Core.Send(Order);
}

void UHoamatRescueSubsystem::Change(int32 Unit, const FVector2D& To, bool bFollow, bool bBlueLight)
{
	FRescueOrder Order;
	Order.To = OnGround(*GetWorld(), To);
	Order.bFollow = bFollow;
	Order.bBlueLight = bBlueLight;
	Core.Change(Unit, Order);
}

void UHoamatRescueSubsystem::Dismiss(int32 Unit)
{
	Core.Dismiss(Unit);
}

void UHoamatRescueSubsystem::Tick(float DeltaSeconds)
{
	const double Start = FPlatformTime::Seconds();
	if (Link && Core.GetUnits().Num() > 0)
	{
		Link->LookAround();
		Core.Tick(DeltaSeconds);
		static const TCHAR* Names[] = { TEXT("Alarm"), TEXT("Driving"), TEXT("Working"), TEXT("Packing"), TEXT("Finished"), TEXT("Leaving"), TEXT("Lost") };
		TArray<TTuple<int32, FName, uint8, FVector>> News;
		for (const FRescueUnit& Unit : Core.GetUnits())
		{
			const uint8 Phase = uint8(Unit.Phase);
			const uint8* Known = Told.Find(Unit.Id);
			if (!Known || *Known != Phase)
			{
				Told.Add(Unit.Id, Phase);
				News.Emplace(Unit.Id, Unit.Order.Kind, Phase, Core.PlaceOf(Unit) * Cm);
			}
		}
		for (auto It = Told.CreateIterator(); It; ++It)
		{
			if (!Core.Find(It.Key()))
			{
				It.RemoveCurrent();
			}
		}
		// whoever hears this may send and dismiss
		for (const TTuple<int32, FName, uint8, FVector>& One : News)
		{
			OnChanged.Broadcast(One.Get<0>(), One.Get<1>(), Names[One.Get<2>()], One.Get<3>());
		}
	}
	LastMilliseconds = float((FPlatformTime::Seconds() - Start) * 1000);
}
