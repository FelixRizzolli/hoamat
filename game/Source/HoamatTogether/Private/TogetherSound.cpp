#include "TogetherLink.h"

#if WITH_HOAMAT_SOUND

#include "Engine/World.h"
#include "EngineUtils.h"
#include "HoamatRadioSubsystem.h"
#include "HoamatSoundSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleSound.h"
#if WITH_HOAMAT_SAVE
#include "HoamatSettings.h"
#endif
#if WITH_HOAMAT_DRIVING
#include "HoamatVehicleData.h"
#include "HoamatVehicleTypes.h"
#endif
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatPerson.h"
#include "HoamatRide.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
#endif

namespace
{
	/** The stations look at the world this often, seconds */
	constexpr float TellRadio = 60;
	/** Strength 1 of a hit, km/h */
	constexpr float FullImpact = 60;

	class FSoundLink final : public FTogetherLink
	{
	public:
		FSoundLink(UHoamatTogetherSubsystem& InHub, UHoamatSoundSubsystem& InSound) : FTogetherLink(InHub), Sound(&InSound), Radio(InHub.GetWorld()->GetSubsystem<UHoamatRadioSubsystem>())
		{
			Heard = Hub.OnDeed.AddLambda([this](FName What, const FVector&)
			{
				if (Radio.IsValid())
				{
					Radio->AddEvent(What);
				}
			});
#if WITH_HOAMAT_SAVE
			if (UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(&Hub))
			{
				struct FArgs { FName Id; };
				Hub.Listen<FArgs>(Settings->OnChanged, [this](const FArgs& In)
				{
					if (In.Id.ToString().StartsWith(TEXT("volume_")))
					{
						ReadVolumes();
					}
				});
				ReadVolumes();
			}
#endif
#if WITH_HOAMAT_SKY
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(&Hub))
			{
				struct FArgs { FHoamatLightning Lightning; };
				Hub.Listen<FArgs>(Sky->OnLightning, [this](const FArgs& In)
				{
					if (Sound.IsValid())
					{
						Sound->PlayThunder(In.Lightning.Location);
					}
				});
			}
#endif
#if WITH_HOAMAT_DRIVING
			Hub.ForVehicles([this](AHoamatVehicle& Vehicle) { Join(Vehicle); });
#endif
#if WITH_HOAMAT_PLAYER
			for (TActorIterator<AHoamatPerson> It(Hub.GetWorld()); It; ++It)
			{
				Join(**It);
			}
			PersonCame = Hub.GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda([this](AActor* Actor)
			{
				if (AHoamatPerson* Person = Cast<AHoamatPerson>(Actor))
				{
					Join(*Person);
				}
			}));
#endif
		}

		virtual ~FSoundLink() override
		{
			Hub.OnDeed.Remove(Heard);
			if (PersonCame.IsValid() && Hub.GetWorld())
			{
				Hub.GetWorld()->RemoveOnActorSpawnedHandler(PersonCame);
			}
		}

		virtual FString Describe() const override
		{
			return Sound.IsValid() ? TEXT("sound: ") + Sound->Describe() + (Radio.IsValid() ? TEXT("; radio: ") + Radio->Describe() : FString()) : FString(TEXT("sound: gone"));
		}

		virtual void TickSlow() override
		{
			if (!Sound.IsValid())
			{
				return;
			}
			const FTogetherWeather Weather = Hub.Weather(Sound->GetListener());
			FHoamatSoundConditions To;
			To.Time = Hub.Now();
			To.ClockSpeed = Hub.ClockSpeed();
			To.SunHeight = Weather.SunHeight;
			To.Celsius = Weather.Celsius;
			To.Wind = Weather.Wind;
			To.Rain = Weather.Rain;
			To.WetGround = Weather.Wet;
			To.Snow = Weather.Snow;
			Sound->SetConditions(To);

			UntilRadio -= 1;
			if (UntilRadio <= 0 && Radio.IsValid())
			{
				UntilRadio = TellRadio;
				FHoamatRadioWorld World;
				World.Weather = Weather.Kind;
#if WITH_HOAMAT_PEOPLE
				if (const UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(&Hub); People && People->GetData())
				{
					World.TownReputation = People->GetTownOpinion(TEXT("montan"));
					for (const FPeopleHook& Hook : People->GetData()->Hooks)
					{
						World.Hooks.Add(Hook.Id, People->GetHookState(Hook.Id));
					}
				}
#endif
				Radio->SetWorld(World);
			}
		}

	private:
		TWeakObjectPtr<UHoamatSoundSubsystem> Sound;
		TWeakObjectPtr<UHoamatRadioSubsystem> Radio;
		FDelegateHandle Heard;
		FDelegateHandle PersonCame;
		float UntilRadio = 0;

