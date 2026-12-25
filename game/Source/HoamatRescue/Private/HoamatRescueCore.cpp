#include "HoamatRescueCore.h"

namespace
{
	const FName FireEngine(TEXT("FireEngine")), Ambulance(TEXT("Ambulance")), Officer(TEXT("Officer"));
	constexpr float Walking = 1.6f, Hurrying = 3.2f, Running = 4.8f;
	/** The hose and the pump are ready after so many seconds */
	constexpr float Ready = 8;

	float Flat(const FVector& A, const FVector& B)
	{
		return float(FVector::Dist2D(A, B));
	}

	/** Direction on the ground, or Else if there is none */
	FVector Toward(const FVector& From, const FVector& To, const FVector& Else)
	{
		const FVector Way(To.X - From.X, To.Y - From.Y, 0);
		const double Length = Way.Size();
		return Length > 1e-3 ? Way / Length : Else;
	}

	float YawOf(const FVector& Way)
	{
		return float(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)));
	}
}

void FRescueCore::Init(IRescueWorld& InWorld, const FRescueLimits& InLimits)
{
	World = &InWorld;
	Limits = InLimits;
	Units.Reset();
}

float FRescueCore::VolunteerSeconds(float Hour, bool bWeekend)
{
	// at night out of bed, on a working day from the field, in the evening they are in the village anyway
	const bool bNight = Hour < 6 || Hour >= 23;
	return bNight ? 50.f : bWeekend || Hour >= 17 ? 25.f : 38.f;
}

int32 FRescueCore::Send(const FRescueOrder& Order)
{
	if (!World || Units.Num() >= Limits.Units)
	{
		return 0;
	}
	FRescueUnit Unit;
	Unit.Id = ++Last;
	Unit.Order = Order;
	Unit.Tank = Limits.Tank;
	if (Order.Kind == FireEngine)
	{
		Unit.Wait = VolunteerSeconds(World->Hour(), World->Weekend());
		World->CallVolunteers(Order.From);
	}
	if (Order.Kind == Officer)
	{
		FRescuePerson One;
		One.Role = ERescueRole::Officer;
		One.At = Order.From;
		One.At.Z = World->Ground(One.At);
		One.Goal = One.At;
		Unit.Crew.Add(One);
		Unit.Phase = ERescuePhase::Working;
	}
	Units.Add(Unit);
	return Last;
}

const FRescueUnit* FRescueCore::Find(int32 Unit) const
{
	for (const FRescueUnit& One : Units)
	{
		if (One.Id == Unit)
		{
			return &One;
		}
	}
	return nullptr;
}

FVector FRescueCore::PlaceOf(const FRescueUnit& Unit) const
{
	return Unit.Order.Kind == Officer ? Unit.Crew[0].At : Unit.Vehicle > 0 ? Unit.Seen.At : Unit.Order.From;
}

void FRescueCore::Change(int32 Id, const FRescueOrder& Order)
{
	for (FRescueUnit& Unit : Units)
	{
		if (Unit.Id != Id || Unit.Phase == ERescuePhase::Leaving)
		{
			continue;
		}
		const FName Kind = Unit.Order.Kind;
		const FVector From = Unit.Order.From;
		Unit.Order = Order;
		Unit.Order.Kind = Kind;
		Unit.Order.From = From;
		if (Unit.Vehicle > 0 && Unit.Phase == ERescuePhase::Driving)
		{
			World->Redirect(Unit.Vehicle, Unit.Order);
		}
	}
}

void FRescueCore::Dismiss(int32 Id)
{
	for (FRescueUnit& Unit : Units)
	{
		if (Unit.Id == Id && Unit.Phase != ERescuePhase::Leaving)
		{
			SetPhase(Unit, ERescuePhase::Leaving);
		}
	}
}

void FRescueCore::SetPhase(FRescueUnit& Unit, ERescuePhase Phase)
{
	Unit.Phase = Phase;
	Unit.Age = 0;
	Unit.bMonitor = false;
}

