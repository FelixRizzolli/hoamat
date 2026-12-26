#include "HoamatParking.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HoamatVehicleData.h"

namespace
{
	/** The ground is felt in such steps, so that no thin wall lies between two of them, and may not jump more than that over
	 *  Stride; a slope of 25 % still passes */
	constexpr double Feeler = 10;
	constexpr int32 Back = 4;
	constexpr double Stride = Back * Feeler;
	constexpr double Jump = 12;
	/** A person can still step up or down so much to the door */
	constexpr double DoorStep = 30;
	/** Free way in front of the vehicle */
	constexpr double Ahead = 600;
	/** The ways to the roads are looked for in cells of this size, so far around, and may rise so much per metre */
	constexpr double Cell = 200;
	constexpr int32 CellsAround = 30;
	constexpr double SteepWay = 0.25;
	/** What is lower does not stop a wheel */
	constexpr double LowStep = 30;

	struct FSearch
	{
		const UWorld& World;
		const UHoamatVehicleData& Data;
		const FHoamatParkingWish& Wish;

		bool Feel(const FVector& At, FVector& Out, bool* bRoad = nullptr) const
		{
			FHitResult Hit;
			const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatParking), true, Wish.Ignored);
			if (!World.LineTraceSingleByObjectType(Hit, FVector(At.X, At.Y, Wish.Top), FVector(At.X, At.Y, Wish.Bottom), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				return false;
			}
			Out = Hit.ImpactPoint;
			if (bRoad)
			{
				const UStaticMeshComponent* Part = Cast<UStaticMeshComponent>(Hit.GetComponent());
				const FString Mesh = Part && Part->GetStaticMesh() ? Part->GetStaticMesh()->GetName() : FString();
				*bRoad = Mesh.StartsWith(TEXT("SM_Road")) || Mesh.StartsWith(TEXT("SM_Bridge"));
			}
			return true;
		}

		/** No step on the straight way between two points */
		bool Even(const FVector& From, const FVector& To) const
		{
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector::Dist2D(From, To) / Feeler));
			FVector First;
			if (!Feel(From, First))
			{
				return false;
			}
			double Last[Back];
			for (double& One : Last)
			{
				One = First.Z;
			}
			for (int32 Step = 1; Step <= Steps; ++Step)
			{
				FVector Now;
				if (!Feel(FMath::Lerp(From, To, double(Step) / Steps), Now))
				{
					return false;
				}
				for (const double One : Last)
				{
					if (FMath::Abs(Now.Z - One) >= Jump)
					{
						return false;
					}
				}
				Last[Step % Back] = Now.Z;
			}
			return true;
		}

		/** In every direction, because it is not known yet how the vehicle will stand */
		bool Level(const FVector& Ground, double Radius) const
		{
			for (int32 Edge = 0; Edge < 360; Edge += 45)
			{
				const FVector End = Ground + FRotator(0, Edge, 0).Vector() * Radius;
				FVector At;
				if (!Feel(End, At) || FMath::Abs(At.Z - Ground.Z) >= Radius * Wish.Slope || !Even(Ground, End))
				{
					return false;
				}
			}
			return true;
		}

		bool Empty(const FVector& Middle, const FQuat& Turn, const FCollisionShape& Shape) const
		{
			const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatParking), false, Wish.Ignored);
			return !World.OverlapAnyTestByObjectType(Middle, Turn, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), Shape, Query);
		}

		/** The driver gets to the door */
		bool Door(const FTransform& Stand) const
		{
			const FHoamatSeat* Seat = Data.Seats.FindByPredicate([](const FHoamatSeat& One) { return One.bDriver; });
			if (!Seat)
			{
				return true;
			}
			const FVector Side(0, Seat->Exit.Y < 0 ? -60 : 60, 0);
			for (const FVector& Local : { Seat->Exit, Seat->Exit + Side })
			{
				FVector At;
				if (!Feel(Stand.TransformPosition(Local), At) || FMath::Abs(At.Z - Stand.GetLocation().Z) > DoorStep || !Empty(At + FVector(0, 0, 125), FQuat::Identity, FCollisionShape::MakeCapsule(30, 85)))
				{
					return false;
				}
			}
			return true;
		}

		bool Way(const FTransform& Stand) const
		{
			const double Front = Data.BoxCentre.X + Data.BoxSize.X / 2;
			const double Half = FMath::Max(Data.BoxSize.Y / 2, 60.);
			for (const double Side : { -Half, 0., Half })
			{
				if (!Even(Stand.TransformPosition(FVector(Front - Stride, Side, 0)), Stand.TransformPosition(FVector(Front + Ahead, Side, 0))))
				{
					return false;
				}
			}
			FVector End;
			if (!Feel(Stand.TransformPosition(FVector(Front + Ahead, 0, 0)), End))
			{
				return false;
			}
			const FVector Up(0, 0, 90);
			FHitResult Hit;
			const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatParking), false, Wish.Ignored);
			return !World.SweepSingleByObjectType(Hit, Stand.TransformPosition(FVector(Front, 0, 0)) + Up, End + Up, Stand.GetRotation(),
				FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeBox(FVector(10, Half, 45)), Query);
		}
	};
}

