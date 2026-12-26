#include "TogetherLink.h"

#if WITH_HOAMAT_DRIVING

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HoamatTogetherSubsystem.h"
#include "HoamatVehicle.h"
#include "InputCoreTypes.h"
#if WITH_HOAMAT_ANIMALS
#include "HoamatAnimalsSubsystem.h"
#endif
#if WITH_HOAMAT_PEOPLE
#include "HoamatPeopleSubsystem.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatSettings.h"
#endif

namespace
{
	/** Whoever holds the horn hoots again after this time, seconds */
	constexpr float HootEvery = 1;

	/** The horn of the player's vehicle: heard by people and animals. The sound link reads the tag. */
	class FHornLink final : public FTogetherLink
	{
	public:
		explicit FHornLink(UHoamatTogetherSubsystem& InHub) : FTogetherLink(InHub) {}
		virtual ~FHornLink() override { Release(); }

		virtual void Tick(float DeltaTime) override
		{
			AHoamatVehicle* Vehicle = Cast<AHoamatVehicle>(Hub.PlayerPawn());
			if (!Vehicle || !IsPressed())
			{
				Release();
				return;
			}
			if (Hooting != Vehicle)
			{
				Release();
				Hooting = Vehicle;
				Vehicle->Tags.AddUnique(TogetherHornTag);
			}
			Left -= DeltaTime;
			if (Left <= 0)
			{
				Left = HootEvery;
				const FVector At = Vehicle->GetActorLocation();
#if WITH_HOAMAT_PEOPLE
				if (UHoamatPeopleSubsystem* People = UHoamatPeopleSubsystem::Get(Hub.GetWorld()); People && People->GetSim())
				{
					People->ReportHorn(At, true);
				}
#endif
#if WITH_HOAMAT_ANIMALS
				if (UHoamatAnimalsSubsystem* Animals = UHoamatAnimalsSubsystem::Get(&Hub))
				{
					Animals->ReportHorn(At, true);
				}
#endif
			}
		}

		virtual FString Describe() const override { return FString::Printf(TEXT("horn: %s"), Hooting.IsValid() ? TEXT("on") : TEXT("off")); }

	private:
		TWeakObjectPtr<AHoamatVehicle> Hooting;
		float Left = 0;

		void Release()
		{
			if (AHoamatVehicle* Old = Hooting.Get())
			{
				Old->Tags.Remove(TogetherHornTag);
			}
			Hooting = nullptr;
			// Left is not set back at once, so that a fast finger is not many horns
			Left = FMath::Min(Left, 0.25f);
		}

		bool IsPressed() const
		{
			const APlayerController* Player = Hub.GetWorld()->GetFirstPlayerController();
			if (!Player)
			{
				return false;
			}
#if WITH_HOAMAT_SAVE
			// the player may have chosen other keys; without the entry in controls.json the usual ones count
			if (const UHoamatSettingsSubsystem* Settings = UHoamatSettingsSubsystem::Get(&Hub))
			{
				bool bKnown = false;
				for (const FHoamatControl& One : Settings->GetControls())
				{
					if (One.What == TEXT("horn"))
					{
						bKnown = true;
						const FKey Key = Settings->GetKey(One.Id);
						if (Key.IsValid() && Player->IsInputKeyDown(Key))
						{
							return true;
						}
					}
				}
				if (bKnown)
				{
					return false;
				}
			}
#endif
			return Player->IsInputKeyDown(EKeys::H) || Player->IsInputKeyDown(EKeys::Gamepad_LeftThumbstick);
		}
	};
}

TUniquePtr<FTogetherLink> MakeHornLink(UHoamatTogetherSubsystem& Hub)
{
	return MakeUnique<FHornLink>(Hub);
}

#else

TUniquePtr<FTogetherLink> MakeHornLink(UHoamatTogetherSubsystem& Hub)
{
	return nullptr;
}

#endif
