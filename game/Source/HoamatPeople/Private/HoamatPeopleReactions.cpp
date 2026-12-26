#include "HoamatPeopleMath.h"
#include "HoamatPeopleSettings.h"
#include "HoamatPeopleSim.h"

// What persons notice and how they answer it. By character: the brave help, the hot-tempered hit back,
// the law-abiding call the police and the young film. Children only ever leave.

namespace
{
	/** Of the player above his feet */
	constexpr float EyeHeight = 160;
	constexpr float M = 100;
	constexpr float NoticeDistance = 12;
	/** Cosine of what somebody sees to each side: 100 degrees */
	constexpr float SightCosine = -0.17f;
	constexpr float HearingDistance = 10;
	/** Damage of severity 4 is heard 24 m away */
	constexpr float NoisePerSeverity = 6;
	constexpr double MinutesBetweenNoises = 5;
	constexpr float HideSeconds = 300;
	/** Children keep away from a place of danger */
	constexpr float DangerSeconds = 180;
	constexpr float DangerDistance = 40;
	constexpr float PanicDistance = 12;
	constexpr float PanicChance = 0.4f;
	constexpr float KeepAwayWhileFilming = 8;
	constexpr float ReachOfAnger = 1.3f;
	constexpr float RecklessAgainMinutes = 5;
	constexpr float CarHalfLength = 2.3f;
	constexpr float CarHalfWidth = 1.1f;
	constexpr int32 FilmFromAge = 14;
	constexpr int32 FilmToAge = 45;

	// severity of a crime, 0 to 10
	constexpr float Frightening = 5;
	constexpr float WorthACall = 2.5f;

	// change of opinion
	constexpr float OpinionOfHorn = -1;
	constexpr float OpinionOfReckless = -3;
	constexpr float OpinionOfNearMiss = -6;
	constexpr float OpinionOfHit = -30;
	constexpr float WitnessPerSeverity = -1.5f;
	constexpr float VictimPerSeverity = -5;
	constexpr float Revengeful = -40;

	/** What wins when two reactions compete. Equal or higher replaces. */
	int32 Rank(EHoamatReaction Kind)
	{
		return int32(Kind);
	}

	FName MemoryOf(EHoamatCrime Kind)
	{
		switch (Kind)
		{
		case EHoamatCrime::RecklessDriving: return TEXT("reckless_driving");
		case EHoamatCrime::Damage: return TEXT("damaged");
		case EHoamatCrime::Theft: return TEXT("stole");
		case EHoamatCrime::Threat: return TEXT("threatened");
		case EHoamatCrime::Robbery: return TEXT("robbed");
		case EHoamatCrime::HitAndRun: return TEXT("hit");
		case EHoamatCrime::Assault: return TEXT("attacked");
		case EHoamatCrime::Explosion: return TEXT("explosion");
		case EHoamatCrime::Nuisance: return TEXT("nuisance");
		case EHoamatCrime::Fire: return TEXT("fire");
		default: return TEXT("crime");
		}
	}

	FName MemoryOf(const FHoamatCrime& Crime)
	{
		return Crime.What.IsNone() ? MemoryOf(Crime.Kind) : Crime.What;
	}
}

bool FPeopleSim::IsChild(const FLive& L) const
{
	return L.Age < Settings->AdultAge;
}

bool FPeopleSim::CanBeHurt(int32 Person) const
{
	return Data->Persons.IsValidIndex(Person)
		&& Data->Persons[Person].AgeOn(PeopleCalendar::DateOf(FMath::FloorToInt32(Now / PeopleCalendar::MinutesPerDay))) >= Settings->AdultAge;
}

const FVector* FPeopleSim::DangerNear(const FVector& Point) const
{
	const TPair<FVector, float>* Found = Dangers.FindByPredicate([&Point](const TPair<FVector, float>& D) { return FVector::Dist2D(D.Key, Point) < DangerDistance * M; });
	return Found ? &Found->Key : nullptr;
}

void FPeopleSim::NoteDanger(const FVector& At)
{
	for (TPair<FVector, float>& D : Dangers)
	{
		if (FVector::Dist2D(D.Key, At) < 5 * M)
		{
			D.Value = DangerSeconds;
			return;
		}
	}
	Dangers.Emplace(At, DangerSeconds);
}

bool FPeopleSim::CanSee(const FLive& L, const FVector& Point) const
{
	const FVector To = Point - L.Pos;
	const float Distance = To.Size2D();
	return Distance < HearingDistance * M
		|| (Distance < Settings->SightDistance * M && (To.GetSafeNormal2D() | FRotator(0, L.Yaw, 0).Vector()) > SightCosine);
}

