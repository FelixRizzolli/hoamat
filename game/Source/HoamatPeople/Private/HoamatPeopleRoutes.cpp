#include "HoamatPeopleRoutes.h"

#include "HoamatPeopleInterfaces.h"

FVector FPeopleRoute::At(float Part) const
{
	if (Points.Num() == 0)
	{
		return FVector::ZeroVector;
	}
	double Left = FMath::Clamp(Part, 0.f, 1.f) * Length;
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		const double Step = FVector::Dist2D(Points[i - 1], Points[i]);
		if (Left < Step)
		{
			return FMath::Lerp(Points[i - 1], Points[i], Left / Step);
		}
		Left -= Step;
	}
	return Points.Last();
}

FPeopleRoutes::FKey FPeopleRoutes::KeyOf(const FVector2D& From, const FVector2D& To)
{
	const auto Rounded = [](const FVector2D& P) { return FIntPoint(FMath::RoundToInt32(P.X / 50), FMath::RoundToInt32(P.Y / 50)); };
	return FKey(Rounded(From), Rounded(To));
}

const FPeopleRoute* FPeopleRoutes::Find(const FVector2D& From, const FVector2D& To) const
{
	return Known.Find(KeyOf(From, To));
}

const FPeopleRoute& FPeopleRoutes::Search(const FVector& From, const FVector& To, const IPeopleMovement& Movement)
{
	if (Known.Num() >= MostKnown)
	{
		// after some days; the few that are needed now are found again within seconds
		Known.Reset();
	}
	FPeopleRoute Route;
	if (Movement.Route(From, To, Route.Points))
	{
		for (int32 i = 1; i < Route.Points.Num(); ++i)
		{
			Route.Length += FVector::Dist2D(Route.Points[i - 1], Route.Points[i]);
		}
	}
	if (Route.Length <= 0)
	{
		Route.Points.Reset();
	}
	return Known.Add(KeyOf(FVector2D(From), FVector2D(To)), MoveTemp(Route));
}
