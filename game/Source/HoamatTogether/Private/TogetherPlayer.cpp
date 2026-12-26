#include "TogetherLink.h"

#if WITH_HOAMAT_PLAYER

#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EngineUtils.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "HoamatHealth.h"
#include "HoamatInteractor.h"
#include "HoamatPerson.h"
#include "HoamatPersonMovement.h"
#include "HoamatPlayerControls.h"
#include "HoamatRide.h"
#include "HoamatRider.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "InputAction.h"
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
	/** Deeper than this below the ground nobody comes out by himself, cm */
	constexpr float FallTooFar = 5000;
	/** So far down a ground is looked for */
	constexpr float FallDepth = 100000;
	constexpr float FallSpeed = 800;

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
			CatchFall();
			ListenToKeys();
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
		/** The last place where the vehicle of the player stood or drove on the ground */
		TWeakObjectPtr<AHoamatVehicle> SafeCar;
		FVector SafePlace = FVector::ZeroVector;
		float SafeYaw = 0;

		TWeakObjectPtr<UEnhancedInputComponent> Heard;
		TWeakObjectPtr<AHoamatPerson> Asked;

		/** The log tells which presses arrived and what they met. Without a line here the press was lost on the way. */
		void ListenToKeys()
		{
			UHoamatPlayerControls* Controls = Find();
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			UEnhancedInputComponent* Input = Player ? Cast<UEnhancedInputComponent>(Player->InputComponent) : nullptr;
			if (Input && Controls && Heard != Input)
			{
				TArray<UObject*> Inside;
				GetObjectsWithOuter(Controls, Inside, EGetObjectsFlags::None);
				for (UObject* One : Inside)
				{
					const UInputAction* Action = Cast<UInputAction>(One);
					if (Action && (Action->GetName() == TEXT("IA_Use") || Action->GetName() == TEXT("IA_Vehicle") || Action->GetName() == TEXT("IA_GetOut")))
					{
						Heard = Input;
						Input->BindActionInstanceLambda(Action, ETriggerEvent::Started, [this, Name = Action->GetName()](const FInputActionInstance&) { KeyArrived(Name); });
					}
				}
			}
			if (AHoamatPerson* Person = Controls ? Controls->GetPerson() : nullptr; Person && Asked != Person)
			{
				Asked = Person;
				Person->GetRider()->OnRefused.AddWeakLambda(&Hub, [](const FText& Why) { UE_LOG(LogHoamatTogether, Log, TEXT("KEY the vehicle refuses: %s"), *Why.ToString()); });
			}
		}

		void KeyArrived(const FString& Name) const
		{
			FString Can;
			if (const AHoamatPerson* Person = Cast<AHoamatPerson>(Hub.PlayerPawn()))
			{
				for (const FHoamatPrompt& One : Person->GetInteractor()->GetPrompts())
				{
					Can += FString::Printf(TEXT(" [%s %s %s]"), *One.Action.ToString(), *One.Verb.ToString(), *One.Subject.ToString());
				}
				Can += FString::Printf(TEXT(", state %d"), int32(Person->GetPersonState()));
			}
			UE_LOG(LogHoamatTogether, Log, TEXT("KEY %s arrived in frame %llu, %s, prompts:%s"), *Name, GFrameCounter, *GetNameSafe(Hub.PlayerPawn()), *Can);
		}

		/** Below the world there is nothing to fall on. Then the player goes back to the last safe place. */
		void CatchFall()
		{
			APawn* Pawn = Hub.PlayerPawn();
			if (!Pawn)
			{
				return;
			}
			AHoamatPerson* Person = Cast<AHoamatPerson>(Pawn);
			AHoamatVehicle* Car = Cast<AHoamatVehicle>(Pawn);
			// a jump holds him, and who lies cannot be put back on his feet yet
			if (Hub.IsJumping() || (Person && Person->GetPersonState() != EHoamatPersonState::OnFoot))
			{
				return;
			}
			const FVector At = Person ? Person->GetBodyLocation() : Pawn->GetActorLocation();
			FHitResult Below;
			const FCollisionQueryParams Query(NAME_None, true, Pawn);
			if (Hub.GetWorld()->LineTraceSingleByObjectType(Below, At + FVector(0, 0, 100), At - FVector(0, 0, FallDepth), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				if (Car && At.Z - Below.ImpactPoint.Z < 250 && Car->GetActorUpVector().Z > 0.7)
				{
					SafeCar = Car;
					SafePlace = Below.ImpactPoint;
					SafeYaw = Car->GetActorRotation().Yaw;
				}
				return;
			}
			FVector Surface;
			const bool bUnder = Hub.FindGround(FVector2D(At), Surface, Pawn) && Surface.Z - At.Z > FallTooFar;
			const FVector Back = Person ? Person->GetPersonMovement()->GetLastDry() : SafeCar == Car ? SafePlace : FVector::ZeroVector;
			if (Pawn->GetVelocity().Z > -FallSpeed || Back.IsZero() || !(bUnder || Back.Z - At.Z > FallTooFar))
			{
				return;
			}
			++Hub.Rescues;
			UE_LOG(LogHoamatTogether, Warning, TEXT("The player fell through the ground at (%.0f, %.0f), %.0f m deep, and goes back to (%.0f, %.0f, %.0f). He was at height %.1f with %.1f m/s down, the map there is %s, a surface is %s, state %d"),
				At.X / 100, At.Y / 100, ((bUnder ? Surface.Z : Back.Z) - At.Z) / 100, Back.X / 100, Back.Y / 100, Back.Z / 100, At.Z / 100, -Pawn->GetVelocity().Z / 100,
				Hub.IsGroundLoaded(FVector2D(At)) ? TEXT("loaded") : TEXT("NOT loaded"), bUnder ? TEXT("far above him") : TEXT("not far above him"), Person ? int32(Person->GetPersonState()) : -1);
			if (Person)
			{
				Person->FellOutOfWorld(*GetDefault<UDamageType>());
			}
			else if (Car)
			{
				Car->PlaceOnGround(Back, FRotator(0, SafeYaw, 0));
			}
		}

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