FVector FRescueCore::Beside(const FRescueVehicle& Vehicle, float Forward, float Right) const
{
	const double Turn = FMath::DegreesToRadians(double(Vehicle.Yaw));
	const double C = FMath::Cos(Turn), S = FMath::Sin(Turn);
	FVector Out(Vehicle.At.X + C * Forward - S * Right, Vehicle.At.Y + S * Forward + C * Right, Vehicle.At.Z);
	Out.Z = World->Ground(Out);
	return Out;
}

void FRescueCore::Look(FRescuePerson& Person, const FVector& At, float Seconds)
{
	const float Want = YawOf(Toward(Person.At, At, FVector(1, 0, 0)));
	float Turn = FMath::Fmod(Want - Person.Yaw, 360.f);
	Turn += Turn > 180 ? -360.f : Turn < -180 ? 360.f : 0.f;
	Person.Yaw += FMath::Clamp(Turn, -240 * Seconds, 240 * Seconds);
}

bool FRescueCore::Avoid(FRescuePerson& Person, float Seconds)
{
	FVector Away;
	if (Person.Dodging <= 0 && World->Threat(Person.At, Away))
	{
		Person.Dodging = 0.9f;
		Person.Away = Toward(FVector(0, 0, 0), Away, FVector(1, 0, 0));
	}
	if (Person.Dodging <= 0)
	{
		return false;
	}
	Person.Dodging -= Seconds;
	Person.Act = ERescueAct::Dodge;
	Person.At += Person.Away * (5.5 * Seconds);
	Person.At.Z = World->Ground(Person.At);
	// the old way does not start here any more
	Person.Points.Reset();
	Person.Goal = Person.At;
	return true;
}

bool FRescueCore::Go(FRescuePerson& Person, const FVector& Goal, float Speed, float Seconds, float Near)
{
	if (Flat(Person.At, Goal) <= Near)
	{
		Person.Points.Reset();
		return true;
	}
	if (Person.Points.Num() == 0 || Flat(Person.Goal, Goal) > 1)
	{
		Person.Goal = Goal;
		Person.Points.Reset();
		World->Way(Person.At, Goal, Person.Points);
		Person.Points.Add(Goal);
	}
	double Left = Speed * Seconds;
	while (Left > 0 && Person.Points.Num() > 0)
	{
		const FVector Next = Person.Points[0];
		const double Length = Flat(Person.At, Next);
		if (Length <= Left)
		{
			Person.At = Next;
			Left -= Length;
			Person.Points.RemoveAt(0);
			continue;
		}
		const FVector Way = Toward(Person.At, Next, FVector(1, 0, 0));
		Look(Person, Next, Seconds);
		Person.At += Way * Left;
		Left = 0;
	}
	Person.At.Z = World->Ground(Person.At);
	Person.Act = Speed > 2.5f ? ERescueAct::Run : ERescueAct::Walk;
	return Flat(Person.At, Goal) <= Near;
}

void FRescueCore::GetOut(FRescueUnit& Unit)
{
	const auto Add = [&](ERescueRole Role, float Forward, float Right)
	{
		FRescuePerson One;
		One.Role = Role;
		One.At = Beside(Unit.Seen, Forward, Right);
		One.Goal = One.At;
		One.Yaw = Unit.Seen.Yaw + (Right > 0 ? 90 : -90);
		Unit.Crew.Add(One);
	};
	if (Unit.Order.Kind == FireEngine)
	{
		Add(ERescueRole::Leader, 1.9f, 1.8f);
		Add(ERescueRole::Nozzle, 0.8f, 1.8f);
		Add(ERescueRole::Helper, 0.8f, -1.8f);
		Add(ERescueRole::Pump, 1.9f, -1.8f);
	}
	else if (Unit.Order.Kind == Ambulance)
	{
		Add(ERescueRole::Medic, 1.6f, 1.6f);
		Add(ERescueRole::Medic, 1.6f, -1.6f);
		Unit.Stretcher = Beside(Unit.Seen, -3.8f, 0);
		Unit.StretcherYaw = Unit.Seen.Yaw;
	}
}