bool FPeopleSim::Begin(FLive& L, EHoamatReaction Kind, float Seconds, const FVector& Point, bool bByPlayer)
{
	if (Rank(Kind) < Rank(L.React.Kind) || (L.React.Kind == EHoamatReaction::Fallen && Kind == EHoamatReaction::Fallen))
	{
		return false;
	}
	// a person in a car stays in the car
	if (L.bInVehicle && Kind != EHoamatReaction::Look)
	{
		return false;
	}
	const bool bNew = L.React.Kind != Kind;
	L.React.Kind = Kind;
	L.React.Left = Seconds;
	L.React.Point = Point;
	L.React.Other = INDEX_NONE;
	L.React.bByPlayer = bByPlayer;
	L.React.bDone = false;
	if (Kind > EHoamatReaction::Greet && L.Doing == EDoing::Going)
	{
		Movement->Cancel(L.Person);
		L.bLocal = false;
		L.Doing = EDoing::Loose;
	}
	if (Kind >= EHoamatReaction::Angry)
	{
		L.LookLeft = 0;
		const FVector Eyes = Point + FVector(0, 0, EyeHeight);
		Bodies->LookAt(L.Person, &Eyes);
	}
	if (bNew)
	{
		++Stats.Reactions;
		OnReaction.Broadcast(L.Person, Kind);
	}
	return true;
}

void FPeopleSim::End(FLive& L)
{
	const FReacting Old = L.React;
	L.React = FReacting();
	L.bLocal = false;
	Bodies->LookAt(L.Person, nullptr);

	// what follows
	if (Old.Kind == EHoamatReaction::GiveIn)
	{
		Flee(L, Old.Point, Old.bByPlayer);
		return;
	}
	if (Old.Kind == EHoamatReaction::Fallen)
	{
		const float Nerve = Trait(L, PeopleWords::Brave) + Trait(L, PeopleWords::Temper);
		if (Old.bByPlayer && Nerve > 1.3f && !View.bInVehicle)
		{
			Begin(L, EHoamatReaction::FightBack, 8, View.Player, true);
			Remark(L.Person, TEXT("fight_back"));
		}
		else if (Old.bByPlayer && Nerve > 0.9f)
		{
			Begin(L, EHoamatReaction::Angry, 6, View.Player, true);
			SetGesture(L, TEXT("angry"));
			Remark(L.Person, TEXT("hit"));
		}
		else
		{
			Flee(L, Old.Point, Old.bByPlayer);
		}
		return;
	}
	if (Old.Kind == EHoamatReaction::Flee)
	{
		if (IsChild(L))
		{
			return;
		}
		if (L.Saw && L.Saw->Severity >= WorthACall && Trait(L, PeopleWords::LawAbiding) >= 0.5f)
		{
			Begin(L, EHoamatReaction::CallPolice, Settings->CallSeconds, Old.Point, Old.bByPlayer);
			SetGesture(L, TEXT("phone"), TEXT("phone"));
			Remark(L.Person, TEXT("call_police"));
			return;
		}
		Remark(L.Person, TEXT("relief"));
	}
	L.Saw.Reset();
	if (L.Doing == EDoing::AtSpot)
	{
		L.Yaw = L.bAtDoor ? PeopleMath::YawTo(BehindDoor(L.Place), L.Pos) : Data->Spots[L.Spot].Yaw;
	}
	else
	{
		L.Doing = EDoing::Loose;
	}
	L.ThinkIn = 0;
	ShowActivity(L);
}