namespace
{
	/** All ground around from which this vehicle gets to a road: spreads from the roads over everything that is wide and even enough */
	struct FWays
	{
		FWays(const FSearch& Search) : Middle(Search.Wish.Near.X, Search.Wish.Near.Y)
		{
			constexpr int32 Side = CellsAround * 2 + 1;
			Open.Init(false, Side * Side);
			TArray<double> Height;
			Height.Init(MAX_dbl, Side * Side);
			TArray<int32> Next, Roads;
			for (int32 i = 0; i < Height.Num(); ++i)
			{
				FVector Ground;
				bool bRoad = false;
				if (Search.Feel(At(i), Ground, &bRoad))
				{
					Height[i] = Ground.Z;
					if (Search.Wish.Road(Ground))
					{
						Next.Add(i);
					}
					else if (bRoad)
					{
						Roads.Add(i);
					}
				}
			}
			// where no traffic comes, any road is good
			Next = Next.IsEmpty() ? Roads : Next;
			bAny = !Next.IsEmpty();
			for (const int32 i : Next)
			{
				Open[i] = true;
			}
			const double Half = FMath::Max(Search.Data.BoxSize.Y / 2, 60.) + 10;
			const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatParking), false, Search.Wish.Ignored);
			for (int32 k = 0; k < Next.Num(); ++k)
			{
				const int32 X = Next[k] % Side, Y = Next[k] / Side;
				for (const FIntPoint& Way : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
				{
					const int32 To = (Y + Way.Y) * Side + X + Way.X;
					if (X + Way.X < 0 || X + Way.X >= Side || Y + Way.Y < 0 || Y + Way.Y >= Side || Open[To] || FMath::Abs(Height[To] - Height[Next[k]]) > Cell * SteepWay)
					{
						continue;
					}
					FVector Between;
					const FVector Here(At(To).X, At(To).Y, Height[To]);
					// moving things do not count: they are gone when he comes
					if (!Search.Feel((At(Next[k]) + At(To)) / 2, Between) || FMath::Abs(Between.Z - (Height[Next[k]] + Height[To]) / 2) > LowStep
						|| Search.World.OverlapAnyTestByObjectType(Here + FVector(0, 0, LowStep + 60), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeBox(FVector(Half, Half, 60)), Query))
					{
						continue;
					}
					Open[To] = true;
					Next.Add(To);
				}
			}
		}

		bool Has(const FVector& Place) const
		{
			const int32 X = FMath::RoundToInt32((Place.X - Middle.X) / Cell) + CellsAround, Y = FMath::RoundToInt32((Place.Y - Middle.Y) / Cell) + CellsAround;
			return !bAny || (X >= 0 && Y >= 0 && X <= CellsAround * 2 && Y <= CellsAround * 2 && Open[Y * (CellsAround * 2 + 1) + X]);
		}

	private:
		FVector2D Middle;
		TBitArray<> Open;
		/** False: there is no road near, so nothing is asked */
		bool bAny = false;

		FVector At(int32 Index) const
		{
			constexpr int32 Side = CellsAround * 2 + 1;
			return FVector(Middle.X + (Index % Side - CellsAround) * Cell, Middle.Y + (Index / Side - CellsAround) * Cell, 0);
		}
	};
}