bool FRescueCore::GetIn(FRescueUnit& Unit, float Seconds)
{
	if (Unit.Order.Kind == Officer)
	{
		// on foot he goes back to where he came from
		FRescuePerson& One = Unit.Crew[0];
		return !Avoid(One, Seconds) && Go(One, Unit.Order.From, Walking, Seconds, 1);
	}
	bool bAll = true;
	for (int32 i = 0; i < Unit.Crew.Num(); ++i)
	{
		FRescuePerson& One = Unit.Crew[i];
		if (One.bInside)
		{
			continue;
		}
		bAll = false;
		if (Avoid(One, Seconds))
		{
			continue;
		}
		const FVector Door = Beside(Unit.Seen, i % 2 ? 0.8f : 1.9f, i < 2 ? 1.7f : -1.7f);
		if (Go(One, Door, Walking, Seconds, 0.6f))
		{
			One.bInside = true;
			One.Act = ERescueAct::Stand;
		}
	}
	return bAll;
}

void FRescueCore::LayHose(FRescueUnit& Unit)
{
	const FRescuePerson* Nozzle = nullptr;
	for (const FRescuePerson& One : Unit.Crew)
	{
		Nozzle = One.Role == ERescueRole::Nozzle && !One.bInside ? &One : Nozzle;
	}
	if (!Nozzle)
	{
		Unit.Hose.Reset();
		return;
	}
	if (Unit.Hose.Num() == 0)
	{
		Unit.Hose.Add(Beside(Unit.Seen, -2.4f, 0.8f));
	}
	// it lies where he went, and is pulled straight when he comes back
	while (Unit.Hose.Num() > 1 && Flat(Unit.Hose.Last(), Nozzle->At) > Flat(Unit.Hose[Unit.Hose.Num() - 2], Nozzle->At))
	{
		Unit.Hose.RemoveAt(Unit.Hose.Num() - 1);
	}
	if (Flat(Unit.Hose.Last(), Nozzle->At) > 2 && Unit.Hose.Num() < 60)
	{
		Unit.Hose.Add(Nozzle->At);
	}
}