void FPeopleSim::UpdateReaction(FLive& L, float Seconds)
{
	FReacting& R = L.React;
	R.Left -= Seconds;
	if (R.bByPlayer && R.Kind != EHoamatReaction::Flee)
	{
		R.Point = View.Player;
	}
	const float Distance = FVector::Dist2D(L.Pos, R.Point);

	switch (R.Kind)
	{
	case EHoamatReaction::Talk:
	{
		// body and head stay with the player, who may walk around or stand higher or lower
		L.Yaw = FMath::FixedTurn(L.Yaw, PeopleMath::YawTo(L.Pos, View.Player), 240 * Seconds);
		L.LookLeft = 0;
		const FVector Eyes = View.Player + FVector(0, 0, EyeHeight);
		Bodies->LookAt(L.Person, &Eyes);
		return;
	}

	case EHoamatReaction::Angry:
	case EHoamatReaction::CallPolice:
		if (R.Left > 0 && R.Kind == EHoamatReaction::Angry)
		{
			L.Yaw = FMath::FixedTurn(L.Yaw, PeopleMath::YawTo(L.Pos, R.Point), 240 * Seconds);
		}
		if (R.Kind == EHoamatReaction::CallPolice && R.Left <= 0 && !R.bDone)
		{
			R.bDone = true;
			if (L.Saw)
			{
				FHoamatCrimeSeen Seen;
				Seen.Crime = *L.Saw;
				Seen.Witness = Data->Persons[L.Person].Id;
				Seen.bCalledPolice = true;
				Seen.Certainty = Mind.HasMet(L.Person) ? 1 : FMath::Clamp(1.2f - FVector::Dist2D(L.Pos, L.Saw->Location) / (Settings->SightDistance * M), 0.2f, 0.9f);
				OnCrimeSeen.Broadcast(Seen);
			}
		}
		break;

	case EHoamatReaction::Film:
		L.Yaw = FMath::FixedTurn(L.Yaw, PeopleMath::YawTo(L.Pos, R.Point), 180 * Seconds);
		if (!L.bLocal && Distance < KeepAwayWhileFilming * M)
		{
			LeaveSpot(L);
			Walk(L, L.Pos + (L.Pos - R.Point).GetSafeNormal2D() * 3 * M, 1.5f * M);
		}
		break;

	case EHoamatReaction::Help:
		if (!R.bDone && Distance < 1.5f * M)
		{
			R.bDone = true;
			L.bLocal = false;
			SetGesture(L, TEXT("kneel"));
			Remark(L.Person, TEXT("crash_help"));
		}
		else if (!R.bDone && !L.bLocal)
		{
			const FVector Side = (L.Pos - R.Point).GetSafeNormal2D() * 1.2f * M;
			Walk(L, R.Point + Side, Settings->RunSpeed * 0.7f * M);
		}
		break;

	case EHoamatReaction::Lead:
		if (!L.bLocal && Movement->Get(L.Person).State != EPeopleMove::Moving && Movement->Get(L.Person).State != EPeopleMove::Waiting)
		{
			End(L);
			return;
		}
		if (!L.bLocal)
		{
			const FPeopleMove Trip = Movement->Get(L.Person);
			L.Pos = Trip.Position;
			L.Yaw = Trip.Yaw;
		}
		break;

	case EHoamatReaction::FightBack:
		if (View.bInVehicle || Distance > 12 * M)
		{
			R.Left = 0;
		}
		else if (Distance > ReachOfAnger * M)
		{
			Walk(L, R.Point, Settings->RunSpeed * 0.8f * M);
		}
		else
		{
			L.bLocal = false;
			L.Yaw = PeopleMath::YawTo(L.Pos, R.Point);
			if (!R.bDone)
			{
				// what a push does to the player is decided by others
				R.bDone = true;
				SetGesture(L, TEXT("angry"));
				OnEvent.Broadcast(L.Person, TEXT("person_hits_player"), FString());
			}
		}
		break;

	case EHoamatReaction::Flee:
		if (!L.bLocal)
		{
			if (IsChild(L) && L.Place >= 0 && Data->Places[L.Place].bIndoor && FVector2D::Distance(FVector2D(L.Pos), FVector2D(Data->DoorOf(L.Place))) < 2 * M)
			{
				// inside and safe; the body is gone until everything is quiet
				Hiding.Add(L.Person, HideSeconds);
				R.Left = 0;
				return;
			}
			if (Distance > Settings->FleeDistance * M)
			{
				R.Left = 0;
			}
			else
			{
				RunFrom(L);
			}
		}
		break;

	default:
		break;
	}

	if (R.Left <= 0)
	{
		End(L);
	}
}

void FPeopleSim::Flee(FLive& L, const FVector& From, bool bByPlayer)
{
	if (!Begin(L, EHoamatReaction::Flee, 60, From, bByPlayer))
	{
		return;
	}
	LeaveSpot(L);
	L.Place = INDEX_NONE;
	if (IsChild(L))
	{
		// home, or into the nearest house that is not where the danger is
		const FVector2D Here(L.Pos);
		const FVector2D Bad(From);
		double Best = FMath::Square(200. * M);
		for (int32 i = 0; i < Data->Places.Num(); ++i)
		{
			const FPeoplePlace& P = Data->Places[i];
			const double Distance = FVector2D::DistSquared(P.Pos, Here) * (i == Data->Persons[L.Person].Home ? 0.25 : 1);
			if (P.bIndoor && Distance < Best && FVector2D::DistSquared(P.Pos, Bad) > FVector2D::DistSquared(P.Pos, Here))
			{
				Best = Distance;
				L.Place = i;
			}
		}
	}
	SetGesture(L, TEXT("scared"));
	RunFrom(L);
	Remark(L.Person, TEXT("panic"));
}

