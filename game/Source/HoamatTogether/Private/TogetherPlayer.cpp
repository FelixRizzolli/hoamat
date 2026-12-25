#include "TogetherLink.h"

#if WITH_HOAMAT_PLAYER

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HoamatHealth.h"
#include "HoamatPerson.h"
#include "HoamatPlayerControls.h"
#include "HoamatRide.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#if WITH_HOAMAT_SAVE
#include "HoamatProgress.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif

namespace
{
	/** A door counts as open from here on */
	constexpr float DoorOpen = 0.05f;

	/** The person of the player with the vehicles, tasks and progress */
	class FPlayerLink final : public FTogetherLink
	{
	public:
		explicit FPlayerLink(UHoamatTogetherSubsystem& InHub) : FTogetherLink(InHub)
		{
#if WITH_HOAMAT_DRIVING
			Hub.ForVehicles([this](AHoamatVehicle& Vehicle)
			{
				// the ride is added in the same moment, so look for it a little later
				Vehicle.GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(&Vehicle, [Car = &Vehicle] { Join(*Car); }));
			});
#endif
		}

		virtual ~FPlayerLink() override
		{
			if (Watched.IsValid())
			{
				Watched->OnKnockedOut.Remove(KnockedOut);
			}
		}

		virtual void TickSlow() override
		{
			const UHoamatPlayerControls* Controls = Find();
			const AHoamatPerson* Person = Controls ? Controls->GetPerson() : nullptr;
			UHoamatHealth* Health = Person ? Person->GetHealth() : nullptr;
			if (Health && Health != Watched)
			{
				Watched = Health;
				KnockedOut = Health->OnKnockedOut.AddWeakLambda(&Hub, [this](UHoamatHealth&, AActor*)
				{
#if WITH_HOAMAT_TASKS
					if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub))
					{
						Tasks->PlayerKnockedOut();
					}
#endif
				});
			}
#if WITH_HOAMAT_SAVE
			// the kilometres belong to the vehicle the player sits in now
			const AHoamatVehicle* Driven = Cast<AHoamatVehicle>(Hub.PlayerPawn());
			const FName Now = Driven && Driven->Data ? Driven->Data->GetFName() : NAME_None;
			if (Now != Vehicle)
			{
				Vehicle = Now;
				if (UHoamatProgressSubsystem* Progress = UHoamatProgressSubsystem::Get(&Hub))
				{
					Progress->SetVehicle(Now);
				}
			}
#endif
		}

		virtual FString Describe() const override
		{
			const UHoamatPlayerControls* Controls = Find();
			return FString::Printf(TEXT("player: %s"), !Controls ? TEXT("no controls") : Cast<AHoamatPerson>(Hub.PlayerPawn()) ? TEXT("on foot") : TEXT("not on foot"));
		}

	private:
		TWeakObjectPtr<UHoamatHealth> Watched;
		FDelegateHandle KnockedOut;
		FName Vehicle;

		UHoamatPlayerControls* Find() const
		{
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			return Player ? Player->FindComponentByClass<UHoamatPlayerControls>() : nullptr;
		}

#if WITH_HOAMAT_DRIVING
		static void Join(AHoamatVehicle& Car)
		{
			UHoamatRide* Ride = UHoamatRide::Of(&Car);
			if (!Ride)
			{
				return;
			}
			// door number and seat number are the same in both lists: driver, front, rear left, rear right
			const auto Number = [](const UHoamatRide& In, FName Seat)
			{
				return In.GetData().Seats.IndexOfByPredicate([Seat](const auto& One) { return One.Id == Seat; });
			};
			Ride->OnDoorMoved.AddWeakLambda(&Car, [Car = &Car, Number](UHoamatRide& In, FName Seat, float Open)
			{
				const int32 Index = Number(In, Seat);
				if (!In.GetData().Seats.IsValidIndex(Index))
				{
					return;
				}
				const FVector& Door = In.GetData().Seats[Index].Door;
				const bool bFront = Index < 2;
				const FName Part = bFront ? (Door.Y < 0 ? TEXT("DoorFL") : TEXT("DoorFR")) : (Door.Y < 0 ? TEXT("DoorRL") : TEXT("DoorRR"));
				if (Car->GetPartNames().Contains(Part))
				{
					Car->OpenPart(Part, Open > DoorOpen);
				}
			});
			Ride->OnSeatChanged.AddWeakLambda(&Car, [Car = &Car, Number](UHoamatRide& In, FName Seat, AHoamatPerson* Who)
			{
				const int32 Index = Number(In, Seat);
				if (Index < 0 || Index >= Car->GetNumSeats())
				{
					return;
				}
				if (Who)
				{
					Car->TakeSeat(Index, Who);
				}
				else if (AActor* Old = Car->GetPersonOn(Index))
				{
					Car->LeaveSeat(Old);
				}
			});
		}
#endif
	};
}

TUniquePtr<FTogetherLink> MakePlayerLink(UHoamatTogetherSubsystem& Hub)
{
	return MakeUnique<FPlayerLink>(Hub);
}

#else

TUniquePtr<FTogetherLink> MakePlayerLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
