#include "TogetherLink.h"

#if WITH_HOAMAT_DESTRUCTION

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatDestructionGame.h"
#include "HoamatDestructionSubsystem.h"
#include "HoamatFireSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#if WITH_HOAMAT_SAVE
#include "HoamatDamage.h"
#include "HoamatSaveSubsystem.h"
#endif
#if WITH_HOAMAT_SOUND
#include "HoamatSoundSubsystem.h"
#endif
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "HoamatHealth.h"
#include "HoamatPerson.h"
#include "HoamatPlayerWorld.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTrafficSubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
#endif

namespace
{
	/** What is only damaged mends by itself after so many seconds of playtime */
	constexpr float Mends = 1800;

	class FDestructionLink final : public FTogetherLink, public IHoamatDestructionGame
	{
	public:
		FDestructionLink(UHoamatTogetherSubsystem& InHub, UHoamatDestructionSubsystem& InBreak) : FTogetherLink(InHub), Break(&InBreak)
		{
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				Changed = List->OnChanged.AddLambda([this](const FHoamatBroken& Thing)
				{
					if (Thing.Stage == 0 && Break.IsValid())
					{
						Break->RepairThing(Thing.Id);
					}
				});
				Loaded = List->OnReloaded.AddLambda([this] { if (Break.IsValid()) { Break->CompareAll(); } });
			}
#endif
#if WITH_HOAMAT_PEOPLE && WITH_HOAMAT_TASKS
			if (UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(Hub.GetWorld()))
			{
				struct FSeen { FHoamatCrimeSeen Seen; };
				Hub.Listen<FSeen>(People->OnCrimeSeen, [this](const FSeen& In)
				{
					// somebody finished the call to the fire brigade: the engine comes sooner
					UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub);
					const UHoamatFireSubsystem* Fire = UHoamatFireSubsystem::Get(&Hub);
					if (!Tasks || !Fire || In.Seen.Crime.Kind != EHoamatCrime::Fire || !In.Seen.bCalledPolice)
					{
						return;
					}
					for (const FHoamatFireInfo& One : Fire->GetFires())
					{
						if (FVector::Dist2D(One.Place, In.Seen.Crime.Location) < 8000)
						{
							Tasks->ReportFire(One.Fire, One.Place, One.Size, true);
						}
					}
				});
			}
#endif
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Struck = Persons->OnStruck.AddLambda([this](const FHitResult& Hit, bool bShoved, AHoamatPerson* By) { if (Break.IsValid()) { Break->Struck(Hit, bShoved, By); } });
			}
#endif
#if WITH_HOAMAT_SAVE
			if (UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(&Hub))
			{
				const TWeakObjectPtr<UHoamatFireSubsystem> Fire = UHoamatFireSubsystem::Get(&Hub);
				Save->RegisterStruct<FHoamatFireSave>(TEXT("fire"), 1, [Fire] { return Fire.IsValid() ? Fire->GetSave() : FHoamatFireSave(); },
					[Fire](const FHoamatFireSave* In, int32) { if (Fire.IsValid()) { Fire->SetSave(In ? *In : FHoamatFireSave()); } });
			}
#endif
			InBreak.SetGame(this);
		}

		virtual ~FDestructionLink() override
		{
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				List->OnChanged.Remove(Changed);
				List->OnReloaded.Remove(Loaded);
			}
			if (UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(&Hub))
			{
				Save->UnregisterBlock(TEXT("fire"));
			}
#endif
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				Persons->OnStruck.Remove(Struck);
			}
#endif
			if (Break.IsValid())
			{
				Break->SetGame(nullptr);
			}
		}

#if WITH_HOAMAT_SAVE
		virtual int64 MakeId(FName Kind, const FVector& BuiltAt) const override { return UHoamatDamageSubsystem::MakeId(Kind, BuiltAt); }
		virtual void Remember(int64 Id, const FVector& Place, uint8 Stage, float Yaw, bool bCrew) override
		{
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				List->Break(Id, Place, Stage, Yaw, bCrew ? -1 : Mends);
			}
		}
		virtual bool Recall(int64 Id, uint8& Stage, float& Yaw) const override
		{
			const UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub);
			const FHoamatBroken* One = List ? List->Find(Id) : nullptr;
			if (One)
			{
				// 3 is burnt
				Stage = FMath::Min<uint8>(One->Stage, 3);
				Yaw = One->Yaw;
			}
			return One != nullptr;
		}
		virtual void Forget(int64 Id) override
		{
			UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub);
			if (List && List->Find(Id))
			{
				List->Repair(Id);
			}
		}
#endif

		virtual void Broken(FName Repair, int64 Id, const FVector& Place, bool bPlayer) override
		{
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub))
			{
				// witnesses make it known; without people the job list and the radio know it at once
				Tasks->ReportBroken(Repair, Id, Place, bPlayer && !WITH_HOAMAT_PEOPLE, bPlayer);
			}
#endif
			if (bPlayer)
			{
				ByPlayer += 1;
				Where = Place;
			}
		}

		/** One crime for all that broke in this second, not one for every post. Witnesses call the police. */
		virtual void TickSlow() override
		{
#if WITH_HOAMAT_PEOPLE
			UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(Hub.GetWorld());
			if (People && ByPlayer > 0)
			{
				FHoamatCrime Crime;
				Crime.Kind = EHoamatCrime::Damage;
				Crime.Location = Where;
				Crime.Severity = FMath::Min(6.f, 1.5f + FMath::Sqrt(float(ByPlayer)));
				People->ReportCrime(Crime);
			}
#endif
			ByPlayer = 0;
		}