void FPeopleSim::RunFrom(FLive& L)
{
	const float Speed = Settings->RunSpeed * M * (L.Age > 70 ? 0.6f : 1);
	if (IsChild(L) && L.Place >= 0)
	{
		Walk(L, FVector(FVector2D(Data->DoorOf(L.Place)), L.Pos.Z), Speed);
		return;
	}
	FVector Away = (L.Pos - L.React.Point).GetSafeNormal2D();
	Away = Away.IsNearlyZero() ? FRotator(0, L.Yaw, 0).Vector() : Away;
	Away = Away.RotateAngleAxis(Random.FRandRange(-35, 35), FVector::UpVector);
	Walk(L, L.Pos + Away * 12 * M, Speed);
}

// --- senses

void FPeopleSim::Sense(FLive& L)
{
	if (L.React.Kind != EHoamatReaction::None || View.bInVehicle)
	{
		return;
	}
	const float Distance = FVector::Dist2D(L.Pos, View.Player);
	if (Distance > NoticeDistance * M || !CanSee(L, View.Player))
	{
		return;
	}
	if (L.LookLeft <= 0 && Random.FRand() < 0.15f)
	{
		L.LookLeft = Random.FRandRange(1, 3);
		const FVector Eyes = View.Player + FVector(0, 0, EyeHeight);
		Bodies->LookAt(L.Person, &Eyes);
	}
	if (Distance > Settings->GreetDistance * M || Now - GreetedAt[L.Person] < Settings->GreetAgainHours * 60)
	{
		// between the greetings a word about what they do
		if (L.SilentFor <= 0 && Random.FRand() < 0.01f)
		{
			const FPeopleWeather Weather = World->WeatherAt(int32(Now));
			const bool bOutside = !IsInside(L);
			const bool bWork = L.Activity >= 0 && L.Doing == EDoing::AtSpot && !L.bAtDoor && Data->Activities[L.Activity].Tags.Contains(TEXT("work"));
			Remark(L.Person, L.Activity == Data->Shelter && Weather.IsBad() ? TEXT("shelter") : bOutside && Weather.IsBad() ? TEXT("rain")
				: bOutside && Weather.Temperature < 2 ? TEXT("cold") : bOutside && Weather.Temperature > 30 ? TEXT("hot") : bWork ? TEXT("work") : TEXT("pass"));
		}
		return;
	}
	GreetedAt[L.Person] = Now;

	const float Opinion = Mind.OpinionOf(L.Person);
	if (!IsChild(L) && Mind.TakeForgiveness(L.Person))
	{
		Mind.Remember(L.Person, TEXT("forgiven"), int32(Now));
		Remark(L.Person, TEXT("forgive"));
	}
	else if (!IsChild(L) && Opinion < Revengeful && Trait(L, PeopleWords::Temper) > 0.6f && Trait(L, PeopleWords::Brave) > 0.5f)
	{
		Mind.Remember(L.Person, TEXT("revenged"), int32(Now));
		Mind.Judge(L.Person, 15);
		Begin(L, EHoamatReaction::FightBack, 8, View.Player, true);
		Remark(L.Person, TEXT("revenge"));
	}
	else if (Opinion < Revengeful && Trait(L, PeopleWords::Brave) < 0.4f)
	{
		Flee(L, View.Player, true);
	}
	else if (Opinion < -20)
	{
		// looks away
		Bodies->LookAt(L.Person, nullptr);
	}
	else if (Random.FRand() < 0.35f + 0.6f * Trait(L, PeopleWords::Friendly) + Opinion / 100)
	{
		if (Begin(L, EHoamatReaction::Greet, 2, View.Player, true))
		{
			if (Remark(L.Person, TEXT("greet")) && L.Doing != EDoing::AtSpot)
			{
				SetGesture(L, TEXT("wave"));
			}
			Mind.Remember(L.Person, TEXT("greeted"), int32(Now));
		}
	}
}

