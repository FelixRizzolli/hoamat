#include "TogetherLink.h"

#if WITH_HOAMAT_FIELDS

#include "Engine/World.h"
#include "HoamatFieldsGame.h"
#include "HoamatFieldsSubsystem.h"
#include "HoamatTogetherSubsystem.h"
#if WITH_HOAMAT_DESTRUCTION
#include "HoamatDestructionSubsystem.h"
#endif
#if WITH_HOAMAT_SAVE
#include "HoamatDamage.h"
#endif
#if WITH_HOAMAT_SKY
#include "HoamatSkySubsystem.h"
#endif

namespace
{
	class FFieldsLink final : public FTogetherLink, public IHoamatFieldsGame
	{
	public:
		FFieldsLink(UHoamatTogetherSubsystem& InHub, UHoamatFieldsSubsystem& InFields) : FTogetherLink(InHub), Fields(&InFields)
		{
#if WITH_HOAMAT_DESTRUCTION
			if (UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(&Hub))
			{
				// as in FHoamatThingBroke
				struct FBroke
				{
					FName Kind;
					int64 Id;
					FVector Place;
					int32 Stage;
					bool bByPlayer;
				};
				Hub.Listen<FBroke>(Break->OnBroke, [this](const FBroke& Told)
				{
					const UHoamatDestructionSubsystem* Own = UHoamatDestructionSubsystem::Get(&Hub);
					uint8 Stage = uint8(Told.Stage);
					float Yaw = 0;
					if (Own && Fields.IsValid())
					{
						Own->Recall(Told.Id, Stage, Yaw);
						Fields->ThingChangedById(Told.Id, Told.Stage, Yaw);
					}
				});
			}
#endif
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				// repairs far away, where the destruction knows nothing
				Changed = List->OnChanged.AddLambda([this](const FHoamatBroken& Thing) { if (Fields.IsValid()) { Fields->ThingChanged(Thing.Location, FMath::Min<int32>(Thing.Stage, 2), Thing.Yaw); } });
				Loaded = List->OnReloaded.AddLambda([this] { if (Fields.IsValid()) { Fields->CompareAll(); } });
			}
#endif
			InFields.SetGame(this);
		}

		virtual ~FFieldsLink() override
		{
#if WITH_HOAMAT_SAVE
			if (UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub))
			{
				List->OnChanged.Remove(Changed);
				List->OnReloaded.Remove(Loaded);
			}
#endif
			if (Fields.IsValid())
			{
				Fields->SetGame(nullptr);
			}
		}

#if WITH_HOAMAT_DESTRUCTION
		virtual int32 AddThing(FName Kind, const FVector& Foot, float Yaw, float Length, FState& Out) override
		{
			UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(&Hub);
			const int32 Known = Break ? Break->GetData().FindKind(Kind) : INDEX_NONE;
			if (Known == INDEX_NONE)
			{
				return INDEX_NONE;
			}
			const float Own = float(Break->GetData().Kinds[Known].Size.X);
			const int32 Thing = Break->AddThing(Kind, Foot, Yaw, Length > 0 && Own > 0 ? Length / Own : 1);
			if (Thing != INDEX_NONE)
			{
				Out.Id = Break->GetCore().Get(Thing).Id;
				Out.Stage = Break->GetStage(Thing);
				Out.Yaw = Break->GetCore().Get(Thing).BlowYaw;
			}
			return Thing;
		}
		virtual void RemoveThing(int32 Thing) override
		{
			if (UHoamatDestructionSubsystem* Break = UHoamatDestructionSubsystem::Get(&Hub))
			{
				Break->RemoveThing(Thing);
			}
		}
#endif

#if WITH_HOAMAT_SAVE
		virtual void FindBroken(const FVector& Place, float Radius, TArray<FBroken>& Out) const override
		{
			const UHoamatDamageSubsystem* List = UHoamatDamageSubsystem::Get(&Hub);
			if (!List)
			{
				return;
			}
			// the list measures in space, and a tile can be on a mountain: the height does not count here
			for (const FHoamatBroken& One : List->FindNear(Place, Radius + 400000))
			{
				if (FVector::DistSquared2D(One.Location, Place) < FMath::Square(double(Radius)))
				{
					FBroken& New = Out.AddDefaulted_GetRef();
					New.Foot = One.Location;
					New.Stage = FMath::Min<int32>(One.Stage, 2);
					New.Yaw = One.Yaw;
				}
			}
		}
#endif

#if WITH_HOAMAT_SKY
		virtual float GetSeason() const override
		{
			const UHoamatSkySubsystem* Sky = Hub.GetWorld()->GetSubsystem<UHoamatSkySubsystem>();
			if (!Sky)
			{
				return 2;
			}
			// the year of vines and apples in the valley, by the day of the year
			const float Day = float(Sky->GetLocalTime().GetDayOfYear());
			const FVector2f Year[] = { { 0, 0 }, { 82, 0 }, { 83, 1 }, { 122, 1 }, { 123, 2 }, { 222, 2 }, { 253, 2.5f }, { 283, 2.6f }, { 310, 3 }, { 329, 3 }, { 330, 0 }, { 367, 0 } };
			for (int32 i = 1; i < int32(UE_ARRAY_COUNT(Year)); ++i)
			{
				if (Day <= Year[i].X)
				{
					return FMath::Lerp(Year[i - 1].Y, Year[i].Y, (Day - Year[i - 1].X) / (Year[i].X - Year[i - 1].X));
				}
			}
			return 0;
		}
		virtual FVector2D GetWind(const FVector& Place) const override
		{
			const UHoamatSkySubsystem* Sky = Hub.GetWorld()->GetSubsystem<UHoamatSkySubsystem>();
			// without gusts, the leaves make their own
			return Sky ? FVector2D(Sky->GetMeanWind(Place)) / 100 : FVector2D(1.5, 0.6);
		}
#endif

		virtual FString Describe() const override
		{
			const FHoamatFieldsCounts Now = Fields.IsValid() ? Fields->GetCounts() : FHoamatFieldsCounts();
			return FString::Printf(TEXT("fields: %d tiles, %d meshes, %d can break, %d broken"), Now.Tiles, Now.Meshes, Now.Things, Now.Broken);
		}

	private:
		TWeakObjectPtr<UHoamatFieldsSubsystem> Fields;
		FDelegateHandle Changed, Loaded;
	};
}

TUniquePtr<FTogetherLink> MakeFieldsLink(UHoamatTogetherSubsystem& Hub)
{
	UHoamatFieldsSubsystem* Fields = UHoamatFieldsSubsystem::Get(&Hub);
	return Fields ? TUniquePtr<FTogetherLink>(new FFieldsLink(Hub, *Fields)) : nullptr;
}

#else

TUniquePtr<FTogetherLink> MakeFieldsLink(UHoamatTogetherSubsystem& Hub)
{
	return nullptr;
}

#endif
