#include "TogetherLink.h"

#if WITH_HOAMAT_SAVE

#include "Engine/World.h"
#include "EngineUtils.h"
#include "HoamatSaveSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "HoamatVehicleData.h"
#include "Misc/Base64.h"
#include "TogetherFade.h"
#include "TogetherSaveTypes.h"
#if WITH_HOAMAT_SOUND
#include "HoamatRadioSubsystem.h"
#endif
#if WITH_HOAMAT_TASKS
#include "HoamatTasksSubsystem.h"
#endif
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_TRAFFIC
#include "HoamatTrafficSubsystem.h"
#endif
#if WITH_HOAMAT_ANIMALS
#include "HoamatAnimalsSubsystem.h"
#endif
#if WITH_HOAMAT_DRIVING
#include "HoamatVehicleTypes.h"
#endif
#if WITH_HOAMAT_PLAYER
#include "GameFramework/PlayerController.h"
#include "HoamatPerson.h"
#include "HoamatPlayerControls.h"
#endif

namespace
{
	/** Registers the data of all modules. The order matters when loading: the clock first, the player last. */
	class FSaveLink final : public FTogetherLink
	{
	public:
		FSaveLink(UHoamatTogetherSubsystem& InHub, UHoamatSaveSubsystem& InSave) : FTogetherLink(InHub), Save(&InSave)
		{
#if WITH_HOAMAT_SKY
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(&Hub))
			{
				const TWeakObjectPtr<UHoamatSkySubsystem> Weak = Sky;
				const FHoamatSkySave Fresh = Sky->GetSave();
				Add<FHoamatSkySave>(TEXT("sky"), [Weak] { return Weak->GetSave(); }, [Weak, Fresh](const FHoamatSkySave* In) { Weak->SetSave(In ? *In : Fresh); }, Sky);
			}
#endif
			Add<FTogetherClockSave>(TEXT("clock"), [this] { return FTogetherClockSave{ Hub.Now() }; },
				[this](const FTogetherClockSave* In) { Hub.SetOwnClock(In ? In->Time : FTogetherClockSave().Time); }, &Hub);
#if WITH_HOAMAT_PEOPLE
			if (UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(&Hub); People && People->GetSim())
			{
				const TWeakObjectPtr<UHoamatPeopleSubsystem> Weak = People;
				Add<FHoamatPeopleState>(TEXT("people"), [Weak] { return Weak->CaptureState(); }, [Weak](const FHoamatPeopleState* In) { Weak->RestoreState(In); }, People);
			}
#endif
#if WITH_HOAMAT_TRAFFIC
			if (UHoamatTrafficSubsystem* Traffic = UHoamatTrafficSubsystem::Get(Hub.GetWorld()); Traffic && Traffic->IsRunning())
			{
				const TWeakObjectPtr<UHoamatTrafficSubsystem> Weak = Traffic;
				Add<FHoamatTrafficSave>(TEXT("traffic"), [Weak] { return Weak->GetSave(); }, [Weak](const FHoamatTrafficSave* In) { Weak->SetSave(In ? *In : FHoamatTrafficSave()); }, Traffic);
			}
#endif
#if WITH_HOAMAT_ANIMALS
			if (UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(&Hub))
			{
				const TWeakObjectPtr<UHoamatAnimalsSubsystem> Weak = Animals;
				Add<FHoamatAnimalsSave>(TEXT("animals"), [Weak] { return Weak->GetSave(); }, [Weak](const FHoamatAnimalsSave* In) { Weak->SetSave(In ? *In : FHoamatAnimalsSave()); }, Animals);
			}
#endif
#if WITH_HOAMAT_DRIVING
			Add<FTogetherVehiclesSave>(TEXT("vehicle_state"), [this]
			{
				FTogetherVehiclesSave Out;
				for (TActorIterator<AHoamatVehicle> It(Hub.GetWorld()); It; ++It)
				{
					if (It->Data)
					{
						Out.Vehicles.Add(FBase64::Encode(AHoamatVehicle::ToBytes(It->GetSave())));
					}
				}
				return Out;
			}, [this](const FTogetherVehiclesSave* In)
			{
				// the game mode has put the vehicles back; each finds its own data by name and place
				TArray<FHoamatVehicleSave> Saved;
				for (const FString& Text : In ? In->Vehicles : TArray<FString>())
				{
					TArray<uint8> Bytes;
					FHoamatVehicleSave One;
					if (FBase64::Decode(Text, Bytes) && AHoamatVehicle::FromBytes(Bytes, One))
					{
						Saved.Add(One);
					}
				}
				for (TActorIterator<AHoamatVehicle> It(Hub.GetWorld()); It; ++It)
				{
					int32 Best = INDEX_NONE;
					double Nearest = 500;
					for (int32 i = 0; i < Saved.Num(); ++i)
					{
						const double Far = FVector::Dist(Saved[i].Place.GetLocation(), It->GetActorLocation());
						if (It->Data && Saved[i].Key == It->GetSave().Key && Far < Nearest)
						{
							Best = i;
							Nearest = Far;
						}
					}
					if (Best != INDEX_NONE)
					{
						It->ApplySave(Saved[Best]);
						Saved.RemoveAt(Best);
					}
				}
			}, &Hub);
#endif
#if WITH_HOAMAT_TASKS
			if (UHoamatTasksSubsystem* Tasks = UHoamatTasksSubsystem::Get(&Hub); Tasks && Tasks->IsReady())
			{
				Add<FTogetherLentSave>(TEXT("lent"), [this]
				{
					FTogetherLentSave Out;
					for (TActorIterator<AHoamatVehicle> It(Hub.GetWorld()); It; ++It)
					{
						for (const FName Tag : It->Tags)
						{
							if (It->Data && Tag.ToString().StartsWith(TEXT("Lent|")))
							{
								Out.Vehicles.Add({ Tag, It->Data->GetFName(), It->GetActorLocation() });
							}
						}
					}
					return Out;
				}, [this](const FTogetherLentSave* In)
				{
					// before the tasks: a job that goes on takes its vehicle instead of lending another one
					for (const FTogetherLentVehicle& One : In ? In->Vehicles : TArray<FTogetherLentVehicle>())
					{
						AHoamatVehicle* Best = nullptr;
						double Nearest = 500;
						for (TActorIterator<AHoamatVehicle> It(Hub.GetWorld()); It; ++It)
						{
							const double Far = FVector::Dist(One.Place, It->GetActorLocation());
							if (It->Data && It->Data->GetFName() == One.Vehicle && Far < Nearest)
							{
								Best = *It;
								Nearest = Far;
							}
						}
						if (Best)
						{
							Best->Tags.AddUnique(One.Tag);
						}
					}
				}, &Hub);
				const TWeakObjectPtr<UHoamatTasksSubsystem> Weak = Tasks;
				Add<FHoamatTasksState>(TEXT("tasks"), [Weak] { return Weak->CaptureState(); }, [Weak](const FHoamatTasksState* In) { Weak->RestoreState(In); }, Tasks);
			}
#endif
#if WITH_HOAMAT_SOUND
			if (UHoamatRadioSubsystem* Radio = Hub.GetWorld()->GetSubsystem<UHoamatRadioSubsystem>())
			{
				const TWeakObjectPtr<UHoamatRadioSubsystem> Weak = Radio;
				const FHoamatRadioState Fresh = Radio->GetState();
				Add<FHoamatRadioState>(TEXT("radio"), [Weak] { return Weak->GetState(); }, [Weak, Fresh](const FHoamatRadioState* In) { Weak->SetState(In ? *In : Fresh); }, Radio);
			}
#endif
#if WITH_HOAMAT_PLAYER
			Add<FTogetherBytesSave>(TEXT("person"), [this]
			{
				const UHoamatPlayerControls* Controls = PlayerControls();
				return FTogetherBytesSave{ Controls ? FBase64::Encode(Controls->GetSaveData()) : FString() };
			}, [this](const FTogetherBytesSave* In)
			{
				TArray<uint8> Bytes;
				UHoamatPlayerControls* Controls = PlayerControls();
				if (Controls && In && !In->Base64.IsEmpty() && FBase64::Decode(In->Base64, Bytes))
				{
					Controls->SetSaveData(Bytes);
				}
			}, &Hub);
#endif
			bRegistering = false;
			struct FLoaded { FString Slot; EHoamatSaveResult Result; };
			Hub.Listen<FLoaded>(InSave.OnLoadFinished, [this](const FLoaded& In)
			{
				if (In.Result == EHoamatSaveResult::Ok || In.Result == EHoamatSaveResult::OkFromBackup)
				{
					Arrive();
				}
			});
		}