void FRescueCore::FightFire(FRescueUnit& Unit, float Seconds)
{
	TArray<FRescueFire> Fires;
	World->Fires(Unit.Order.To, 45, Fires);
	Unit.Quiet = Fires.Num() == 0 ? Unit.Quiet + Seconds : 0;
	if (Unit.Quiet > Limits.Watch || Unit.Age > Limits.MostWork)
	{
		SetPhase(Unit, ERescuePhase::Packing);
		return;
	}

	// water
	if (Unit.bLine)
	{
		Unit.Tank = FMath::Min(Limits.Tank, Unit.Tank + Limits.HydrantFlow * Seconds);
	}
	else if (Unit.Tank <= 0)
	{
		Unit.Refill += Seconds;
		if (Unit.Refill > Limits.Tanker)
		{
			Unit.Refill = 0;
			Unit.Tank = Limits.Tank;
		}
	}

	FRescuePerson* Nozzle = nullptr;
	for (FRescuePerson& One : Unit.Crew)
	{
		Nozzle = One.Role == ERescueRole::Nozzle ? &One : Nozzle;
	}
	// the nearest one that really burns; the old target counts as nearer, so that he does not turn to and fro
	Unit.bTarget = false;
	double Best = 1e9, Strong = 0;
	FVector Target = Unit.Target, Near = Unit.Target;
	double Closest = 1e9;
	for (const FRescueFire& Fire : Fires)
	{
		const double Far = Flat(Fire.At, Nozzle->At);
		const double Cost = Far - 8 * Fire.Power - (Flat(Fire.At, Unit.Target) < 0.5f ? 4 : 0);
		if (Cost < Best)
		{
			Best = Cost;
			Target = Fire.At;
			Unit.bTarget = true;
		}
		if (Far < Closest)
		{
			Closest = Far;
			Near = Fire.At;
		}
		if (Fire.Power > Strong && Flat(Fire.At, Unit.Seen.At) < Limits.MonitorReach)
		{
			Strong = Fire.Power;
			Unit.MonitorAim = Fire.At;
		}
	}
	Unit.Target = Target;
	const bool bReady = Unit.Age > Ready;

	// the one on the roof helps with big flames, as long as there is enough for the hose
	Unit.bMonitor = bReady && Strong > 0.45 && Unit.Tank > 0.35f * Limits.Tank;
	if (Unit.bMonitor)
	{
		const float Litres = FMath::Min(Unit.Tank, Limits.MonitorFlow * Seconds);
		Unit.Tank -= Litres;
		World->Water(Unit.MonitorAim, 2, Litres);
	}

	for (FRescuePerson& One : Unit.Crew)
	{
		if (Avoid(One, Seconds))
		{
			continue;
		}
		One.Act = ERescueAct::Stand;
		switch (One.Role)
		{
		case ERescueRole::Nozzle:
		{
			One.Aim = Unit.Target;
			if (!Unit.bTarget)
			{
				break;
			}
			if (Closest < Limits.Nearest)
			{
				// it came to him: back, looking at it
				Go(One, One.At + Toward(Near, One.At, FVector(1, 0, 0)) * 3.0, Hurrying, Seconds);
				break;
			}
			const FVector Wind = World->Wind();
			const FVector FromHere = Toward(Unit.Target, One.At, FVector(1, 0, 0));
			// against the wind, but not round the whole fire
			const FVector Side = FromHere - FVector(Wind.X, Wind.Y, 0) * (0.12 * FMath::Min(1.0, 5 / FMath::Max(1.0, Wind.Size())));
			FVector Goal = Unit.Target + Toward(FVector(0, 0, 0), Side, FromHere) * double(Limits.Stand);
			if (Flat(Goal, Unit.Seen.At) > Limits.HoseLength)
			{
				Goal = Unit.Seen.At + Toward(Unit.Seen.At, Goal, FVector(1, 0, 0)) * double(Limits.HoseLength);
			}
			const float Far = Flat(One.At, Unit.Target);
			if (Far > Limits.Reach - 1)
			{
				Go(One, Goal, Hurrying, Seconds);
			}
			else if (bReady && Unit.Tank > 0)
			{
				const float Litres = FMath::Min(Unit.Tank, Limits.HoseFlow * Seconds);
				Unit.Tank -= Litres;
				World->Water(Unit.Target, 1.5f, Litres);
				One.Act = ERescueAct::Spray;
				Look(One, Unit.Target, Seconds);
			}
			break;
		}
		case ERescueRole::Helper:
			if (!Unit.bHydrant && Unit.Think <= 0)
			{
				Unit.bHydrant = World->Hydrant(Unit.Seen.At, 90, Unit.HydrantAt);
				Unit.Think = 1e6f;
			}
			if (Unit.bHydrant && !Unit.bLine)
			{
				if (Go(One, Unit.HydrantAt, Hurrying, Seconds, 1))
				{
					One.Act = ERescueAct::Work;
					Look(One, Unit.HydrantAt, Seconds);
					Unit.CareTime += Seconds;
					Unit.bLine = Unit.CareTime > 6;
				}
			}
			else
			{
				// behind the one with the hose
				const FVector Back = Nozzle->At + Toward(Unit.Target, Nozzle->At, FVector(1, 0, 0)) * 2.2;
				if (Go(One, Back, Walking, Seconds, 1.2f))
				{
					Look(One, Unit.Target, Seconds);
					One.Act = Nozzle->Act == ERescueAct::Spray ? ERescueAct::Work : ERescueAct::Stand;
				}
			}
			break;
		case ERescueRole::Pump:
			if (Go(One, Beside(Unit.Seen, -3.6f, 0.4f), Walking, Seconds))
			{
				One.Act = ERescueAct::Work;
				Look(One, Unit.Seen.At, Seconds);
			}
			break;
		default:
		{
			// the leader: between engine and fire, but well away
			const FVector Goal = Unit.Seen.At + Toward(Unit.Seen.At, Unit.Order.To, FVector(1, 0, 0)) * 4.5;
			if (Go(One, Goal, Walking, Seconds, 0.8f))
			{
				Look(One, Unit.bTarget ? Unit.Target : Unit.Order.To, Seconds);
			}
			break;
		}
		}
	}
	LayHose(Unit);
}