#if WITH_HOAMAT_SAVE
		void ReadVolumes()
		{
			const UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(&Hub);
			if (!Settings || !Sound.IsValid())
			{
				return;
			}
			FHoamatSoundSettings To;
			// the settings turn down the whole device with volume_master already
			To.Master = 1;
			To.Engine = Settings->GetNumber(TEXT("volume_vehicles"));
			To.World = Settings->GetNumber(TEXT("volume_ambience"));
			To.Speech = Settings->GetNumber(TEXT("volume_voice"));
			To.Music = Settings->GetNumber(TEXT("volume_music"));
			Sound->ApplySettings(To);
		}
#endif

#if WITH_HOAMAT_DRIVING
		void Join(AHoamatVehicle& Vehicle)
		{
			// the sound module adds its part to every vehicle by itself, but perhaps later than now
			UHoamatVehicleSound* Voice = Vehicle.FindComponentByClass<UHoamatVehicleSound>();
			const bool bNew = !Voice;
			if (bNew)
			{
				Voice = NewObject<UHoamatVehicleSound>(&Vehicle, TEXT("VehicleSound"));
			}
			Voice->bImpactsReported = true;
			Voice->Reader = [Car = TWeakObjectPtr<AHoamatVehicle>(&Vehicle)](FHoamatVehicleSoundState& State)
			{
				if (Car.IsValid())
				{
					Read(*Car, State);
				}
			};
			if (bNew)
			{
				Voice->RegisterComponent();
			}

			const TWeakObjectPtr<UHoamatVehicleSound> Weak = Voice;
			struct FHit { AHoamatVehicle* Vehicle; FHoamatImpact Impact; };
			Hub.Listen<FHit>(Vehicle.OnImpact, [Weak](const FHit& In) { if (Weak.IsValid()) { Weak->Impact(TEXT("Metal"), In.Impact.Strength / FullImpact, In.Impact.Location); } });
			Hub.Listen<FHit>(Vehicle.OnGlassBroken, [Weak](const FHit& In) { if (Weak.IsValid()) { Weak->Impact(TEXT("Glass"), FMath::Max(0.4f, In.Impact.Strength / FullImpact), In.Impact.Location); } });
#if WITH_HOAMAT_PLAYER
			// the ride is added by the game in the same moment, so look for it a little later
			Vehicle.GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Voice, [Voice, Car = &Vehicle]
			{
				if (UHoamatRide* Ride = UHoamatRide::Of(Car))
				{
					TSharedRef<TMap<FName, bool>> Opened = MakeShared<TMap<FName, bool>>();
					Ride->OnDoorMoved.AddWeakLambda(Voice, [Voice, Opened](UHoamatRide&, FName Seat, float Open)
					{
						bool& bOpen = Opened->FindOrAdd(Seat);
						if ((Open > 0.02f) != bOpen)
						{
							bOpen = !bOpen;
							Voice->PlayDoor(bOpen);
						}
					});
				}
			}));
