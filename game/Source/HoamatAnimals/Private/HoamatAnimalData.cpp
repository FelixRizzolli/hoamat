#include "HoamatAnimalData.h"

#include "AnimalJson.h"

using namespace AnimalJson;

namespace
{
	EAnimalKind KindOf(const FString& Name)
	{
		return Name == TEXT("dog") ? EAnimalKind::Dog : Name == TEXT("cat") ? EAnimalKind::Cat : Name == TEXT("flock") ? EAnimalKind::Flock
			: Name == TEXT("glider") ? EAnimalKind::Glider : Name == TEXT("bees") ? EAnimalKind::Bees : Name == TEXT("lizard") ? EAnimalKind::Lizard
			: Name == TEXT("fish") ? EAnimalKind::Fish : EAnimalKind::Walker;
	}

	FVector2D OnEdge(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Along = B - A;
		const double Square = Along.X * Along.X + Along.Y * Along.Y;
		const double T = Square > 0 ? FMath::Clamp(((P.X - A.X) * Along.X + (P.Y - A.Y) * Along.Y) / Square, 0., 1.) : 0;
		return A + Along * T;
	}
}

bool FAnimalSpecies::IsOut(float Hour) const
{
	return HourFrom <= HourTo ? Hour >= HourFrom && Hour < HourTo : Hour >= HourFrom || Hour < HourTo;
}

bool FAnimalGroupData::IsInside(const FVector2D& Place, float Margin) const
{
	if (Area.Num() < 3)
	{
		return FVector2D::Distance(Place, At) <= Radius - Margin;
	}
	bool bInside = false;
	for (int32 i = 0, j = Area.Num() - 1; i < Area.Num(); j = i++)
	{
		const FVector2D& A = Area[i];
		const FVector2D& B = Area[j];
		if ((A.Y > Place.Y) != (B.Y > Place.Y) && Place.X < (B.X - A.X) * (Place.Y - A.Y) / (B.Y - A.Y) + A.X)
		{
			bInside = !bInside;
		}
	}
	return bInside && (Margin <= 0 || ToFence(Place) >= Margin);
}

float FAnimalGroupData::ToFence(const FVector2D& Place, FVector2D* Nearest) const
{
	if (Area.Num() < 3)
	{
		const FVector2D Off = Place - At;
		const double Size = Off.Size();
		if (Nearest)
		{
			*Nearest = Size > 0.01 ? At + Off * (Radius / Size) : At + FVector2D(Radius, 0);
		}
		return float(FMath::Max(Size - Radius, Radius - Size));
	}
	double Best = 1e18;
	for (int32 i = 0, j = Area.Num() - 1; i < Area.Num(); j = i++)
	{
		const FVector2D Point = OnEdge(Place, Area[j], Area[i]);
		const double Distance = FVector2D::Distance(Point, Place);
		if (Distance < Best)
		{
			Best = Distance;
			if (Nearest)
			{
				*Nearest = Point;
			}
		}
	}
	return float(Best);
}

FVector2D FAnimalGroupData::PullInside(const FVector2D& Place, float Margin) const
{
	FVector2D Point = Place;
	for (int32 Try = 0; Try < 6 && !IsInside(Point, Margin); ++Try)
	{
		FVector2D Fence;
		const float Distance = ToFence(Point, &Fence);
		FVector2D In = IsInside(Point) ? Point - Fence : Fence - Point;
		if (Distance < 0.01f)
		{
			In = At - Point;
		}
		const double Size = In.Size();
		if (Size < 0.001)
		{
			break;
		}
		Point = Fence + In * ((Margin + 0.05) / Size);
	}
	return IsInside(Point) ? Point : At;
}