void FRescueCore::Help(FRescueUnit& Unit, float Seconds)
{
	FVector Patient = Unit.Order.To;
	if (Unit.Care < 2 && !World->Patient(Unit.Order.To, 12, Patient))
	{
		// up and away already
		SetPhase(Unit, ERescuePhase::Packing);
		return;
	}
	FRescuePerson& A = Unit.Crew[0];
	FRescuePerson& B = Unit.Crew[1];
	const bool bA = !Avoid(A, Seconds), bB = !Avoid(B, Seconds);
	if (!bA || !bB)
	{
		// nobody is dropped: they wait for each other
		return;
	}
	A.Act = B.Act = ERescueAct::Stand;
	const FVector Rear = Beside(Unit.Seen, -4.2f, 0);
	if (Unit.Care == 0)
	{
		// one with the bag, the other with the stretcher
		const FVector Way = Toward(Unit.Seen.At, Patient, FVector(1, 0, 0));
		const FVector Side(-Way.Y, Way.X, 0);
		const bool bThereA = Go(A, Patient + Side * 0.8, Hurrying, Seconds);
		const bool bGot = Unit.bStretcher || Go(B, Rear, Hurrying, Seconds);
		Unit.bStretcher = bGot;
		if (bGot)
		{
			const bool bThereB = Go(B, Patient - Side * 1.6, Hurrying, Seconds);
			Unit.Stretcher = Patient - Side * 0.9;
			if (!bThereB)
			{
				Unit.Stretcher = B.At - Toward(B.At, Patient, Way) * 1.2;
			}
			Unit.StretcherYaw = bThereB ? YawOf(Way) : B.Yaw;
			if (bThereA && bThereB)
			{
				Unit.Care = 1;
				Unit.CareTime = 0;
			}
		}
		Unit.Stretcher.Z = World->Ground(Unit.Stretcher);
		if (bThereA)
		{
			A.Act = ERescueAct::Work;
			Look(A, Patient, Seconds);
		}
	}
	else if (Unit.Care == 1)
	{
		A.Act = B.Act = ERescueAct::Work;
		Look(A, Patient, Seconds);
		Look(B, Patient, Seconds);
		Unit.CareTime += Seconds;
		if (Unit.CareTime > 14)
		{
			Unit.Care = 2;
			Unit.bOnIt = true;
			World->Carried(Unit.Stretcher, false);
		}
	}
	else if (Unit.Care == 2)
	{
		// the first one goes to the vehicle, the other keeps behind the stretcher
		const bool bThere = Go(A, Rear, Walking * 0.8f, Seconds, 0.5f);
		const FVector Way = Toward(B.At, A.At, FVector(1, 0, 0));
		const FVector Behind = A.At - Way * 2.4;
		const FVector Step = Behind - B.At;
		const double Most = 2.4 * Seconds, Length = FMath::Max(1e-6, Step.Size2D());
		B.At += Step * FMath::Min(1.0, Most / Length);
		B.At.Z = World->Ground(B.At);
		B.Yaw = YawOf(Way);
		A.Act = B.Act = ERescueAct::Carry;
		Unit.Stretcher = (A.At + B.At) * 0.5;
		Unit.StretcherYaw = YawOf(Way);
		World->Carried(Unit.Stretcher, false);
		if (bThere)
		{
			Unit.Care = 3;
			Unit.CareTime = 0;
		}
	}
	else
	{
		A.Act = B.Act = ERescueAct::Work;
		Unit.CareTime += Seconds;
		if (Unit.CareTime > 4)
		{
			World->Carried(Unit.Stretcher, true);
			Unit.bStretcher = Unit.bOnIt = false;
			Unit.Care = 4;
			SetPhase(Unit, ERescuePhase::Packing);
		}
	}
}