void FPeopleSim::SenseVehicles(FLive& L)
{
	if (L.bInVehicle || IsInside(L))
	{
		return;
	}
	for (const FVehicleNow& V : Vehicles)
	{
		const FVector To = L.Pos - V.At;
		const float Speed = V.Velocity.Size2D();
		const float Distance = To.Size2D();
		if (Speed < 2 * M || Distance > 40 * M)
		{
			continue;
		}
		const FVector Direction = V.Velocity.GetSafeNormal2D();
		const float Ahead = To | Direction;
		const FVector Beside = FVector(To.X, To.Y, 0) - Direction * Ahead;
		const float Seconds = Ahead / Speed;
		if (Speed > 3 * M && FMath::Abs(Ahead) < CarHalfLength * M && Beside.Size2D() < CarHalfWidth * M && !IsChild(L))
		{
			Hit(L.Person, V.Velocity, V.bByPlayer, true);
			return;
		}
		if (Ahead > 0 && Seconds < Settings->DodgeSeconds && Beside.Size2D() < Settings->DodgeDistance * M)
		{
			if (Rank(L.React.Kind) >= Rank(EHoamatReaction::StepAside))
			{
				continue;
			}
			const FVector Side = Beside.IsNearlyZero(1) ? FVector(-Direction.Y, Direction.X, 0) : Beside.GetSafeNormal2D();
			if (Begin(L, EHoamatReaction::StepAside, 2.5f, V.At))
			{
				LeaveSpot(L);
				Walk(L, L.Pos + Side * 2.5f * M, Settings->RunSpeed * M);
				const bool bClose = Seconds < 0.8f && Speed > 8 * M;
				Remark(L.Person, bClose ? TEXT("near_miss") : TEXT("step_aside"));
				if (bClose && V.bByPlayer)
				{
					Mind.Remember(L.Person, TEXT("near_miss"), int32(Now));
					Mind.Judge(L.Person, OpinionOfNearMiss);
				}
				if (bClose && IsChild(L))
				{
					Flee(L, V.At, V.bByPlayer);
				}
			}
		}
		else if (V.bByPlayer && Speed > Settings->RecklessSpeed * M && Distance < 8 * M && Now - RecklessAt[L.Person] > RecklessAgainMinutes)
		{
			RecklessAt[L.Person] = Now;
			Mind.Remember(L.Person, TEXT("reckless_driving"), int32(Now));
			Mind.Judge(L.Person, OpinionOfReckless);
			Mind.NoteDeed(TEXT("reckless_driving"), V.At, FName(), int32(Now), true);
			if (!IsChild(L) && Trait(L, PeopleWords::Patient) < 0.7f && Begin(L, EHoamatReaction::Angry, 3, V.At))
			{
				SetGesture(L, TEXT("angry"));
				Remark(L.Person, TEXT("reckless"));
			}
			if (!IsChild(L) && Speed > 1.8f * Settings->RecklessSpeed * M)
			{
				FHoamatCrime Crime;
				Crime.Kind = EHoamatCrime::RecklessDriving;
				Crime.Location = V.At;
				Crime.Severity = 3;
				Witness(L, Crime);
			}
		}
	}
}

void FPeopleSim::Horn(const FVector& At, bool bByPlayer)
{
	for (FLive& L : Live)
	{
		const float Distance = FVector::Dist2D(L.Pos, At);
		if (!L.bNear || L.bInVehicle || Distance > Settings->HornDistance * M || IsInside(L))
		{
			continue;
		}
		const bool bInTheWay = Distance < 10 * M && L.Doing != EDoing::AtSpot;
		if (bInTheWay && Begin(L, EHoamatReaction::StepAside, 2.5f, At))
		{
			Walk(L, L.Pos + (L.Pos - At).GetSafeNormal2D().RotateAngleAxis(60, FVector::UpVector) * 2 * M, 2 * M);
		}
		if (!bByPlayer)
		{
			continue;
		}
		Mind.Remember(L.Person, TEXT("horn"), int32(Now));
		Mind.Judge(L.Person, OpinionOfHorn * (1.5f - Trait(L, PeopleWords::Patient)));
		// the first time they only look up
		const int32 Times = Mind.Remembers(L.Person, TEXT("horn"), int32(Now) - 60);
		if (Times > 1 && Trait(L, PeopleWords::Patient) < 0.3f + 0.1f * Times && Begin(L, EHoamatReaction::Angry, 3, At, true))
		{
			SetGesture(L, TEXT("angry"));
		}
		else
		{
			Begin(L, EHoamatReaction::Look, 2, At, true);
		}
		Remark(L.Person, TEXT("horn"));
	}
}

void FPeopleSim::Vehicle(const FVector& At, const FVector& Velocity, bool bByPlayer)
{
	Vehicles.Add({ At, Velocity, bByPlayer });
}