int32 FAnimalData::Find(FName Id) const
{
	for (int32 i = 0; i < Species.Num(); ++i)
	{
		if (Species[i].Id == Id)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

void FAnimalData::AddSpecies(const FString& Json)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Problems.Add(TEXT("animals.json cannot be read"));
		return;
	}
	const TSharedPtr<FJsonObject>* Found = nullptr;
	if (Root->TryGetObjectField(TEXT("rules"), Found))
	{
		const FJsonObject& R = **Found;
		Read(R, TEXT("dodge_ahead"), Rules.DodgeAhead);
		Read(R, TEXT("dodge_room"), Rules.DodgeRoom);
		Read(R, TEXT("throw_share"), Rules.ThrowShare);
		Read(R, TEXT("throw_most"), Rules.ThrowMost);
		Read(R, TEXT("throw_up"), Rules.ThrowUp);
		Read(R, TEXT("get_up"), Rules.GetUp);
		Read(R, TEXT("escape_metres"), Rules.EscapeMetres);
		Read(R, TEXT("escape_seconds"), Rules.EscapeSeconds);
		Read(R, TEXT("roam_far"), Rules.RoamFar);
		Read(R, TEXT("gap_width"), Rules.GapWidth);
		Read(R, TEXT("near_metres"), Rules.NearMetres);
		Read(R, TEXT("mid_metres"), Rules.MidMetres);
		Read(R, TEXT("mid_step"), Rules.MidStep);
		Read(R, TEXT("far_step"), Rules.FarStep);
		Read(R, TEXT("ram_push"), Rules.RamPush);
		Read(R, TEXT("ram_pause"), Rules.RamPause);
		Read(R, TEXT("bees_angry"), Rules.BeesAngry);
		Read(R, TEXT("most"), Rules.Most);
	}
	const FValues* Items = List(*Root, TEXT("species"));
	if (!Items || Items->Num() == 0)
	{
		Problems.Add(TEXT("animals.json has no species"));
		return;
	}
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		const FJsonObject& J = *Item->AsObject();
		FAnimalSpecies& S = Species.AddDefaulted_GetRef();
		Read(J, TEXT("id"), S.Id);
		FString Kind;
		J.TryGetStringField(TEXT("kind"), Kind);
		S.Kind = KindOf(Kind);
		if (const FValues* Size = List(J, TEXT("size")); Size && Size->Num() == 3)
		{
			S.Length = float((*Size)[0]->AsNumber());
			S.Width = float((*Size)[1]->AsNumber());
			S.Height = float((*Size)[2]->AsNumber());
		}
		else
		{
			Problems.Add(S.Id.ToString() + TEXT(" has no size"));
		}
		Read(J, TEXT("kg"), S.Kilograms);
		Read(J, TEXT("walk"), S.Walk);
		Read(J, TEXT("run"), S.Run);
		Read(J, TEXT("dodge"), S.Dodge);
		Read(J, TEXT("fear_vehicle"), S.FearVehicle);
		Read(J, TEXT("fear_person"), S.FearPerson);
		Read(J, TEXT("fear_runner"), S.FearRunner);
		Read(J, TEXT("fear_bang"), S.FearBang);
		Read(J, TEXT("panic"), S.Panic);
		Read(J, TEXT("graze"), S.Graze);
		Read(J, TEXT("rest"), S.Rest);
		Read(J, TEXT("spread"), S.Spread);
		Read(J, TEXT("wall_below"), S.WallBelow);
		float From = float(S.HootsFrom), To = float(S.HootsTo);
		if (Pair(J, TEXT("hoots"), From, To))
		{
			S.HootsFrom = int32(From);
			S.HootsTo = int32(To);
		}
		Read(J, TEXT("ram_from"), S.RamFrom);
		Read(J, TEXT("ram_speed"), S.RamSpeed);
		if (const FValues* Names = List(J, TEXT("chases")))
		{
			for (const TSharedPtr<FJsonValue>& Name : *Names)
			{
				S.Chases.Add(FName(*Name->AsString()));
			}
		}
		Read(J, TEXT("chase_from"), S.ChaseFrom);
		Read(J, TEXT("chase_far"), S.ChaseFar);
		Pair(J, TEXT("fly"), S.FlyLow, S.FlyHigh);
		Pair(J, TEXT("hours"), S.HourFrom, S.HourTo);
		Read(J, TEXT("warm"), S.WarmFrom);
		Read(J, TEXT("needs_dry"), S.bNeedsDry);
		Read(J, TEXT("view"), S.View);
		Read(J, TEXT("detail"), S.Detail);
		Read(J, TEXT("call"), S.Call);
		Read(J, TEXT("alarm"), S.Alarm);
		Read(J, TEXT("bump"), S.Bump);
		Read(J, TEXT("call_every"), S.CallEvery);
	}
}

void FAnimalData::AddGroups(const FString& Json)
{
	TSharedPtr<FJsonObject> Root;
	const FValues* Items = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() || !(Items = List(*Root, TEXT("groups"))))
	{
		Problems.Add(TEXT("groups.json cannot be read"));
		return;
	}
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		const FJsonObject& J = *Item->AsObject();
		FAnimalGroupData G;
		FName Name, YoungName;
		Read(J, TEXT("id"), G.Id);
		Read(J, TEXT("species"), Name);
		Read(J, TEXT("young"), YoungName);
		G.Species = Find(Name);
		G.Young = Find(YoungName);
		if (G.Species == INDEX_NONE || (!YoungName.IsNone() && G.Young == INDEX_NONE))
		{
			Problems.Add(G.Id.ToString() + TEXT(" has an unknown species"));
			continue;
		}
		Read(J, TEXT("count"), G.Count);
		Read(J, TEXT("young_count"), G.YoungCount);
		Point(J, TEXT("at"), G.At);
		Read(J, TEXT("radius"), G.Radius);
		G.bHome = Point(J, TEXT("home"), G.Home);
		G.bRoad = Point(J, TEXT("road"), G.Road);
		Read(J, TEXT("bell"), G.bBell);
		Read(J, TEXT("owner"), G.Owner);
		Read(J, TEXT("flow"), G.Flow);
		float From = 1, To = 12;
		Pair(J, TEXT("months"), From, To);
		G.MonthFrom = int32(From);
		G.MonthTo = int32(To);
		if (const FValues* Corners = List(J, TEXT("area")))
		{
			for (const TSharedPtr<FJsonValue>& Corner : *Corners)
			{
				const TArray<TSharedPtr<FJsonValue>>& P = Corner->AsArray();
				G.Area.Add(FVector2D(P[0]->AsNumber(), P[1]->AsNumber()));
			}
			if (!G.IsInside(G.At))
			{
				Problems.Add(G.Id.ToString() + TEXT(" is not inside its area"));
			}
		}
		Groups.Add(G);
	}
}