bool FHoamatParking::StandsEven(const UWorld& World, const UHoamatVehicleData& Data, const FTransform& OnGround, const FHoamatParkingWish& Wish)
{
	const FSearch Search{ World, Data, Wish };
	const FVector Half = Data.BoxSize / 2;
	const double Side = FMath::Max(Half.Y, 50.);
	const auto Corner = [&](double X, double Y) { return OnGround.TransformPosition(FVector(Data.BoxCentre.X + X * Half.X * 0.8, Y * Side, 0)); };
	return Search.Even(Corner(-1, -1), Corner(1, -1)) && Search.Even(Corner(-1, 1), Corner(1, 1)) && Search.Even(Corner(-1, -1), Corner(-1, 1))
		&& Search.Even(Corner(1, -1), Corner(1, 1)) && Search.Even(Corner(-1, 0), Corner(1, 0));
}

EHoamatParking FHoamatParking::Find(const UWorld& World, const UHoamatVehicleData& Data, const FHoamatParkingWish& Wish, FVector& Ground, FRotator& Facing)
{
	const FSearch Search{ World, Data, Wish };
	const double Radius = Data.BoxSize.Size2D() / 2 + 60;
	TOptional<FWays> Ways;
	if (Wish.Road)
	{
		Ways.Emplace(Search);
	}
	const double Front = Data.BoxCentre.X + Data.BoxSize.X / 2 + 100;
	const auto Try = [&](double Away, bool bRoadOnly, bool bAsk = true)
	{
		// the further away, the more places on the ring
		const int32 Places = Ways ? FMath::Clamp(FMath::RoundToInt32(Away / 30), 24, 90) : FMath::Clamp(FMath::RoundToInt32(Away / 50), 12, 36);
		const bool bReach = bAsk && !bRoadOnly && Ways;
		for (int32 Place = 0; Place < Places; ++Place)
		{
			const double Angle = 360. * Place / Places;
			bool bRoad = false;
			FVector At;
			if (!Search.Feel(Wish.Near + FRotator(0, Angle, 0).Vector() * Away, At, &bRoad) || (bRoadOnly && !bRoad) || (bReach && !Ways->Has(At)) || !Search.Level(At, Radius)
				|| !Search.Empty(At + FVector(0, 0, Radius * 0.2 + 110), FQuat::Identity, FCollisionShape::MakeBox(FVector(Radius * 0.7, Radius * 0.7, 80))))
			{
				continue;
			}
			for (const int32 Turn : { 0, 180, 45, -45, 135, -135, 90, -90 })
			{
				const FRotator Yaw(0, Wish.Yaw.Get(Angle + 90) + Turn, 0);
				const FTransform Stand(Yaw, At);
				if ((bAsk && Wish.Allowed && !Wish.Allowed(Stand)) || (bReach && !Ways->Has(Stand.TransformPosition(FVector(Front, 0, 0)))))
				{
					continue;
				}
				if (bRoadOnly || (Search.Door(Stand) && Search.Way(Stand)))
				{
					Ground = At;
					Facing = Yaw.GetNormalized();
					return true;
				}
			}
		}
		return false;
	};
	for (double Away = Wish.From; Away <= 2500; Away += Ways ? 250 : FMath::Max(300., Away * 0.4))
	{
		if (Try(Away, false))
		{
			return EHoamatParking::Good;
		}
	}
	for (double Away = Ways ? 2800 : 3200; Away <= 10000; Away = Ways ? Away + 300 : Away * 1.25)
	{
		if (Try(Away, false))
		{
			return EHoamatParking::Far;
		}
	}
	for (double Away = 600; Away <= 15000; Away += 600)
	{
		if (Try(Away, true))
		{
			return EHoamatParking::Road;
		}
	}
	// then where it is not wanted, but so that one gets in and drives off, and at last anywhere on a road
	for (const bool bRoadOnly : { false, true })
	{
		for (double Away = Wish.From; Away <= 15000 && Wish.Allowed; Away += FMath::Max(300., Away * 0.25))
		{
			if (Try(Away, bRoadOnly, false))
			{
				return EHoamatParking::Unwanted;
			}
		}
	}
	return EHoamatParking::None;
}