void FPeopleSim::Hit(int32 Person, const FVector& Velocity, bool bByPlayer, bool bByVehicle)
{
	FLive* L = FindLive(Person);
	if (!L)
	{
		return;
	}
	if (IsChild(*L))
	{
		// nothing can happen to a child; it runs home
		Flee(*L, L->Pos - Velocity.GetSafeNormal2D() * M, bByPlayer);
		return;
	}
	const FVector From = L->Pos - Velocity.GetSafeNormal2D() * M;
	if (Begin(*L, EHoamatReaction::Fallen, 3 + FMath::Min(5.f, Velocity.Size2D() / (3 * M)), From, false))
	{
		LeaveSpot(*L);
		L->React.bByPlayer = bByPlayer;
		Walk(*L, L->Pos + Velocity.GetClampedToMaxSize2D(3 * M) * 0.5f, FMath::Min(Velocity.Size2D(), 6 * M));
		SetGesture(*L, TEXT("sit"));
		Remark(Person, TEXT("hit"));
	}
	if (bByPlayer)
	{
		Mind.Judge(Person, OpinionOfHit);
		FHoamatCrime Done;
		Done.Kind = bByVehicle ? EHoamatCrime::HitAndRun : EHoamatCrime::Assault;
		Done.Location = L->Pos;
		Done.Severity = bByVehicle ? 7 : 5;
		Done.Victim = Data->Persons[Person].Id;
		Crime(Done);
	}
}

void FPeopleSim::Danger(const FVector& At, float Radius)
{
	NoteDanger(At);
	for (FLive& L : Live)
	{
		if (FVector::Dist2D(L.Pos, At) < Radius)
		{
			Flee(L, At, false);
		}
	}
}

void FPeopleSim::Crash(const FVector& At, float Strength, bool bByPlayer)
{
	int32 Helpers = 0;
	for (FLive& L : Live)
	{
		const float Distance = FVector::Dist2D(L.Pos, At);
		if (!L.bNear || !CanSee(L, At) || Distance > Settings->SightDistance * M)
		{
			continue;
		}
		if (IsChild(L))
		{
			Flee(L, At, false);
			continue;
		}
		if (bByPlayer)
		{
			Mind.Remember(L.Person, TEXT("crash"), int32(Now));
		}
		// a few help, the others look or film
		if (Helpers < 3 && Strength >= 3 && Trait(L, PeopleWords::Helpful) + Trait(L, PeopleWords::Brave) > 1.1f && Begin(L, EHoamatReaction::Help, 20, At))
		{
			LeaveSpot(L);
			++Helpers;
		}
		else if (L.Age >= FilmFromAge && L.Age < FilmToAge && Random.FRand() < 0.3f && Begin(L, EHoamatReaction::Film, Random.FRandRange(8, 20), At))
		{
			SetGesture(L, TEXT("phone"), TEXT("phone"));
			Remark(L.Person, TEXT("film"));
		}
		else
		{
			Begin(L, EHoamatReaction::Look, 5, At);
		}
	}
}

void FPeopleSim::Deed(FName What, const FVector& At, int32 Person)
{
	bool bSeen = false;
	for (const FLive& L : Live)
	{
		if (L.Person != Person && FVector::Dist2D(L.Pos, At) < Settings->SightDistance * M && CanSee(L, At))
		{
			bSeen = true;
			Mind.Remember(L.Person, What, int32(Now));
		}
	}
	if (Data->Persons.IsValidIndex(Person))
	{
		Mind.Remember(Person, What, int32(Now));
	}
	Mind.NoteDeed(What, At, Data->Persons.IsValidIndex(Person) ? Data->Persons[Person].Id : FName(), int32(Now), bSeen);
}

void FPeopleSim::Crime(const FHoamatCrime& Crime)
{
	bool bSeen = false;
	if (Crime.Severity >= Frightening)
	{
		NoteDanger(Crime.Location);
	}
	const int32 Victim = Data->FindPerson(Crime.Victim);
	// smoke and a bang are noticed from everywhere, also behind the back
	const bool bBig = Crime.Kind == EHoamatCrime::Explosion || Crime.Kind == EHoamatCrime::Fire;
	const float Reach = (bBig ? 2 : 1) * Settings->SightDistance * M;
	const bool bQuiet = Crime.Kind == EHoamatCrime::Theft || Crime.Kind == EHoamatCrime::Threat || Crime.Kind == EHoamatCrime::Robbery || Crime.Kind == EHoamatCrime::RecklessDriving;
	const float Loud = bQuiet ? 0 : NoisePerSeverity * Crime.Severity * M;
	for (FLive& L : Live)
	{
		if (L.Person == Victim)
		{
			bSeen = true;
			Suffer(L, Crime);
		}
		else if (FVector::Dist2D(L.Pos, Crime.Location) < Reach && (bBig || CanSee(L, Crime.Location)))
		{
			bSeen = true;
			Witness(L, Crime);
		}
		else if (FVector::Dist2D(L.Pos, Crime.Location) < Loud && !IsChild(L))
		{
			bSeen = true;
			if (Now - L.HeardAt > MinutesBetweenNoises)
			{
				L.HeardAt = Now;
				FHoamatCrimeSeen Heard;
				Heard.Crime = Crime;
				Heard.Witness = Data->Persons[L.Person].Id;
				Heard.bHeard = true;
				Heard.Certainty = 0.1f;
				OnCrimeSeen.Broadcast(Heard);
			}
			Begin(L, EHoamatReaction::Look, 3, Crime.Location);
		}
	}
	if (Crime.bByPlayer)
	{
		Mind.NoteDeed(MemoryOf(Crime), Crime.Location, Crime.Victim, int32(Now), bSeen);
	}
	// the opinion also changes when nobody has a body there, for example of the owner of a broken fence
	if (Victim >= 0 && !HasBody(Victim) && Crime.bByPlayer)
	{
		Mind.Remember(Victim, MemoryOf(Crime), int32(Now));
		Mind.Judge(Victim, VictimPerSeverity * Crime.Severity);
	}
}