void FRescueCore::Patrol(FRescueUnit& Unit, float Seconds)
{
	FRescuePerson& One = Unit.Crew[0];
	const FVector Goal = Unit.Order.bFollow ? World->Player() : Unit.Order.To;
	if (Avoid(One, Seconds))
	{
		return;
	}
	One.Act = ERescueAct::Stand;
	const float Far = Flat(One.At, Goal);
	// he keeps an arm's length, and does not start for every step of the player
	const bool bGoing = One.Points.Num() > 0;
	if (Far > (bGoing ? 1.6f : 3))
	{
		Go(One, Goal, Far > 12 && Unit.Order.bBlueLight ? Running : Walking, Seconds, 1.5f);
	}
	else
	{
		One.Points.Reset();
		Look(One, Goal, Seconds);
	}
}

void FRescueCore::Tick(float Seconds)
{
	if (!World || Seconds <= 0)
	{
		return;
	}
	for (int32 i = Units.Num() - 1; i >= 0; --i)
	{
		FRescueUnit& Unit = Units[i];
		Unit.Age += Seconds;
		if (Unit.Vehicle > 0)
		{
			const FRescueVehicle Now = World->Vehicle(Unit.Vehicle);
			// a wreck stays where it was seen last
			Unit.Seen.bLost = Now.bLost;
			Unit.Seen = Now.bLost ? Unit.Seen : Now;
		}
		switch (Unit.Phase)
		{
		case ERescuePhase::Alarm:
			Unit.Wait -= Seconds;
			if (Unit.Wait <= 0)
			{
				Unit.Vehicle = World->Drive(Unit.Order);
				Unit.Seen.At = Unit.Order.From;
				SetPhase(Unit, Unit.Vehicle > 0 ? ERescuePhase::Driving : ERescuePhase::Lost);
			}
			break;
		case ERescuePhase::Driving:
			if (Unit.Seen.bLost)
			{
				SetPhase(Unit, ERescuePhase::Lost);
			}
			else if (Unit.Seen.bThere && (Unit.Order.Kind == FireEngine || Unit.Order.Kind == Ambulance))
			{
				GetOut(Unit);
				SetPhase(Unit, ERescuePhase::Working);
			}
			break;
		case ERescuePhase::Working:
			if (Unit.Order.Kind == Officer)
			{
				Patrol(Unit, Seconds);
			}
			else if (Unit.Order.Kind == FireEngine)
			{
				FightFire(Unit, Seconds);
			}
			else
			{
				Help(Unit, Seconds);
			}
			break;
		case ERescuePhase::Packing:
			if (GetIn(Unit, Seconds) || Unit.Age > 120)
			{
				SetPhase(Unit, ERescuePhase::Finished);
			}
			LayHose(Unit);
			break;
		case ERescuePhase::Leaving:
			if (Unit.bOnIt)
			{
				World->Carried(Unit.Stretcher, true);
				Unit.bStretcher = Unit.bOnIt = false;
			}
			if (GetIn(Unit, Seconds) || Unit.Age > 120)
			{
				if (Unit.Vehicle > 0)
				{
					World->Leave(Unit.Vehicle);
				}
				Units.RemoveAt(i);
				continue;
			}
			LayHose(Unit);
			break;
		default:
			break;
		}
	}
}