#endif
		}

		static void Read(const AHoamatVehicle& Vehicle, FHoamatVehicleSoundState& State)
		{
			const FHoamatVehicleTelemetry& Now = Vehicle.GetTelemetry();
			State.Rpm = Now.RPM;
			State.Load = Now.Load;
			State.Gear = Now.Gear;
			// a parked car is silent; without a driver only a pedal that somebody holds down makes it run
			State.bEngineOn = Now.bRunning && (Vehicle.HasDriver() || Now.Throttle > 0);
			State.bHandbrake = Now.bHandbrake;
			State.bHorn = Vehicle.ActorHasTag(TogetherHornTag);
			State.bIndicator = Vehicle.GetBlinker() != 0;
			State.Siren = Vehicle.IsBlueLightOn() ? FName(TEXT("RescueSiren")) : NAME_None;
			State.Velocity = Vehicle.GetVelocity();
			State.Slip = State.FlatTyre = State.SuspensionHit = 0;
			int32 Touching = 0;
			float Turning = 0;
			for (const FHoamatWheelTelemetry& Wheel : Now.Wheels)
			{
				State.Slip = FMath::Max(State.Slip, Wheel.SlideSpeed * 100);
				Turning = FMath::Max(Turning, FMath::Abs(Wheel.RollSpeed));
				State.FlatTyre = FMath::Max(State.FlatTyre, 1 - Wheel.Air);
				State.SuspensionHit = FMath::Max(State.SuspensionHit, FMath::Clamp((FMath::Abs(Wheel.TravelSpeed) - 60) / 200, 0.f, 1.f));
				if (Wheel.bContact)
				{
					++Touching;
					State.Surface = FName(*StaticEnum<EHoamatSurface>()->GetNameStringByValue(int64(Wheel.Surface)));
				}
			}
			State.Contact = Now.Wheels.IsEmpty() ? 1 : float(Touching) / Now.Wheels.Num();
			State.Damage = 1 - Vehicle.GetDamage().Engine;
			const FHoamatVehicleDamage& Damage = Vehicle.GetDamage();
			State.Fire = Damage.Fire > 0 && !Damage.bBurntOut ? FMath::Clamp(Damage.Fire / 6, 0.2f, 1.f) : 0;
			if (!Vehicle.Data)
			{
				return;
			}
			const float Radius = Vehicle.Data->Axles.IsEmpty() ? 0.3f : FMath::Max(Vehicle.Data->Axles[0].Radius / 100, 0.1f);
			State.ShaftRpm = Turning / Radius * 60 / (2 * UE_PI) * Vehicle.Data->FinalRatio;
			State.Inside = 0;
			if (const UHoamatSoundSubsystem* Sounds = Vehicle.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>(); Sounds && Vehicle.Data->InteriorMesh)
			{
				// a camera in the middle of the body looks out of the cabin
				const FVector Ear = Vehicle.GetActorTransform().InverseTransformPositionNoScale(Sounds->GetListener());
				const FVector Half = Vehicle.Data->BoxSize / 2;
				State.Inside = FMath::Abs(Ear.X) < Half.X * 0.7 && FMath::Abs(Ear.Y) < Half.Y && Ear.Z > -Half.Z && Ear.Z < Half.Z + 40 ? 1 : 0;
			}
		}
#endif

#if WITH_HOAMAT_PLAYER
		void Join(AHoamatPerson& Person)
		{
			Person.OnStep.AddWeakLambda(Sound.Get(), [this](AHoamatPerson&, const FVector& Where, FName Ground, float Speed)
			{
				if (Sound.IsValid())
				{
					Sound->PlayStep(Ground, Where, Speed);
				}
			});
		}
#endif
	};
}

TUniquePtr<FTogetherLink> MakeSoundLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>();
	if (!Sound)
	{
		return nullptr;
	}
	return MakeUnique<FSoundLink>(Hub, *Sound);
}

#else

TUniquePtr<FTogetherLink> MakeSoundLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