void FPeopleSim::Suffer(FLive& L, const FHoamatCrime& Crime)
{
	if (Crime.bByPlayer)
	{
		Mind.Remember(L.Person, MemoryOf(Crime), int32(Now));
		Mind.Judge(L.Person, VictimPerSeverity * Crime.Severity);
	}
	if (IsChild(L))
	{
		Flee(L, Crime.Location, Crime.bByPlayer);
		return;
	}
	L.Saw = Crime;
	if (L.React.Kind == EHoamatReaction::Fallen)
	{
		return;
	}
	const float Nerve = Trait(L, PeopleWords::Brave) + Trait(L, PeopleWords::Temper);
	const FVector Who = Crime.bByPlayer ? View.Player : Crime.Location;
	if (Crime.Kind == EHoamatCrime::Threat || Crime.Kind == EHoamatCrime::Robbery)
	{
		if (Nerve > 1.4f)
		{
			Begin(L, EHoamatReaction::FightBack, 8, Who, Crime.bByPlayer);
			Remark(L.Person, TEXT("fight_back"));
		}
		else if (Begin(L, EHoamatReaction::GiveIn, 5, Who, Crime.bByPlayer))
		{
			SetGesture(L, TEXT("scared"));
			Remark(L.Person, Crime.Kind == EHoamatCrime::Robbery ? TEXT("robbed") : TEXT("give_in"));
			OnEvent.Broadcast(L.Person, TEXT("person_gives_in"), Crime.Kind == EHoamatCrime::Robbery ? TEXT("robbery") : TEXT("threat"));
		}
	}
	else if (Crime.Kind == EHoamatCrime::Assault && Nerve > 1.2f && !View.bInVehicle)
	{
		Begin(L, EHoamatReaction::FightBack, 8, Who, Crime.bByPlayer);
		Remark(L.Person, TEXT("fight_back"));
	}
	else if (Crime.Severity >= Frightening)
	{
		Flee(L, Who, Crime.bByPlayer);
	}
	else if (Begin(L, EHoamatReaction::Angry, 6, Who, Crime.bByPlayer))
	{
		SetGesture(L, TEXT("angry"));
		Remark(L.Person, TEXT("destroyed"));
	}
}