#if WITH_HOAMAT_SOUND
		virtual void PlayImpact(FName Material, const FVector& Place, float Strength) override
		{
			if (UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>())
			{
				Sound->PlayImpact(Material, Place, Strength);
			}
		}
		virtual void PlayExplosion(const FVector& Place, float Strength) override
		{
			if (UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>())
			{
				Sound->PlayExplosion(Place, Strength);
			}
		}
		virtual void PlayLasting(FName Key, FName Bed, const FVector& Place, bool bOn) override
		{
			if (UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>())
			{
				bOn ? Sound->SetLasting(Key, Bed, Place, 1) : Sound->EndLasting(Key);
			}
		}
#endif

		virtual void Danger(const FVector& Place, float Radius, AActor* By) override
		{
#if WITH_HOAMAT_PLAYER
			if (UHoamatPlayerWorld* Persons = Hub.GetWorld()->GetSubsystem<UHoamatPlayerWorld>())
			{
				// whoever passes OnDanger on to people and traffic does it for this too
				Persons->OnDanger.Broadcast(Place, Radius, By);
				return;
			}
#endif
#if WITH_HOAMAT_TRAFFIC
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(Hub.GetWorld()))
			{
				Traffic->Frighten(Place, Radius);
			}
#endif
		}

#if WITH_HOAMAT_DRIVING
		virtual void VehicleHit(AActor* Actor, const FVector& Place, const FVector& Direction, float Kmh) override
		{
			if (AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Actor))
			{
				Vehicle->Damage(Place, Direction, Kmh);
			}
		}
		virtual float Throttle(const AActor* Actor) const override
		{
			const AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Actor);
			if (!Vehicle)
			{
				return 0;
			}
			const auto& Now = Vehicle->GetTelemetry();
			return Now.Gear < 0 ? -Now.Throttle : Now.Throttle;
		}
#endif
		// TODO LampChanged: the lights of the street lamps belong to the roads

		// --- fire

#if WITH_HOAMAT_SKY
		virtual FFireWeather FireWeather(const FVector& Place) const override
		{
			FFireWeather Out;
			if (const UHoamatSkySubsystem* Sky = Hub.GetWorld()->GetSubsystem<UHoamatSkySubsystem>())
			{
				const FHoamatFireWeather Now = Sky->GetFireWeather(Place);
				Out.Damping = Now.Damping;
				Out.Ignition = Now.Ignition;
				Out.Wind = Now.Wind / 100;
			}
			return Out;
		}
#endif
#if WITH_HOAMAT_SOUND
		/** The name of the ground comes from the sound; how dry it is, the sky says with Ignition */
		virtual float DryGrass(const FVector& Place) const override
		{
			const FIntPoint Square(FMath::FloorToInt32(Place.X / 300), FMath::FloorToInt32(Place.Y / 300));
			if (const float* Before = Ground.Find(Square))
			{
				return *Before;
			}
			float Dry = 0;
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatFireGround), false);
			Query.bReturnPhysicalMaterial = true;
			const UHoamatSoundSubsystem* Sound = Hub.GetWorld()->GetSubsystem<UHoamatSoundSubsystem>();
			if (Sound && Hub.GetWorld()->LineTraceSingleByObjectType(Hit, Place + FVector(0, 0, 200), Place - FVector(0, 0, 400), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				const FName Name = Sound->GroundOf(Hit);
				Dry = Name == TEXT("Grass") ? 0.6f : Name == TEXT("Forest") ? 0.5f : 0;
			}
			if (Ground.Num() > 4000)
			{
				Ground.Reset();
			}
			Ground.Add(Square, Dry);
			return Dry;
		}
#endif
		virtual void FireBegan(int32 Fire, const FVector& Place, bool bPlayer) override
		{
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub))
			{
				// not noticed: the desk waits until somebody sees the smoke
				Tasks->ReportFire(Fire, Place, 0.5f, false);
			}
#endif
#if WITH_HOAMAT_PEOPLE
			UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(Hub.GetWorld());
			if (People)
			{
				// without a culprit people still see it and call the fire brigade.
				FHoamatCrime Crime;
				Crime.Kind = EHoamatCrime::Fire;
				Crime.Location = Place;
				Crime.Severity = 8;
				Crime.bByPlayer = bPlayer;
				People->ReportCrime(Crime);
			}
#endif
		}
#if WITH_HOAMAT_DRIVING
		virtual void VehicleBurns(AActor* Actor) override
		{
			if (AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Actor))
			{
				Vehicle->Ignite();
			}
		}
#endif
#if WITH_HOAMAT_PLAYER
		virtual void PlayerHeat(float Heat) override
		{
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			UHoamatHealth* Health = Player && Player->GetPawn() ? Player->GetPawn()->FindComponentByClass<UHoamatHealth>() : nullptr;
			if (Health)
			{
				Health->Hurt(3 * Heat, nullptr);
			}
		}
#endif

		virtual FString Describe() const override
		{
			return FString::Printf(TEXT("destruction: %d things"), Break.IsValid() ? Break->GetCounts().Things : 0);
		}

	private:
		TWeakObjectPtr<UHoamatDestructionSubsystem> Break;
		FDelegateHandle Changed, Loaded, Struck;
		FVector Where = FVector::ZeroVector;
		int32 ByPlayer = 0;
		/** Squares of 3 m: how well they burn */
		mutable TMap<FIntPoint, float> Ground;
	};
}

TUniquePtr<FTogetherLink> MakeDestructionLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(&Hub);
	return Break ? TUniquePtr<FTogetherLink>(new FDestructionLink(Hub, *Break)) : nullptr;
}

#else

TUniquePtr<FTogetherLink> MakeDestructionLink(UHoamatTogetherSubsystem& Hub)
{
	return nullptr;
}

#endif