		virtual ~FSaveLink() override
		{
			if (Save.IsValid())
			{
				for (const FName Name : Names)
				{
					Save->UnregisterBlock(Name);
				}
			}
		}

		virtual FString Describe() const override
		{
			return TEXT("save: ") + FString::JoinBy(Names, TEXT(" "), [](FName Name) { return Name.ToString(); });
		}

	private:
		TWeakObjectPtr<UHoamatSaveSubsystem> Save;
		TArray<FName> Names;
		/**
		 * What was loaded last is offered again to everybody who registers. The links begin anew with each map, and by then
		 * that is the past or another game. A real load restores all blocks later, when the vehicles are there.
		 */
		bool bRegistering = true;

		/** The map is there, but the ground may not carry yet, and the sky needs a moment for its light */
		void Arrive()
		{
			Hub.Fade().BeginBlack();
#if WITH_HOAMAT_PLAYER
			if (const AHoamatPerson* Person = Cast<AHoamatPerson>(Hub.PlayerPawn()))
			{
				const FVector At = Person->GetActorLocation();
				Hub.JumpTo(FVector2D(At), At.Z - Person->GetSimpleCollisionHalfHeight());
			}
#endif
		}

		template <typename T>
		void Add(FName Name, TFunction<T()> Capture, TFunction<void(const T*)> Restore, UObject* Owner)
		{
			const TWeakObjectPtr<UObject> Weak = Owner;
			Names.Add(Name);
			Save->RegisterStruct<T>(Name, 1,
				[Weak, Capture] { return Weak.IsValid() ? Capture() : T(); },
				[this, Weak, Restore](const T* In, int32) { if (Weak.IsValid() && !bRegistering) { Restore(In); } });
		}

#if WITH_HOAMAT_PLAYER
		UHoamatPlayerControls* PlayerControls() const
		{
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			return Player ? Player->FindComponentByClass<UHoamatPlayerControls>() : nullptr;
		}
#endif
	};
}

TUniquePtr<FTogetherLink> MakeSaveLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatSaveSubsystem* Save = UHoamatSaveSubsystem::Get(&Hub);
	if (!Save)
	{
		return nullptr;
	}
	return MakeUnique<FSaveLink>(Hub, *Save);
}

#else

TUniquePtr<FTogetherLink> MakeSaveLink(UHoamatTogetherSubsystem& Hub) { return nullptr; }

#endif