void FPeopleSim::Witness(FLive& L, const FHoamatCrime& Crime)
{
	if (IsChild(L))
	{
		if (Crime.Severity >= WorthACall)
		{
			Flee(L, Crime.Location, Crime.bByPlayer);
		}
		return;
	}
	const bool bFirst = !L.Saw.IsSet();
	if (Crime.bByPlayer)
	{
		Mind.Remember(L.Person, TEXT("crime"), int32(Now));
		if (!Crime.What.IsNone())
		{
			Mind.Remember(L.Person, Crime.What, int32(Now));
		}
		Mind.Judge(L.Person, WitnessPerSeverity * Crime.Severity);
	}
	if (bFirst || L.Saw->Severity <= Crime.Severity)
	{
		L.Saw = Crime;
	}
	if (bFirst)
	{
		FHoamatCrimeSeen Seen;
		Seen.Crime = Crime;
		Seen.Witness = Data->Persons[L.Person].Id;
		const int32 Job = Data->Persons[L.Person].Job;
		Seen.bOfficer = Job >= 0 && Settings->PoliceJobs.Contains(Data->Jobs[Job].Id);
		Seen.Certainty = FMath::Clamp(1 - FVector::Dist2D(L.Pos, Crime.Location) / (Settings->SightDistance * M), 0.1f, 1.f);
		OnCrimeSeen.Broadcast(Seen);
	}
	if (L.React.Kind >= EHoamatReaction::CallPolice)
	{
		// a call breaks off when it becomes dangerous
		if (L.React.Kind == EHoamatReaction::CallPolice && Crime.Severity >= Frightening && FVector::Dist2D(L.Pos, Crime.Location) < 15 * M)
		{
			Flee(L, Crime.Location, Crime.bByPlayer);
		}
		return;
	}

	const float Distance = FVector::Dist2D(L.Pos, Crime.Location) / M;
	const float Fear = Crime.Severity - 6 * (Trait(L, PeopleWords::Brave) - 0.5f) - Distance * 0.06f;
	if (Fear > Frightening)
	{
		Flee(L, Crime.Location, Crime.bByPlayer);
		// panic spreads, but only from those who saw it
		for (FLive& Other : Live)
		{
			if (Other.React.Kind < EHoamatReaction::StepAside && FVector::DistSquared2D(Other.Pos, L.Pos) < FMath::Square(PanicDistance * M) && Random.FRand() < PanicChance)
			{
				Flee(Other, Crime.Location, Crime.bByPlayer);
			}
		}
	}
	else if (Crime.Severity >= Frightening && !Crime.Victim.IsNone() && Trait(L, PeopleWords::Helpful) > 0.7f && Begin(L, EHoamatReaction::Help, 25, Crime.Location))
	{
		LeaveSpot(L);
	}
	else if (Crime.Severity >= WorthACall && Trait(L, PeopleWords::LawAbiding) > 0.55f && Begin(L, EHoamatReaction::CallPolice, Settings->CallSeconds, Crime.Location))
	{
		SetGesture(L, TEXT("phone"), TEXT("phone"));
		Remark(L.Person, TEXT("call_police"));
	}
	else if (L.Age >= FilmFromAge && L.Age < FilmToAge && Begin(L, EHoamatReaction::Film, Random.FRandRange(8, 25), Crime.Location))
	{
		SetGesture(L, TEXT("phone"), TEXT("phone"));
		Remark(L.Person, TEXT("film"));
	}
	else if (Trait(L, PeopleWords::Patient) < 0.6f && Begin(L, EHoamatReaction::Angry, 5, Crime.Location, Crime.bByPlayer))
	{
		SetGesture(L, TEXT("angry"));
		Remark(L.Person, TEXT("reckless"));
	}
	else
	{
		Begin(L, EHoamatReaction::Look, 6, Crime.Location);
	}
}

// --- chats among each other

void FPeopleSim::Chat(FLive& L, float Seconds)
{
	if (L.Doing != EDoing::AtSpot || L.bAtDoor || L.React.Kind != EHoamatReaction::None || Data->Spots[L.Spot].Group < 0 || L.Activity == Data->Sleep || (L.ChatIn -= Seconds) > 0)
	{
		return;
	}
	L.ChatIn = Random.FRandRange(6, 14);
	const bool bHeard = FVector::DistSquared(L.Pos, View.Player) < FMath::Square(15 * M);
	if (L.ReplyTo >= 0)
	{
		const int32 To = L.ReplyTo;
		L.ReplyTo = INDEX_NONE;
		if (bHeard)
		{
			const FPeopleRelation* Relation = Data->Persons[L.Person].RelationTo(To);
			Remark(L.Person, TEXT("chat_reply"), Relation ? Relation->Kind : FName(TEXT("stranger")));
		}
		return;
	}
	TArray<int32, TInlineAllocator<8>> Mates;
	for (const int32 Spot : Data->Groups[Data->Spots[L.Spot].Group])
	{
		if (Occupant[Spot] >= 0 && Occupant[Spot] != L.Person)
		{
			Mates.Add(Occupant[Spot]);
		}
	}
	if (Mates.Num() == 0)
	{
		return;
	}
	FLive* Mate = FindLive(Mates[Random.RandHelper(Mates.Num())]);
	if (!Mate || Mate->React.Kind != EHoamatReaction::None)
	{
		return;
	}
	const FVector Eyes = Mate->Pos + FVector(0, 0, 150);
	const FVector Mine = L.Pos + FVector(0, 0, 150);
	L.LookLeft = Mate->LookLeft = 5;
	Bodies->LookAt(L.Person, &Eyes);
	Bodies->LookAt(Mate->Person, &Mine);
	const bool bTalking = Data->Activities[L.Activity].Gesture.IsNone() || L.Gesture == TEXT("talk") || L.Gesture == TEXT("listen");
	if (bTalking)
	{
		SetGesture(L, TEXT("talk"));
		SetGesture(*Mate, TEXT("listen"));
	}
	if (bHeard)
	{
		const FPeopleRelation* Relation = Data->Persons[L.Person].RelationTo(Mate->Person);
		if (Remark(L.Person, TEXT("chat"), Relation ? Relation->Kind : FName(TEXT("stranger"))))
		{
			Mate->ReplyTo = L.Person;
			Mate->ChatIn = Random.FRandRange(2.5f, 4);
		}
	}
}
