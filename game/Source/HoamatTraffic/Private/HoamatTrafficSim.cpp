#include "HoamatTrafficSim.h"

#include "Algo/Reverse.h"

namespace HoamatTraffic
{
	namespace
	{
		constexpr uint8 NoWay = 255, ToLeft = 254, ToRight = 253;
		constexpr float CellSize = 16;
		constexpr int32 CellCount = 4096;
		constexpr float StopGap = 1.8f;			// between standing vehicles
		constexpr float Hardest = 8;			// m/s2, all that tyres can do
		constexpr float PathSight = 170;		// metres of the route that are worked out in advance

		FVector2f Flat(const FVector3f& P) { return FVector2f(P.X, P.Y); }
		FVector2f RightOf(const FVector2f& D) { return FVector2f(-D.Y, D.X); }
		float Dot(const FVector2f& A, const FVector2f& B) { return A.X * B.X + A.Y * B.Y; }

		int32 CellOf(int32 X, int32 Y)
		{
			return int32((uint32(X) * 73856093u ^ uint32(Y) * 19349663u) % uint32(CellCount));
		}

		/** Smallest turn from A to B */
		float Between(float A, float B)
		{
			return FMath::Atan2(FMath::Sin(B - A), FMath::Cos(B - A));
		}

	}

	static FVector2f Heading(float Yaw)
	{
		return FVector2f(FMath::Cos(Yaw), FMath::Sin(Yaw));
	}

	bool Touch(const FVector2f& PA, const FVector2f& DA, float LA, float WA, const FVector2f& PB, const FVector2f& DB, float LB, float WB)
	{
		const FVector2f D = PB - PA;
		const FVector2f RA = RightOf(DA), RB = RightOf(DB);
		const float C = FMath::Abs(Dot(DA, DB)), S = FMath::Abs(Dot(DA, RB));
		return FMath::Abs(Dot(D, DA)) < LA + LB * C + WB * S && FMath::Abs(Dot(D, RA)) < WA + LB * S + WB * C
			&& FMath::Abs(Dot(D, DB)) < LB + LA * C + WA * S && FMath::Abs(Dot(D, RB)) < WB + LA * S + WA * C;
	}

	FSim::FSim(const FNetwork& InNet, const FSettings& InSet, int32 Seed)
		: Net(InNet), Set(InSet), Random(Seed)
	{
		LaneHead.Init(INDEX_NONE, Net.Lanes.Num());
		PathHead.Init(INDEX_NONE, Net.Lanes.Num());
		CrossHead.Init(INDEX_NONE, Net.Ways.Num());
		WayHead.Init(INDEX_NONE, Net.Ways.Num());
		Cells.Init(INDEX_NONE, CellCount);
		Grants.SetNum(Net.Junctions.Num());
		Goals = Net.Goals;
		Tables.SetNum(Goals.Num() * int32(ERoads::Count));
		PlaceUser.Init(INDEX_NONE, Net.Places.Num());
		LotUser.Init(INDEX_NONE, Net.LotFirst.Num());
		Closed.Init(0, Net.Lanes.Num());
		FirstStop.Init(INDEX_NONE, Net.Lanes.Num());
		NextStop.Init(INDEX_NONE, Net.Stops.Num());
		for (int32 i = 0; i < Net.Stops.Num(); ++i)
		{
			NextStop[i] = FirstStop[Net.Stops[i].Lane];
			FirstStop[Net.Stops[i].Lane] = i;
			AddGoal(Net.Stops[i].Lane, Net.Stops[i].At);
		}
	}

	// ---- routes --------------------------------------------------------------------------------------

	bool FSim::MayUse(const FNetwork& Net, const TArray<uint8>& Closed, int32 Index, ERoads Roads)
	{
		const FLane& Lane = Net.Lanes[Index];
		if (Closed[Index])
		{
			return false;
		}
		switch (Roads)
		{
		case ERoads::Slow:
			return Lane.Class >= 2;
		case ERoads::Bus:
			return Net.MinWidth[Index] >= (Lane.bPath ? 4.f : 4.9f) && Net.MinRadius[Index] >= 6 && Lane.Class <= 6;
		case ERoads::Rescue:
			// a fire engine also gets through where no bus would go
			return Net.MinWidth[Index] >= 3.f && Net.MinRadius[Index] >= (Lane.bPath ? 2.5f : 4.f) && Lane.Class <= 6;
		default:
			return true;
		}
	}

	bool FSim::NearestLane(const FVector3f& P, float Reach, ERoads Roads, int32& Lane, float& S) const
	{
		return Net.NearestLane(P, Reach, false, Lane, S, [&](int32 Index) { return MayUse(Index, Roads); });
	}

	void FTableJob::Run()
	{
		// from the goal backwards, so that every lane learns its quickest way at once
		const FNetwork& N = *Net;
		Result.Choice.Init(NoWay, N.Lanes.Num());
		TArray<float> Costs;
		Costs.Init(1e9f, N.Lanes.Num());
		struct FOpen
		{
			float Cost;
			int32 Lane;
			bool operator<(const FOpen& O) const { return Cost < O.Cost; }
		};
		TArray<FOpen> Open;
		Costs[Lane] = 0;
		Result.Choice[Lane] = 0;
		Open.HeapPush(FOpen{ 0, Lane });
		const auto Reach = [&](int32 At, float Cost, uint8 Choice)
		{
			if (Cost < Costs[At] && FSim::MayUse(N, Closed, At, Roads))
			{
				Costs[At] = Cost;
				Result.Choice[At] = Choice;
				Open.HeapPush(FOpen{ Cost, At });
			}
		};
		while (Open.Num() > 0)
		{
			FOpen Best;
			Open.HeapPop(Best, EAllowShrinking::No);
			if (Best.Cost > Costs[Best.Lane])
			{
				continue;
			}
			const FLane& L = N.Lanes[Best.Lane];
			const float Limit = FMath::Max(N.Points[L.First].Limit, uint8(10)) / 3.6f;
			// narrow and winding roads take longer than their speed limit says
			const float Speed = FMath::Min(Limit, L.Class >= 5 ? 8.f : 40.f) * (Roads == ERoads::Slow ? .6f : 1.f);
			const float Here = Best.Lane == Lane ? 0 : L.Length / Speed + (L.bPath && L.Turn != ETurn::Straight ? 3.f : 0.f);
			for (int32 i = N.FirstPrev[Best.Lane]; i < N.FirstPrev[Best.Lane + 1]; ++i)
			{
				const int32 Before = N.Prev[i];
				const FLane& Other = N.Lanes[Before];
				for (int32 k = 0; k < Other.NextCount; ++k)
				{
					if (N.Next[Other.FirstNext + k] == Best.Lane)
					{
						Reach(Before, Best.Cost + Here, uint8(k));
					}
				}
			}
			if (L.Left != INDEX_NONE)
			{
				Reach(L.Left, Best.Cost + Here + 6, ToRight);
			}
			if (L.Right != INDEX_NONE)
			{
				Reach(L.Right, Best.Cost + Here + 6, ToLeft);
			}
		}
		Result.Cost.SetNumUninitialized(Costs.Num());
		for (int32 i = 0; i < Costs.Num(); ++i)
		{
			Result.Cost[i] = uint16(FMath::Min(Costs[i] * 4, 65535.f));
		}
	}

	const FTable* FSim::Table(int32 Goal, ERoads Roads)
	{
		const int32 Index = Goal * int32(ERoads::Count) + int32(Roads);
		FTable& T = Tables[Index];
		if (T.Version != NetVersion && !T.bAsked)
		{
			TSharedPtr<FTableJob> Job = MakeShared<FTableJob>();
			Job->Net = &Net;
			Job->Closed = Closed;
			Job->Lane = Goals[Goal].Lane;
			Job->Roads = Roads;
			Job->Index = Index;
			Job->Result.Version = NetVersion;
			if (bAtOnce)
			{
				Job->Run();
				T = MoveTemp(Job->Result);
			}
			else
			{
				T.bAsked = true;
				Job->ReadyAt = Steps + 4;
				Jobs.Add(Job);
				if (StartJob)
				{
					StartJob(Job);
				}
			}
		}
		return T.Version >= 0 ? &T : nullptr;
	}

	void FSim::FinishTables()
	{
		// a few in each step, always the same ones, whether other threads help or not
		int32 Done = 0;
		while (Done < Jobs.Num() && Done < 3 && Jobs[Done]->ReadyAt <= Steps)
		{
			FTableJob& Job = *Jobs[Done++];
			if (FinishJob)
			{
				FinishJob(Job);
			}
			else
			{
				Job.Run();
			}
			// the goal may have become another one in the meantime
			const bool bSame = Goals[Job.Index / int32(ERoads::Count)].Lane == Job.Lane;
			Tables[Job.Index].bAsked = false;
			if (bSame)
			{
				Tables[Job.Index] = MoveTemp(Job.Result);
			}
		}
		for (int32 i = Done - 1; i >= 0; --i)
		{
			Jobs.RemoveAt(i);
		}
	}

	float FSim::TimeToGoal(int32 Lane, float S, int32 Goal, ERoads Roads)
	{
		const FTable* T = Table(Goal, Roads);
		if (!T || T->Choice[Lane] == NoWay)
		{
			return -1;
		}
		const FLane& L = Net.Lanes[Lane];
		const float Speed = FMath::Max(Net.Points[L.First].Limit, uint8(10)) / 3.6f * (Roads == ERoads::Slow ? .6f : 1.f);
		if (Lane == Goals[Goal].Lane)
		{
			return S <= Goals[Goal].At + 1 ? FMath::Max(0.f, Goals[Goal].At - S) / Speed : -1;
		}
		return T->Cost[Lane] / 4.f + (L.Length - S) / Speed;
	}

	int32 FSim::AddGoal(int32 Lane, float S)
	{
		FGoal Goal = {};
		Goal.Lane = Lane;
		Goal.At = S;
		Goal.P = Net.OnLane(Lane, S).P;
		Goal.Kind = EGoal::End;
		for (int32 i = Net.Goals.Num(); i < Goals.Num(); ++i)
		{
			if (Goals[i].Weight < 0)
			{
				Goals[i] = Goal;
				for (int32 k = 0; k < int32(ERoads::Count); ++k)
				{
					Tables[i * int32(ERoads::Count) + k].Version = -1;
				}
				return i;
			}
		}
		Goals.Add(Goal);
		Tables.SetNum(Goals.Num() * int32(ERoads::Count));
		return Goals.Num() - 1;
	}

	void FSim::ReleaseGoal(int32 Goal)
	{
		if (Goal >= Net.Goals.Num())
		{
			Goals[Goal].Weight = -1;
		}
	}

	void FSim::SetClosed(const FVector2f& P, float Radius, bool bClosed)
	{
		TArray<int32> Near;
		Net.LanesNear(P, Radius, Near);
		for (const int32 i : Near)
		{
			if (bClosed)
			{
				++Closed[i];
			}
			else if (Closed[i] > 0)
			{
				--Closed[i];
			}
		}
		++NetVersion;
		// others choose again at the next junction
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			FVehicle& V = Vehicles[i];
			if (V.State == EDrive::Driving)
			{
				V.PathCount = int8(FMath::Max<int32>(V.On, V.GrantedTo) + 1);
			}
		}
	}

	void FSim::ChooseGoal(FVehicle& V, bool bAtStart)
	{
		const FKind& Kind = KindOf(V);
		const int32 Lane = LaneOf(V);
		const FVector2f Here = Flat(Net.OnLane(Lane, V.S).P);
		const float Least = bAtStart ? 25 : 5;
		V.Goal = INDEX_NONE;
		if (V.Wish != INDEX_NONE)
		{
			if (!Table(V.Wish, Kind.Roads))
			{
				return;
			}
			V.Goal = TimeToGoal(Lane, V.S, V.Wish, Kind.Roads) > Least ? V.Wish : INDEX_NONE;
			V.Wish = INDEX_NONE;
			if (V.Goal != INDEX_NONE)
			{
				V.PathCount = int8(FMath::Max<int32>(V.On, V.GrantedTo) + 1);
				return;
			}
		}
		// a bus goes from stop to stop, and after some of them out of the area
		if (Kind.bCalls && Net.Stops.Num() > 0 && Random.FRand() < .85f)
		{
			for (int32 Try = 0; Try < 40; ++Try)
			{
				const int32 Stop = Random.RandHelper(Net.Stops.Num());
				const float Distance = (Flat(Net.Stops[Stop].P) - Here).Size();
				if (Stop == V.LastStop || Distance < 200 || Distance > 1300)
				{
					continue;
				}
				const int32 Goal = Net.Goals.Num() + Stop;
				if (!Table(Goal, Kind.Roads))
				{
					V.Wish = Goal;
					return;
				}
				if (TimeToGoal(Lane, V.S, Goal, Kind.Roads) > Least)
				{
					V.Goal = Goal;
					return;
				}
			}
		}
		// a few tries by weight; the way decides whether it can be reached
		float Total = 0;
		const auto Weight = [&](const FGoal& Goal)
		{
			const float Distance = (Flat(Goal.P) - Here).Size();
			// most trips go to a place in the neighbourhood or out of the area, few to a dead end far away
			return Goal.Weight * (Goal.Kind == EGoal::Edge ? 1 : Distance < 4000 ? 1.f : .1f) * (Distance < 250 ? .05f : 1.f)
				* (Goal.Kind == EGoal::CarPark && (Kind.Roads != ERoads::Car || Kind.Length > 5) ? 0 : 1);
		};
		for (int32 i = 0; i < Net.Goals.Num(); ++i)
		{
			Total += Weight(Goals[i]);
		}
		for (int32 Try = 0; Try < 6 && V.Goal == INDEX_NONE; ++Try)
		{
			float Pick = Random.FRand() * Total;
			for (int32 i = 0; i < Net.Goals.Num(); ++i)
			{
				Pick -= Weight(Goals[i]);
				if (Pick <= 0)
				{
					if (!Table(i, Kind.Roads))
					{
						V.Wish = i;
						return;
					}
					if (TimeToGoal(Lane, V.S, i, Kind.Roads) > Least)
					{
						V.Goal = i;
					}
					break;
				}
			}
		}
	}

	void FSim::SetGoal(int32 Index, int32 Goal)
	{
		FVehicle& V = Vehicles[Index];
		V.Goal = Goal;
		if (V.State == EDrive::Driving)
		{
			V.PathCount = FMath::Max<int8>(V.On, V.GrantedTo) + 1;
		}
	}

	bool FSim::IsAtGoal(int32 Index) const
	{
		const FVehicle& V = Vehicles[Index];
		return V.State == EDrive::Driving && V.Goal != INDEX_NONE && LaneOf(V) == Goals[V.Goal].Lane && V.S >= Goals[V.Goal].At - 1.5f;
	}

	void FSim::ExtendPath(FVehicle& V)
	{
		// forget lanes that the tail has left
		float Behind = KindOf(V).Length + 1 - V.S;
		int32 First = V.On;
		while (First > 0 && Behind > 0)
		{
			--First;
			Behind -= Net.Lanes[V.Path[First]].Length;
		}
		if (First > 0)
		{
			for (int32 i = First; i < V.PathCount; ++i)
			{
				V.Path[i - First] = V.Path[i];
			}
			V.PathCount -= First;
			V.On -= First;
			V.GrantedTo -= First;
		}

		float Sight = -V.S;
		for (int32 i = V.On; i < V.PathCount; ++i)
		{
			Sight += Net.Lanes[V.Path[i]].Length;
		}
		const FTable* Way = nullptr;
		while (Sight < PathSight && V.PathCount < FVehicle::PathMax)
		{
			const int32 LastLane = V.Path[V.PathCount - 1];
			const FLane& Lane = Net.Lanes[LastLane];
			if (Lane.NextCount == 0 || (V.Goal != INDEX_NONE && LastLane == Goals[V.Goal].Lane && V.S <= Goals[V.Goal].At + 1))
			{
				break;
			}
			int32 Choice = NoWay;
			if (V.Goal != INDEX_NONE)
			{
				Way = Way ? Way : Table(V.Goal, KindOf(V).Roads);
				Choice = Way ? Way->Choice[LastLane] : NoWay;
			}
			if (Choice == ToLeft || Choice == ToRight)
			{
				// change lanes first, but do not wait for that at the very end
				if (V.PathCount - 1 != V.On || Lane.Length - V.S > 25)
				{
					break;
				}
				Choice = NoWay;
			}
			if (Choice == NoWay)
			{
				// anywhere, as long as it goes on
				Choice = Lane.NextCount == 1 ? 0 : int32((V.Id * 7 + LastLane) % uint32(Lane.NextCount));
				for (int32 i = 0; i < Lane.NextCount && !MayUse(Net.Next[Lane.FirstNext + Choice], KindOf(V).Roads); ++i)
				{
					Choice = (Choice + 1) % Lane.NextCount;
				}
			}
			const int32 NextLane = Net.Next[Lane.FirstNext + Choice];
			V.Path[V.PathCount++] = NextLane;
			Sight += Net.Lanes[NextLane].Length;
		}
	}

	void FSim::CutPath(FVehicle& V, int32 Index, int32 Keep)
	{
		for (int32 i = Keep; i <= V.GrantedTo && i < V.PathCount; ++i)
		{
			const FLane& Lane = Net.Lanes[V.Path[i]];
			if (Lane.bPath)
			{
				TArray<FGrant>& List = Grants[Lane.Start];
				for (int32 k = List.Num() - 1; k >= 0; --k)
				{
					if (List[k].Vehicle == Index && List[k].Path == V.Path[i])
					{
						List.RemoveAt(k);
					}
				}
			}
		}
		V.PathCount = FMath::Min<int8>(V.PathCount, Keep);
		V.GrantedTo = FMath::Min<int8>(V.GrantedTo, Keep - 1);
	}

	// ---- adding and removing ------------------------------------------------------------------------

	int32 FSim::AddVehicle(int32 Kind, int32 Lane, float S, int32 Goal, bool bForce)
	{
		const FKind& K = Set.Kinds[Kind];
		if (!bForce)
		{
			const FSpotOnLine Spot = Net.OnLane(Lane, S);
			const FVector2f P = Flat(Spot.P);
			for (const FVehicle& O : Vehicles)
			{
				if (O.State != EDrive::Free && !O.bGhost && (Flat(O.Pose.P) - P).SizeSquared() < 400 && FMath::Abs(O.Pose.P.Z - Spot.P.Z) < 5)
				{
					return INDEX_NONE;
				}
			}
			for (const FObstacle& O : Obstacles)
			{
				if ((Flat(O.P) - P).SizeSquared() < 900)
				{
					return INDEX_NONE;
				}
			}
		}
		const int32 Index = FreeVehicles.Num() > 0 ? FreeVehicles.Pop(EAllowShrinking::No) : Vehicles.AddDefaulted();
		FVehicle& V = Vehicles[Index];
		V = FVehicle();
		V.State = EDrive::Driving;
		V.Id = NextId++;
		V.Kind = uint8(Kind);
		V.Look = uint8(Random.RandHelper(256));
		V.Path[0] = Lane;
		V.PathCount = 1;
		V.S = S;
		V.Goal = Goal;
		V.Haste = Random.FRandRange(.86f, 1.1f);
		V.Headway = Random.FRandRange(1.1f, 1.9f);
		const FLanePoint& Point = Net.PointBefore(Lane, S);
		V.Speed = .8f * FMath::Min(FMath::Min(Point.Limit / 3.6f, Point.Bend * .25f), K.TopSpeed);
		SetPose(V, true);
		return Index;
	}

	void FSim::RemoveVehicle(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		if (V.State == EDrive::Free)
		{
			return;
		}
		Release(V, Index, true);
		if (V.Place != INDEX_NONE && PlaceUser[V.Place] == Index)
		{
			PlaceUser[V.Place] = INDEX_NONE;
		}
		for (int32& User : LotUser)
		{
			User = User == Index ? INDEX_NONE : User;
		}
		V.State = EDrive::Free;
		V.Moves.Reset();
		FreeVehicles.Add(Index);
	}

	int32 FSim::AddWalker(int32 Way, float S, int32 Dir)
	{
		const int32 Index = FreeWalkers.Num() > 0 ? FreeWalkers.Pop(EAllowShrinking::No) : Walkers.AddDefaulted();
		FWalker& W = Walkers[Index];
		W = FWalker();
		W.State = EWalk::Walking;
		W.Id = NextId++;
		W.Look = uint8(Random.RandHelper(256));
		W.Way = Way;
		W.S = S;
		W.Dir = int8(Dir);
		W.Pace = Random.FRandRange(1.05f, 1.6f);
		const float Half = FMath::Max(Net.Ways[Way].Width / 2 - .3f, 0.f);
		W.Side = W.SideGoal = Random.FRandRange(0.f, Half);
		SetPose(W, true);
		return Index;
	}

	void FSim::RemoveWalker(int32 Index)
	{
		FWalker& W = Walkers[Index];
		if (W.State != EWalk::Free)
		{
			if (W.Partner != INDEX_NONE)
			{
				Walkers[W.Partner].Partner = INDEX_NONE;
			}
			W.State = EWalk::Free;
			W.Route.Empty();
			FreeWalkers.Add(Index);
		}
	}

	// ---- what is where -------------------------------------------------------------------------------

	FBox2f FSim::BoxOf(const FVehicle& V) const
	{
		const FVector2f Half(KindOf(V).Length / 2, KindOf(V).Width / 2);
		return FBox2f(FVector2f(-Half.X, -Half.Y), Half);
	}

	bool FSim::IsSeen(const FVector3f& P) const
	{
		const FVector3f D = P - Eye;
		const float Distance = D.Size();
		if (EyeDir.SizeSquared() < .1f)
		{
			return false;
		}
		return Distance < 90 || (Distance < 750 && Dot(Flat(D), EyeDir) > .5f * Flat(D).Size());
	}

	void FSim::AddBody(const FBody& Body)
	{
		const int32 Cell = CellOf(FMath::FloorToInt32(Body.P.X / CellSize), FMath::FloorToInt32(Body.P.Y / CellSize));
		const int32 Index = Bodies.Add(Body);
		Bodies[Index].Next = Cells[Cell];
		Cells[Cell] = Index;
	}

	void FSim::Sort()
	{
		for (const int32 i : UsedLanes) { LaneHead[i] = INDEX_NONE; }
		for (const int32 i : UsedPaths) { PathHead[i] = INDEX_NONE; }
		for (const int32 i : UsedCrosses) { CrossHead[i] = INDEX_NONE; }
		for (const int32 i : UsedWays) { WayHead[i] = INDEX_NONE; }
		UsedLanes.Reset();
		UsedPaths.Reset();
		UsedCrosses.Reset();
		UsedWays.Reset();
		Entries.Reset();
		Arrivals.Reset();
		CrossArrivals.Reset();
		Bodies.Reset();
		for (int32& Cell : Cells)
		{
			Cell = INDEX_NONE;
		}

		const auto Push = [](TArray<int32>& Heads, TArray<int32>& Used, int32 Key, int32 Item)
		{
			const int32 Old = Heads[Key];
			if (Old == INDEX_NONE)
			{
				Used.Add(Key);
			}
			Heads[Key] = Item;
			return Old;
		};

		for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
		{
			FVehicle& V = Vehicles[Index];
			if (V.State == EDrive::Free || V.bGhost)
			{
				continue;
			}
			const FKind& Kind = KindOf(V);
			const FVector2f Dir(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw));
			if (V.State != EDrive::Away)		// the body of those is given as an obstacle
			{
				AddBody(FBody{ Flat(V.Pose.P), Dir, Dir * V.Speed, Kind.Length / 2, Kind.Width / 2, V.Pose.P.Z, Index, INDEX_NONE, INDEX_NONE, INDEX_NONE });
			}
			if (V.State != EDrive::Driving)
			{
				continue;
			}
			ExtendPath(V);
			float Rear = V.S - Kind.Length;
			for (int32 i = V.On; i >= 0; --i)
			{
				const int32 Lane = V.Path[i];
				const float Front = i == V.On ? V.S : Net.Lanes[Lane].Length;
				const int32 Entry = Entries.Add(FEntry{ Index, FMath::Max(Rear, 0.f), Front, INDEX_NONE });
				Entries[Entry].Next = Push(LaneHead, UsedLanes, Lane, Entry);
				if (Rear >= 0 || i == 0)
				{
					break;
				}
				Rear += Net.Lanes[V.Path[i - 1]].Length;
			}
			// who comes to which junction path and to which crossing
			// (from the lanes under its tail on)
			float Distance = -V.S;
			for (int32 i = 0; i < V.On; ++i)
			{
				Distance -= Net.Lanes[V.Path[i]].Length;
			}
			for (int32 i = 0; i < V.PathCount && Distance < 130; ++i)
			{
				const int32 Lane = V.Path[i];
				if (i > V.On && Net.Lanes[Lane].bPath)
				{
					const int32 Arrival = Arrivals.Add(FArrival{ Index, Distance, INDEX_NONE });
					Arrivals[Arrival].Next = Push(PathHead, UsedPaths, Lane, Arrival);
				}
				for (int32 k = Net.FirstLaneCross[Lane]; k < Net.FirstLaneCross[Lane + 1]; ++k)
				{
					const FCross& Cross = Net.Crosses[Net.LaneCross[k]];
					const float To = Distance + Cross.LaneAt;
					if (To > -Kind.Length - 1 && To < 110)
					{
						const int32 Arrival = CrossArrivals.Add(FArrival{ Index, To, INDEX_NONE });
						CrossArrivals[Arrival].Next = Push(CrossHead, UsedCrosses, Cross.Way, Arrival);
					}
				}
				Distance += Net.Lanes[Lane].Length;
			}
		}
		WalkerNext.SetNumUninitialized(Walkers.Num());
		for (int32 Index = 0; Index < Walkers.Num(); ++Index)
		{
			const FWalker& W = Walkers[Index];
			if (W.State == EWalk::Free || W.bGhost)
			{
				continue;
			}
			WalkerNext[Index] = Push(WayHead, UsedWays, W.Way, Index);
			const FVector2f Dir(FMath::Cos(W.Pose.Yaw), FMath::Sin(W.Pose.Yaw));
			const float Long = W.State == EWalk::Down ? .9f : .25f;
			AddBody(FBody{ Flat(W.Pose.P), Dir, Dir * W.Speed, Long, .28f, W.Pose.P.Z, INDEX_NONE, Index, INDEX_NONE, INDEX_NONE });
		}
		for (int32 Index = 0; Index < Obstacles.Num(); ++Index)
		{
			const FObstacle& O = Obstacles[Index];
			const FVector2f Dir(FMath::Cos(O.Yaw), FMath::Sin(O.Yaw));
			AddBody(FBody{ Flat(O.P), Dir, O.Velocity, O.HalfLength, O.HalfWidth, O.P.Z, INDEX_NONE, INDEX_NONE, Index, INDEX_NONE });
		}
	}

	// ---- driving -------------------------------------------------------------------------------------

	FSpotOnLine FSim::Ahead(const FVehicle& V, float Distance) const
	{
		int32 i = V.On;
		float S = V.S + Distance;
		while (S < 0 && i > 0)
		{
			--i;
			S += Net.Lanes[V.Path[i]].Length;
		}
		while (i + 1 < V.PathCount && S > Net.Lanes[V.Path[i]].Length)
		{
			S -= Net.Lanes[V.Path[i]].Length;
			++i;
		}
		FSpotOnLine Spot = Net.OnLane(V.Path[i], S);
		const float Over = S < 0 ? S : FMath::Max(0.f, S - Net.Lanes[V.Path[i]].Length);
		if (Over != 0)
		{
			Spot.P += FVector3f(Spot.Dir.X * Over, Spot.Dir.Y * Over, Spot.Slope * Over);
		}
		return Spot;
	}

	void FSim::SetPose(FVehicle& V, bool bFirst)
	{
		const FKind& Kind = KindOf(V);
		const float FrontAxle = Kind.Length - Kind.RearAxle - Kind.Wheelbase;
		const FSpotOnLine A = Ahead(V, -FrontAxle);
		const FSpotOnLine B = Ahead(V, -FrontAxle - Kind.Wheelbase);
		const FVector2f RA = RightOf(A.Dir) * V.Side, RB = RightOf(B.Dir) * V.SideRear;
		const FVector3f Front = A.P + FVector3f(RA.X, RA.Y, 0), Rear = B.P + FVector3f(RB.X, RB.Y, 0);
		const FVector3f D = Front - Rear;
		const float Flat_ = FMath::Max(Flat(D).Size(), .01f);
		V.Pose.Yaw = FMath::Atan2(D.Y, D.X);
		V.Pose.Pitch = FMath::Atan2(D.Z, Flat_);
		// the middle of the vehicle lies this far before the rear axle
		const float Share = (Kind.Length / 2 - Kind.RearAxle) / Kind.Wheelbase;
		V.Pose.P = Rear + D * Share;
		if (bFirst)
		{
			V.Last = V.Pose;
		}
	}

	float FSim::Follow(float Speed, float Free, float Gap, float Lead, float Pull, float Brake, float Headway, float Least)
	{
		// the intelligent driver model of Treiber, Hennecke and Helbing
		const float Want = Least + FMath::Max(0.f, Speed * Headway + Speed * (Speed - Lead) / (2 * FMath::Sqrt(Pull * Brake)));
		const float Near = Want / FMath::Max(Gap, .1f);
		const float Share = Speed / FMath::Max(Free, .1f);
		return Pull * (1 - Share * Share * Share * Share - Near * Near);
	}

	float FSim::FreeSpeed(const FVehicle& V, float Look) const
	{
		const FKind& Kind = KindOf(V);
		const float Haste = V.bPanic ? 1.6f : V.bBlueLight ? 1.5f : V.Haste;
		const float Bends = FMath::Sqrt(Kind.Bends) * (V.bPanic || V.bBlueLight ? 1.25f : FMath::Min(V.Haste, 1.05f)) * (1 - .15f * Now.Wet);
		const auto At = [&](int32 Lane, float S)
		{
			const FLanePoint& Point = Net.PointBefore(Lane, S);
			const FLane& L = Net.Lanes[Lane];
			// between the points the speed for bends rises and falls evenly
			const int32 i = int32(&Point - Net.Points.GetData());
			float Bend = Point.Bend * .25f;
			if (i + 1 < L.First + L.Count)
			{
				const float Length = FMath::Max(Net.PointAt[i + 1] - Net.PointAt[i], .01f);
				Bend += (Net.Points[i + 1].Bend * .25f - Bend) * FMath::Clamp((S - Net.PointAt[i]) / Length, 0.f, 1.f);
			}
			return FMath::Min(Point.Limit / 3.6f * Haste, Bend * Bends);
		};
		float Free = FMath::Min(Kind.TopSpeed, At(LaneOf(V), V.S));
		float Distance = Net.Lanes[LaneOf(V)].Length - V.S;
		// a lower speed limit further on in this lane
		const float Soon = V.S + V.Speed * 2.5f;
		if (Soon < Net.Lanes[LaneOf(V)].Length)
		{
			Free = FMath::Min(Free, At(LaneOf(V), Soon) + 1.5f);
		}
		for (int32 i = V.On + 1; i < V.PathCount && Distance < Look; ++i)
		{
			const float There = At(V.Path[i], 0);
			Free = FMath::Min(Free, FMath::Sqrt(There * There + 2 * 1.6f * Distance));
			Distance += Net.Lanes[V.Path[i]].Length;
		}
		return FMath::Max(Free, 1.f);
	}

	float FSim::LookAhead(const FVehicle& V, int32 Index, float Look, float Side, float Margin, int32& Body, float& Lead)
	{
		constexpr float Every = 1.3f;
		constexpr int32 Most = 40;
		FVector2f P[Most], D[Most];
		float Z[Most];
		const int32 Count = FMath::Clamp(int32(Look / Every) + 1, 2, Most);
		const float Start = .3f;
		for (int32 i = 0; i < Count; ++i)
		{
			const float Distance = Start + i * Every;
			const FSpotOnLine Spot = Ahead(V, Distance);
			// it takes some metres to get to the other side offset
			const float Off = V.Side + FMath::Clamp(Side - V.Side, -.2f - Distance * .16f, .2f + Distance * .16f);
			P[i] = Flat(Spot.P) + RightOf(Spot.Dir) * Off;
			D[i] = Spot.Dir;
			Z[i] = Spot.P.Z;
		}
		// the corners of a lorry or bus swing out in a bend
		const float Long = FMath::Clamp((KindOf(V).Wheelbase - 2.5f) * .3f, 0.f, .6f);
		float Swing[Most];
		for (int32 i = 0; i < Count; ++i)
		{
			Swing[i] = Long > 0 ? Long * FMath::Clamp((1 - Dot(D[FMath::Max(i - 1, 0)], D[FMath::Min(i + 1, Count - 1)])) * 20, 0.f, 1.f) : 0.f;
		}
		const float Half = KindOf(V).Width / 2;
		const FVector2f Middle = (P[0] + P[Count - 1]) * .5f;
		const float Reach = (P[0] - Middle).Size() + 9;
		float Best = Look + 1;
		Body = INDEX_NONE;
		const int32 XA = FMath::FloorToInt32((Middle.X - Reach) / CellSize), XB = FMath::FloorToInt32((Middle.X + Reach) / CellSize);
		const int32 YA = FMath::FloorToInt32((Middle.Y - Reach) / CellSize), YB = FMath::FloorToInt32((Middle.Y + Reach) / CellSize);
		for (int32 Y = YA; Y <= YB; ++Y)
		{
			for (int32 X = XA; X <= XB; ++X)
			{
				for (int32 b = Cells[CellOf(X, Y)]; b != INDEX_NONE; b = Bodies[b].Next)
				{
					const FBody& O = Bodies[b];
					if (O.Vehicle == Index || FMath::FloorToInt32(O.P.X / CellSize) != X || FMath::FloorToInt32(O.P.Y / CellSize) != Y)
					{
						continue;
					}
					const float Wide = Half + Margin + (O.Walker != INDEX_NONE ? .25f : 0.f);
					// also somebody who comes out of a car park
					const bool bTurns = O.Vehicle != INDEX_NONE && Vehicles[O.Vehicle].State == EDrive::Moving;
					const bool bMoves = (O.Vehicle == INDEX_NONE || bTurns) && O.Velocity.SizeSquared() > .04f;
					const FVector2f OR = RightOf(O.Dir);
					const float Far = O.HalfLength + O.HalfWidth + Wide + Long + (bMoves ? O.Velocity.Size() * 1.4f : 0.f);
					for (int32 i = 0; i < Count && i * Every < Best; ++i)
					{
						const FVector2f To = P[i] - O.P;
						if (To.SizeSquared() > Far * Far || FMath::Abs(Z[i] - O.Z) > 3)
						{
							continue;
						}
						bool bHit = false;
						// where it is, and for persons and the player's vehicle also where it will be
						for (int32 k = 0; k < (bMoves ? 3 : 1) && !bHit; ++k)
						{
							const FVector2f Q = To - O.Velocity * (k * (bTurns ? .7f : .4f));
							// a box with round corners
							const float U = FMath::Max(FMath::Abs(Dot(Q, O.Dir)) - O.HalfLength, 0.f);
							const float W = FMath::Max(FMath::Abs(Dot(Q, OR)) - O.HalfWidth, 0.f);
							bHit = U * U + W * W < (Wide + Swing[i]) * (Wide + Swing[i]);
						}
						// beside or behind the front corner: that is past
						if (bHit && Dot(O.P - P[0], D[0]) > -O.HalfLength - .5f)
						{
							// from here on a disc of our width touches it, so the bumper is that much closer
							Best = FMath::Max(0.f, i * Every + Start - FMath::Min(Wide, i * Every));
							Body = b;
							Lead = Dot(O.Velocity, D[i]);
							break;
						}
					}
				}
			}
		}
		return Body == INDEX_NONE ? 1e9f : Best;
	}

	float FSim::LookBack(const FVehicle& V, int32 Index, float Look)
	{
		const FKind& Kind = KindOf(V);
		const FVector2f Dir(-FMath::Cos(V.Pose.Yaw), -FMath::Sin(V.Pose.Yaw));
		const FVector2f Rear = Flat(V.Pose.P) + Dir * (Kind.Length / 2);
		float Best = 1e9f;
		for (const FBody& O : Bodies)
		{
			if (O.Vehicle == Index || (O.P - Rear).SizeSquared() > (Look + 14) * (Look + 14) || FMath::Abs(O.Z - V.Pose.P.Z) > 3)
			{
				continue;
			}
			for (float At = .5f; At < Look && At < Best; At += .7f)
			{
				const FVector2f To = Rear + Dir * At - O.P;
				if (FMath::Abs(Dot(To, O.Dir)) < O.HalfLength + Kind.Width / 2 && FMath::Abs(Dot(To, RightOf(O.Dir))) < O.HalfWidth + Kind.Width / 2)
				{
					Best = FMath::Max(0.f, At - Kind.Width / 2);
				}
			}
		}
		return Best;
	}

	bool FSim::IsGreen(const FLane& Path) const
	{
		// two phases: arms that face each other drive together
		const FSpotOnLine Spot = Net.OnLane(Path.From, Net.Lanes[Path.From].Length);
		const bool bEast = FMath::Abs(Spot.Dir.X) > FMath::Abs(Spot.Dir.Y);
		constexpr float Phase = 27;
		const float At = FMath::Fmod(float(Time) + Path.Start * 11.f, 2 * Phase);
		return bEast ? At < Phase - 5 : At > Phase && At < 2 * Phase - 5;
	}

	bool FSim::MayEnter(FVehicle& V, int32 Index, int32 PathIndex, float Distance, EHold& Why)
	{
		const int32 PathLane = V.Path[PathIndex];
		const FLane& Path = Net.Lanes[PathLane];
		const FKind& Kind = KindOf(V);
		const bool bFirst = V.bBlueLight || V.bPanic || V.Pushed > 0;
		Why = EHold::Junction;
		if (Path.Arm == EArm::Signal && !bFirst && !IsGreen(Path))
		{
			Why = EHold::Signal;
			return false;
		}
		if (Path.Arm == EArm::Stop && !V.bStopped && !bFirst)
		{
			V.bStopped = V.Speed < .3f && Distance < 3 + Net.StopBack[V.Path[PathIndex - 1]];
			return false;
		}

		// room behind the junction, so that it stays free
		// (also for those who are on their way there already)
		float Room = Path.Length, Others = 0;
		if (PathIndex + 1 < V.PathCount)
		{
			const int32 Exit = V.Path[PathIndex + 1];
			for (const FGrant& Grant : Grants[Path.Start])
			{
				const FVehicle& O = Vehicles[Grant.Vehicle];
				if (Grant.Vehicle != Index && Net.Next[Net.Lanes[Grant.Path].FirstNext] == Exit && LaneOf(O) != Exit)
				{
					Others += KindOf(O).Length + 2.5f;
				}
			}
		}
		// a short piece before the next junction fills up: only as many as fit into it
		const bool bPushes = bFirst && V.Stuck > 6;		// rather stands in the junction than behind it
		if (PathIndex + 2 < V.PathCount && !bFirst)
		{
			const int32 Exit = V.Path[PathIndex + 1];
			const FLane& Piece = Net.Lanes[Exit];
			const FLane& After = Net.Lanes[V.Path[PathIndex + 2]];
			if (Piece.Length < 45 && After.bPath && After.Arm != EArm::Free)
			{
				float Used = Others;
				for (int32 e = LaneHead[Exit]; e != INDEX_NONE; e = Entries[e].Next)
				{
					Used += Entries[e].Vehicle == Index ? 0 : KindOf(Vehicles[Entries[e].Vehicle]).Length + 2.5f;
				}
				if (Used > 0 && Used + Kind.Length + 1 > Piece.Length)
				{
					return false;
				}
			}
		}
		for (int32 i = PathIndex + 1; !bPushes && i < V.PathCount && Room < Path.Length + Kind.Length + Others + 3; ++i)
		{
			const int32 Lane = V.Path[i];
			float Nearest = 1e9f;
			float Speed = 0;
			for (int32 e = LaneHead[Lane]; e != INDEX_NONE; e = Entries[e].Next)
			{
				if (Entries[e].Vehicle != Index && Entries[e].Rear < Nearest)
				{
					Nearest = Entries[e].Rear;
					Speed = Vehicles[Entries[e].Vehicle].Speed;
				}
			}
			// where the one in front would come to a stand if it had to brake now
			if (Nearest < 1e8f && Room + Nearest + Speed * Speed / 7 < Path.Length + Kind.Length + Others + 2.5f)
			{
				return false;
			}
			Room += Net.Lanes[Lane].Length;
		}

		// a small roundabout made of short pieces: only drive in if the way out of it is free, otherwise all of them stand in it for ever
		if (Path.Arm != EArm::Free && !bFirst && V.Stuck < 60 && PathIndex + 2 < V.PathCount && Net.Lanes[V.Path[PathIndex + 1]].Length < 15 && Net.Lanes[V.Path[PathIndex + 2]].Arm == EArm::Free)
		{
			for (int32 i = PathIndex + 1; i < V.PathCount; ++i)
			{
				const FLane& Piece = Net.Lanes[V.Path[i]];
				const bool bOut = !Piece.bPath && Piece.Length >= 15;
				for (int32 e = LaneHead[V.Path[i]]; e != INDEX_NONE; e = Entries[e].Next)
				{
					if (Entries[e].Vehicle != Index && Vehicles[Entries[e].Vehicle].Speed < 1.5f && (!bOut || Entries[e].Rear < Kind.Length + 2.5f))
					{
						return false;
					}
				}
				if (bOut)
				{
					break;
				}
			}
		}

		// do not start into a narrow road while somebody is coming out of it
		if (PathIndex + 1 < V.PathCount && !bFirst && V.Wait < 20)
		{
			const int32 Exit = V.Path[PathIndex + 1];
			const int32 Against = Net.Lanes[Exit].Opposite;
			if (Against != INDEX_NONE && Net.MinWidth[Exit] < Kind.Width * 2 + 1.2f)
			{
				for (int32 e = LaneHead[Against]; e != INDEX_NONE; e = Entries[e].Next)
				{
					const FVehicle& O = Vehicles[Entries[e].Vehicle];
					if (O.State == EDrive::Driving && O.Wait < 20 && Net.Lanes[Against].Length - Entries[e].Front < 25)
					{
						Why = EHold::Narrow;
						return false;
					}
				}
			}
		}

		// the player and other strangers keep to no rule: let them pass if they come this way
		if (!bFirst && V.Wait < 12)
		{
			const FVector2f A = Flat(Net.OnLane(PathLane, Path.Length * .3f).P), B = Flat(Net.OnLane(PathLane, Path.Length * .75f).P);
			for (const FObstacle& O : Obstacles)
			{
				if (O.Kind != FObstacle::EKind::Vehicle || O.Velocity.SizeSquared() < 4 || (Flat(O.P) - A).SizeSquared() > 80 * 80)
				{
					continue;
				}
				for (float T = 0; T < 3.6f; T += .4f)
				{
					const FVector2f Then = Flat(O.P) + O.Velocity * T;
					if ((Then - A).SizeSquared() < 12 || (Then - B).SizeSquared() < 12)
					{
						return false;
					}
				}
			}
		}

		// seconds until the tail has left a point of the path
		const float Pull = Kind.Pull * .8f;
		const float Top = FMath::Max(3.f, FMath::Min(Net.Points[Path.First].Bend * .25f, 12.f));
		const auto Seconds = [&](float Way)
		{
			const float ToTop = FMath::Max(0.f, (Top * Top - V.Speed * V.Speed) / (2 * Pull));
			return Way < ToTop ? (FMath::Sqrt(V.Speed * V.Speed + 2 * Pull * Way) - V.Speed) / Pull
				: FMath::Max(0.f, Top - V.Speed) / Pull + (Way - ToTop) / FMath::Max(Top, V.Speed);
		};
		const float Back = Net.StopBack[V.Path[PathIndex - 1]];
		const TArray<FGrant>& Inside = Grants[Path.Start];
		for (int32 c = Path.FirstConflict; c < Path.FirstConflict + Path.ConflictCount; ++c)
		{
			const FConflict& Conflict = Net.Conflicts[c];
			// on the same way for a while: whoever is in front there is followed as usual
			const bool bMerge = Conflict.IsSameWay();
			for (const FGrant& Grant : Inside)
			{
				if (Grant.Path != Conflict.Path || Grant.Vehicle == Index)
				{
					continue;
				}
				const FVehicle& O = Vehicles[Grant.Vehicle];
				// how far its tail has come on its path
				float Rear = O.S - KindOf(O).Length;
				int32 i = O.On;
				while (i > 0 && O.Path[i] != Grant.Path)
				{
					--i;
					Rear += Net.Lanes[O.Path[i]].Length;
				}
				if (O.Path[i] != Grant.Path || Rear < (bMerge ? Conflict.OtherFrom + 2 : Conflict.OtherTo + .3f))
				{
					return false;
				}
			}
			if (!bFirst)
			{
				// nobody drives in front of a blue light
				for (int32 a = PathHead[Conflict.Path]; a != INDEX_NONE; a = Arrivals[a].Next)
				{
					const FVehicle& O = Vehicles[Arrivals[a].Vehicle];
					if ((O.bBlueLight || O.Pushed > 0) && O.Stuck < 40 && Arrivals[a].Distance < 60)
					{
						return false;
					}
				}
			}
			if (bFirst || Conflict.Wait() != 1)
			{
				continue;
			}
			const float Clear = Seconds(Distance + (bMerge ? Conflict.From : Conflict.To) + Kind.Length);
			const float Reach = Seconds(Distance + Conflict.From);
			for (int32 a = PathHead[Conflict.Path]; a != INDEX_NONE; a = Arrivals[a].Next)
			{
				const FVehicle& O = Vehicles[Arrivals[a].Vehicle];
				if (Arrivals[a].Vehicle == Index)
				{
					continue;
				}
				// already where both lanes lie on each other: there is no room beside it, even if it stands
				if (Back > 0 && Arrivals[a].Distance < Back + 3)
				{
					return false;
				}
				const float Way = Arrivals[a].Distance + Conflict.OtherFrom;
				// somebody who stands and has waited less, or cannot go himself, does not count for ever
				const bool bStands = O.Speed < .5f && O.Wait > 1.5f;
				if (bStands)
				{
					// at a standstill they take turns: whoever waits at the line for longest goes first
					if (Arrivals[a].Distance < 5 && O.Hold != EHold::Signal && O.Wait > V.Wait && V.Wait < 25)
					{
						return false;
					}
					continue;
				}
				const float Their = Way / FMath::Max(O.Speed, bStands ? .5f : 3.f);
				const float Spare = V.Wait > 20 ? .3f : V.Wait > 8 ? .8f : 1.4f;		// patience ends
				if (Their < Clear + Spare && Their + 1.5f > Reach - 1)
				{
					return false;
				}
			}
		}
		return true;
	}

	void FSim::Release(FVehicle& V, int32 Index, bool bAll)
	{
		// paths that the tail has left
		for (int32 i = 0; i < V.PathCount; ++i)
		{
			const FLane& Lane = Net.Lanes[V.Path[i]];
			if (!Lane.bPath || i > V.GrantedTo)
			{
				continue;
			}
			if (!bAll)
			{
				if (i >= V.On)
				{
					break;
				}
				float Rear = V.S - KindOf(V).Length;
				for (int32 k = V.On - 1; k > i; --k)
				{
					Rear += Net.Lanes[V.Path[k]].Length;
				}
				if (Rear < 0)
				{
					break;
				}
			}
			TArray<FGrant>& List = Grants[Lane.Start];
			for (int32 k = List.Num() - 1; k >= 0; --k)
			{
				if (List[k].Vehicle == Index && List[k].Path == V.Path[i])
				{
					List.RemoveAt(k);
				}
			}
		}
	}

	float FSim::NeededWidth(const FVehicle& V, float Radius) const
	{
		const FKind& Kind = KindOf(V);
		// in a bend the rear wheels cut the corner
		return Kind.Width + FMath::Min(Kind.Wheelbase * Kind.Wheelbase / (2 * FMath::Max(Radius, 5.f)), 2.f);
	}

	void FSim::MeetOncoming(FVehicle& V, int32 Index, float& Top, float& Stop, EHold& Why)
	{
		const FKind& Kind = KindOf(V);
		float Base = -V.S;
		for (int32 i = V.On; i < V.PathCount && Base < 70; ++i)
		{
			const int32 Lane = V.Path[i];
			const FLane& L = Net.Lanes[Lane];
			// wide and gently bent roads need no thought
			if (L.bPath || L.Opposite == INDEX_NONE || (Net.MinWidth[Lane] > 6.2f && (Net.MinRadius[Lane] > 25 || Kind.Length < 6)))
			{
				Base += L.Length;
				continue;
			}
			const float OtherLength = FMath::Max(Net.Lanes[L.Opposite].Length, .1f);
			for (int32 e = LaneHead[L.Opposite]; e != INDEX_NONE; e = Entries[e].Next)
			{
				const FVehicle& O = Vehicles[Entries[e].Vehicle];
				const float Theirs = L.Length * (1 - Entries[e].Front / OtherLength);
				const float TheirRear = L.Length * (1 - Entries[e].Rear / OtherLength);
				const float Distance = Base + Theirs;
				if (Base + TheirRear < -Kind.Length || Distance > 90)
				{
					continue;
				}
				// the narrowest place between the two, and the part where they cannot pass each other
				const float From = FMath::Max(i == V.On ? V.S - Kind.Length : 0.f, 0.f);
				const float To = FMath::Min(FMath::Max(Theirs, From) + .1f, L.Length);
				float Least = 100, Tight = -1, TightEnd = -1;
				for (float S = From; S <= To; S += 3)
				{
					const FLanePoint& Point = Net.PointBefore(Lane, S);
					const float Radius = Point.Radius == 255 ? 1000.f : Point.Radius * .5f;
					const float Shoulder = Point.Flags & (HasPavement | OnBridge) ? 0 : .5f;
					const float Room = Point.Width * .1f + Shoulder - NeededWidth(V, Radius) - NeededWidth(O, Radius);
					Least = FMath::Min(Least, Room);
					if (Room < .3f)
					{
						Tight = Tight < 0 ? S : Tight;
						TightEnd = S;
					}
				}
				if (Distance < 45 && Least < 1.4f)
				{
					const FLanePoint& Point = Net.PointBefore(Lane, From);
					V.SideGoal = FMath::Max(V.SideGoal, FMath::Clamp(Point.Width * .025f - Kind.Width / 2 - (Point.Flags & HasPavement ? .15f : -.15f), 0.f, .8f));
					if (Distance < 28)
					{
						Top = FMath::Min(Top, Least < .6f ? 3.f : Least < 1 ? 6.f : 10.f);
					}
				}
				if (Tight < 0 || O.Reverse > 0)
				{
					continue;
				}
				// who goes first: whoever is in it, then whoever drives uphill, then whoever is closer
				const float Mine = (i == V.On ? 0 : Base) + Tight - (i == V.On ? V.S : 0);
				const float Other = Theirs - TightEnd;
				const bool bIn = Mine < .5f, bTheyIn = Other < .5f;
				bool bWait;
				if (bIn != bTheyIn)
				{
					bWait = bTheyIn;
				}
				else if (bIn)
				{
					// both are in it: the one with the shorter way out goes back
					const float Out = V.S - Tight, TheirOut = TightEnd - Theirs;
					if (V.Speed < .3f && V.Reverse <= 0 && V.Stuck > 3 && (Out < TheirOut || (Out == TheirOut && V.Id > O.Id)) && LookBack(V, Index, 5) > 3)
					{
						V.Reverse = FMath::Min(FMath::Max(Out, 0.f) + Kind.Length + 4, 40.f);
						++Counts.WentBack;
					}
					bWait = V.Speed < 2 && Out < TheirOut;
				}
				else
				{
					const float Slope = Net.OnLane(Lane, Tight).Slope;
					bWait = FMath::Abs(Slope) > .05f && FMath::Abs(Mine - Other) < 40 ? Slope < 0 : Mine != Other ? Mine > Other : V.Id > O.Id;
				}
				if (bWait && !bIn)
				{
					if (Mine - 2 < Stop)
					{
						Stop = Mine - 2;
						Why = EHold::Narrow;
					}
				}
			}
			Base += L.Length;
		}
	}

	bool FSim::IsOncomingFree(const FVehicle& V, float Distance, float Seconds) const
	{
		const FLane& Lane = Net.Lanes[LaneOf(V)];
		if (Lane.Opposite == INDEX_NONE)
		{
			return true;
		}
		const float Length = FMath::Max(Net.Lanes[Lane.Opposite].Length, .1f);
		for (int32 e = LaneHead[Lane.Opposite]; e != INDEX_NONE; e = Entries[e].Next)
		{
			const float To = Lane.Length * (1 - Entries[e].Front / Length) - V.S;
			const FVehicle& O = Vehicles[Entries[e].Vehicle];
			if (V.bBlueLight && O.Speed < 3)
			{
				continue;		// stands at its edge and lets us through
			}
			if (To > -KindOf(O).Length - KindOf(V).Length && To < Distance + (O.Speed + 3) * Seconds + 15)
			{
				return false;
			}
		}
		// somebody who is about to turn into the road
		const float Rest = Lane.Length - V.S;
		if (Rest < Distance + 14 * Seconds && !V.bBlueLight)
		{
			for (int32 i = Net.FirstPrev[Lane.Opposite]; i < Net.FirstPrev[Lane.Opposite + 1]; ++i)
			{
				if (LaneHead[Net.Prev[i]] != INDEX_NONE || PathHead[Net.Prev[i]] != INDEX_NONE)
				{
					return false;
				}
			}
		}
		return true;
	}

	void FSim::StartPassing(FVehicle& V, int32 Index, int32 Leader, float Gap, float Free)
	{
		const FVehicle& O = Vehicles[Leader];
		const FKind& Kind = KindOf(V);
		const FLane& Lane = Net.Lanes[LaneOf(V)];
		if (Lane.bPath || V.Passing != INDEX_NONE || O.Passing != INDEX_NONE || LaneOf(O) != LaneOf(V))
		{
			return;
		}
		if (Lane.Opposite == INDEX_NONE)
		{
			if (Lane.Left != INDEX_NONE && Free > O.Speed + 2)
			{
				ChangeLane(V, Index, Lane.Left);
			}
			return;
		}
		// with a run-up; two wheels need less
		const float Fast = FMath::Min(Free * 1.1f, Kind.TopSpeed);
		if (Fast < O.Speed + 3.5f || Gap > 28 || Kind.Roads == ERoads::Bus || Kind.Roads == ERoads::Rescue)
		{
			return;
		}
		// and room in front of it to go back to
		for (int32 e = LaneHead[LaneOf(V)]; e != INDEX_NONE; e = Entries[e].Next)
		{
			// and nobody else who is overtaking already
			const bool bOut = Entries[e].Vehicle != Index && Vehicles[Entries[e].Vehicle].Passing != INDEX_NONE
				&& Entries[e].Front > V.S - 40 && Entries[e].Rear < O.S + 40;
			// nobody overtakes towards the end of a queue
			const bool bQueue = Entries[e].Front > O.S && Entries[e].Rear < O.S + 80 && Vehicles[Entries[e].Vehicle].Speed < 4;
			if (bOut || bQueue || (Entries[e].Vehicle != Leader && Entries[e].Front > O.S && Entries[e].Rear < O.S + Kind.Length + 14))
			{
				return;
			}
		}
		const float Way = Gap + KindOf(O).Length + Kind.Length + 9;
		const float Mean = FMath::Max((FMath::Max(V.Speed, O.Speed) + Fast) / 2 - O.Speed, 2.f);
		// going back into the lane takes the last three seconds
		const float Seconds = Way / Mean + 3.0f;
		const float Distance = Way + O.Speed * Seconds;
		const float Open = Net.PointBefore(LaneOf(V), V.S).Open * 4.f;
		if (Distance > Open || !IsOncomingFree(V, Distance, Seconds))
		{
			return;
		}
		V.Passing = Leader;
		V.Around = 0;
	}

	bool FSim::ChangeLane(FVehicle& V, int32 Index, int32 To)
	{
		const FLane& Old = Net.Lanes[LaneOf(V)];
		const FLane& New = Net.Lanes[To];
		if (Old.bPath || V.GrantedTo > V.On || FMath::Abs(V.Side) > .6f)
		{
			return false;
		}
		const float S = V.S * New.Length / FMath::Max(Old.Length, .1f);
		const float Length = KindOf(V).Length;
		if (S < Length + 2 || New.Length - S < 12)
		{
			return false;
		}
		for (int32 e = LaneHead[To]; e != INDEX_NONE; e = Entries[e].Next)
		{
			const FVehicle& O = Vehicles[Entries[e].Vehicle];
			if (Entries[e].Front >= S - Length)		// ahead or beside
			{
				if (Entries[e].Rear < S + 3 + FMath::Max(0.f, V.Speed - O.Speed) * 2.5f)
				{
					return false;
				}
			}
			else if (Entries[e].Front > S - Length - 4 - O.Speed * .5f - FMath::Max(0.f, O.Speed - V.Speed) * 3)
			{
				return false;
			}
		}
		const FSpotOnLine A = Net.OnLane(LaneOf(V), V.S), B = Net.OnLane(To, S);
		const float Off = Dot(Flat(A.P) - Flat(B.P), RightOf(B.Dir));
		V.Path[0] = To;
		V.On = 0;
		V.PathCount = 1;
		V.GrantedTo = -1;
		V.S = S;
		V.Side += Off;
		V.SideRear += Off;
		V.SideGoal = 0;
		return true;
	}

	void FSim::Drive(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		const FKind& Kind = KindOf(V);
		const float Brake = Kind.Brake;
		const float Look = 14 + V.Speed * 1.5f + V.Speed * V.Speed / (2 * Brake * .8f);
		const float Free = FreeSpeed(V, Look);
		float Top = Free;
		EHold Hold = EHold::Nothing;
		V.bHorn = false;
		V.Watching = INDEX_NONE;
		V.Lights &= LightBlue;

		if (V.bGhost)
		{
			V.Push = FMath::Clamp((Free - V.Speed) * .8f, -3.f, Kind.Pull);
			if (V.Goal != INDEX_NONE && LaneOf(V) == Goals[V.Goal].Lane)
			{
				V.Push = FMath::Min(V.Push, Follow(V.Speed, Free, Goals[V.Goal].At - V.S + .5f, 0, Kind.Pull, Brake, .3f, .4f));
			}
			return;
		}

		const FLane& Lane = Net.Lanes[LaneOf(V)];

		// give the junction back to the others if it cannot be used
		if (V.GrantedTo > V.On && V.Stuck > 4 && Time - V.GrantedAt > 4)
		{
			const int32 Count = V.PathCount;
			CutPath(V, Index, V.On + 1);
			V.PathCount = int8(Count);
		}

		// go back a little
		if (V.Reverse > 0)
		{
			const float Behind = LookBack(V, Index, 4);
			const bool bRoom = Behind > 1.2f && (V.S > .5f || V.On > 0);
			V.Speed = bRoom ? FMath::Max(V.Speed - Step * 1.2f, -1.8f) : 0;
			V.Reverse = bRoom ? V.Reverse + V.Speed * Step : 0;
			V.Push = 0;
			V.SideGoal = FMath::Clamp(Net.WidthAt(LaneOf(V), V.S) * .25f - Kind.Width / 2, 0.f, .6f);
			V.Lights |= LightReverse;
			V.Hold = EHold::Narrow;
			if (V.Reverse <= 0)
			{
				V.Reverse = 0;
				V.Speed = 0;
				V.Stuck = 0;
			}
			return;
		}

		// nobody drives off while somebody squeezes past the vehicle
		if (V.Speed < .4f)
		{
			const FVector2f Dir(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw));
			const FVector2f P = Flat(V.Pose.P);
			for (int32 Y = FMath::FloorToInt32(P.Y / CellSize) - 1; Y <= FMath::FloorToInt32(P.Y / CellSize) + 1; ++Y)
			{
				for (int32 X = FMath::FloorToInt32(P.X / CellSize) - 1; X <= FMath::FloorToInt32(P.X / CellSize) + 1; ++X)
				{
					for (int32 b = Cells[CellOf(X, Y)]; b != INDEX_NONE; b = Bodies[b].Next)
					{
						const FBody& O = Bodies[b];
						if (O.Vehicle == INDEX_NONE && FMath::Abs(O.Z - V.Pose.P.Z) < 2.5f
							&& Touch(P, Dir, Kind.Length / 2 + .15f, Kind.Width / 2 + .1f, O.P, O.Dir, O.HalfLength, O.HalfWidth))
						{
							V.Speed = V.Push = 0;
							V.Hold = EHold::Body;
							return;
						}
					}
				}
			}
		}

		float Push = FMath::Clamp(Kind.Pull * (1 - FMath::Pow(V.Speed / FMath::Max(Top, .5f), 4.f)), -Brake, Kind.Pull);
		if (V.Passing == INDEX_NONE && V.Around <= 0)
		{
			V.SideGoal = 0;
		}
		const auto Consider = [&](float Value, EHold Why)
		{
			if (Value < Push)
			{
				Push = Value;
				if (Value < .1f)
				{
					Hold = Why;
				}
			}
		};
		const auto StopAt = [&](float Distance, EHold Why)
		{
			// as late as is still comfortable, and never past it
			const float Gap = FMath::Max(Distance - .4f, .05f);
			const float Need = V.Speed * V.Speed / (2 * Gap);
			if (Need > Brake * .55f || Distance < 1.2f)
			{
				Consider(Distance < .5f ? -FMath::Max(Need, 3.f) : -Need, Why);
			}
			else
			{
				Consider(Follow(V.Speed, Top, Distance + 1.5f, 0, Kind.Pull, Brake * 1.6f, .5f, 1.f), Why);
			}
		};

		// the vehicle in front, over all lanes of the path
		int32 Leader = INDEX_NONE;
		float LeaderGap = 1e9f;
		float Base = -V.S;
		const float Far = 25 + V.Speed * 4;
		for (int32 i = V.On; i < V.PathCount && Base < Far && Leader == INDEX_NONE; ++i)
		{
			for (int32 e = LaneHead[V.Path[i]]; e != INDEX_NONE; e = Entries[e].Next)
			{
				const FEntry& Entry = Entries[e];
				const FVehicle& O = Vehicles[Entry.Vehicle];
				if (Entry.Vehicle == Index || (i == V.On && (Entry.Front < V.S || (Entry.Front == V.S && O.Id > V.Id))))
				{
					continue;
				}
				const bool bBeside = FMath::Abs(O.Side - V.Side) > (Kind.Width + KindOf(O).Width) / 2 + .15f
					&& FMath::Abs(O.Side - V.SideGoal) > (Kind.Width + KindOf(O).Width) / 2 + .15f;
				const float Gap = Base + Entry.Rear;
				if (!bBeside && Gap < LeaderGap)
				{
					Leader = Entry.Vehicle;
					LeaderGap = Gap;
				}
			}
			Base += Net.Lanes[V.Path[i]].Length;
		}
		if (Leader != INDEX_NONE)
		{
			const FVehicle& O = Vehicles[Leader];
			const bool bPassing = V.Passing == Leader;
			const float Side = FMath::Abs(O.Side - V.Side);
			if (!bPassing || Side < (Kind.Width + KindOf(O).Width) / 2)
			{
				Consider(Follow(V.Speed, Top, LeaderGap, O.Speed, Kind.Pull, Brake, bPassing ? .4f : V.Headway, bPassing ? 1.f : StopGap), EHold::Leader);
			}
			V.Watching = Leader;
			// slow ones are overtaken after a while
			if (O.Speed < Free * .72f && O.Speed > 2 && LeaderGap < 35 && O.State == EDrive::Driving && Kind.Pull > 1.2f)
			{
				V.Slow += Step;
				if (V.Slow > (V.bBlueLight || V.bPanic ? .3f : Kind.bTwoWheels ? 1.5f : 4.f))
				{
					StartPassing(V, Index, Leader, FMath::Max(LeaderGap, 0.f), Free);
				}
			}
			else
			{
				V.Slow = 0;
			}
		}

		if (V.Passing != INDEX_NONE)
		{
			const FVehicle& O = Vehicles[V.Passing];
			// metres that our tail is before its front
			float Lead = V.S - Kind.Length - O.S;
			const bool bGone = O.State != EDrive::Driving || LaneOf(O) != LaneOf(V);
			bool bBeside = false;
			for (int32 e = LaneHead[LaneOf(V)]; e != INDEX_NONE && !bBeside; e = Entries[e].Next)
			{
				bBeside = Entries[e].Vehicle != Index && Entries[e].Rear < V.S + 1.5f && Entries[e].Front > V.S - Kind.Length - 1.5f
					&& FMath::Abs(Vehicles[Entries[e].Vehicle].Side) < 1;
			}
			if ((bGone || Lead > 5 || Lane.bPath) && !bBeside)
			{
				Counts.Overtaken += !bGone && Lead > 5;
				V.Passing = INDEX_NONE;
				V.SideGoal = 0;
				V.Slow = 0;
			}
			else
			{
				V.SideGoal = -Net.WidthAt(LaneOf(V), V.S) * .5f + .1f;
				Push = FMath::Max(Push, FMath::Clamp(Kind.Pull * 1.2f * (1 - V.Speed / FMath::Max(Free * 1.15f, O.Speed + 5)), -1.f, Kind.Pull));
				// arrives at the next one in the lane no faster than that one drives: there may be a queue
				for (int32 e = LaneHead[LaneOf(V)]; e != INDEX_NONE; e = Entries[e].Next)
				{
					const FVehicle& Next = Vehicles[Entries[e].Vehicle];
					if (Entries[e].Vehicle != Index && Entries[e].Vehicle != V.Passing && Entries[e].Rear > V.S && FMath::Abs(Next.Side) < 1)
					{
						Push = FMath::Min(Push, Follow(V.Speed, FMath::Max(Free, O.Speed + 5), Entries[e].Rear - V.S, Next.Speed, Kind.Pull, Brake, .4f, 2.f));
					}
				}
				V.Lights |= LightLeft;
				// give up while the front is still behind its tail and the brakes are enough for it
				const float Faster = FMath::Max(V.Speed - O.Speed, 0.f);
				// the one in front may be braking for a queue itself
				const float Need = FMath::Max(Faster * Faster / 8, (V.Speed * V.Speed - O.Speed * O.Speed) / 9);
				if (V.S < O.S - KindOf(O).Length - 1 - Need && !bBeside && (O.Speed < 1.5f || !IsOncomingFree(V, 40, 3)))
				{
					V.Passing = INDEX_NONE;
					V.SideGoal = 0;
					V.Slow = -4;
				}
			}
		}

		// junctions, the next one that it may not enter yet
		float Distance = Lane.Length - V.S;
		const float Decide = V.Speed * V.Speed / (2 * Brake * .8f) + V.Speed * 1.2f + 5;
		float ToJunction = 1e9f;
		for (int32 i = V.On + 1; i < V.PathCount && Distance < 90; ++i)
		{
			const FLane& Next = Net.Lanes[V.Path[i]];
			if (Next.bPath)
			{
				if (ToJunction > 1e8f)
				{
					ToJunction = Distance;
					if (Distance < 45 && Next.Turn != ETurn::Straight && V.Passing == INDEX_NONE)
					{
						V.Lights |= Next.Turn == ETurn::Left ? LightLeft : LightRight;
					}
				}
				if (i > V.GrantedTo)
				{
					EHold Why = EHold::Junction;
					bool bGo = Next.ConflictCount == 0 && Next.Arm != EArm::Signal && Next.Arm != EArm::Stop;
					if (!bGo && Distance < Decide + Net.StopBack[V.Path[i - 1]] && Distance > -.5f)
					{
						bGo = MayEnter(V, Index, i, Distance, Why);
						if (bGo)
						{
							Grants[Next.Start].Add(FGrant{ Index, V.Path[i] });
							V.bStopped = false;
						}
					}
					if (bGo)
					{
						V.GrantedTo = int8(i);
						V.GrantedAt = Time;
					}
					else
					{
						if (Distance < Decide + 20)
						{
							StopAt(FMath::Max(Distance - Net.StopBack[V.Path[i - 1]] - .3f, 0.f), Why);
						}
						break;
					}
				}
			}
			Distance += Next.Length;
		}
		if (Lane.bPath && Lane.Turn != ETurn::Straight)
		{
			V.Lights |= Lane.Turn == ETurn::Left ? LightLeft : LightRight;
		}

		// people on crossings
		if (!V.bPanic)
		{
			Distance = -V.S;
			for (int32 i = V.On; i < V.PathCount && Distance < Look; ++i)
			{
				const int32 At = V.Path[i];
				for (int32 k = Net.FirstLaneCross[At]; k < Net.FirstLaneCross[At + 1]; ++k)
				{
					const FCross& Cross = Net.Crosses[Net.LaneCross[k]];
					const float To = Distance + Cross.LaneAt - 1.6f;
					if (To < -.4f || To > Look || (WayHead[Cross.Way] == INDEX_NONE && !Net.Ways[Cross.Way].bMarked))
					{
						continue;
					}
					const FWay& Way = Net.Ways[Cross.Way];
					const float Time_ = To / FMath::Max(V.Speed, 1.f);
					bool bStop = false;
					for (int32 w = WayHead[Cross.Way]; w != INDEX_NONE && !bStop; w = WalkerNext[w])
					{
						const FWalker& W = Walkers[w];
						const float Left = W.Dir > 0 ? Cross.At - W.S : W.S - Cross.At;
						if (W.State == EWalk::Waiting)
						{
							// has to be let across where the road is marked, as long as braking is no danger
							bStop = Way.bMarked && V.Speed * V.Speed < 2 * 3 * FMath::Max(To, .1f) && V.Wait < 25;
						}
						else
						{
							bStop = Left > -Kind.Width / 2 - .8f && Left / FMath::Max(W.Speed, .5f) < Time_ + 4;
						}
					}
					if (bStop)
					{
						StopAt(To, EHold::Crossing);
						Counts.StopsForWalkers += V.Stuck > .5f && V.Stuck <= .5f + Step && To < 6;
					}
				}
				Distance += Net.Lanes[At].Length;
			}
		}

		// narrow places
		if (V.Passing == INDEX_NONE)
		{
			float Stop = 1e9f;
			EHold Why = EHold::Narrow;
			MeetOncoming(V, Index, Top, Stop, Why);
			if (Stop < 1e8f)
			{
				StopAt(Stop, Why);
				Counts.Meetings += V.Stuck > 1 && V.Stuck <= 1 + Step;
			}
			if (V.Speed > Top)
			{
				Consider(FMath::Max(-Brake, (Top - V.Speed) * 1.5f), EHold::Nothing);
			}
		}

		// makes way for a blue light
		V.Pushed = FMath::Max(V.Pushed - Step, 0.f);
		if (V.bPullOver)
		{
			V.bPullOver = false;
			if (!Lane.bPath && V.Passing == INDEX_NONE)
			{
				const FLanePoint& Point = Net.PointBefore(LaneOf(V), V.S);
				V.SideGoal = FMath::Max(0.f, Point.Width * .025f - Kind.Width / 2 + (Point.Flags & (HasPavement | OnBridge) ? 0.f : .4f));
				V.Lights |= LightRight;
				// not with its tail in the junction behind it
				if (ToJunction > 12 && (V.On == 0 || V.S > Kind.Length + 2))
				{
					Consider(V.Speed > 1 ? -Brake * .7f : -.5f, EHold::Body);
				}
			}
		}

		// everything that is really there, whatever the rules say
		int32 Body = INDEX_NONE;
		float Lead = 0;
		const float Margin = V.Speed < 4 ? .12f : .2f;
		const float Gap = LookAhead(V, Index, FMath::Min(V.Speed * V.Speed / (2 * Brake) + V.Speed * .8f + 5, 50.f), V.SideGoal, Margin, Body, Lead);
		if (Body != INDEX_NONE)
		{
			const FBody& O = Bodies[Body];
			const bool bPerson = O.Walker != INDEX_NONE || (O.Obstacle != INDEX_NONE && Obstacles[O.Obstacle].Kind == FObstacle::EKind::Person);
			const float Least = bPerson ? 1.6f : 1.1f;
			// a wild driver sees some things too late
			if (!V.bPanic || Gap < V.Speed * .35f + 1)
			{
				Consider(Follow(V.Speed, Top, FMath::Max(Gap, .05f), FMath::Max(Lead, -3.f), Kind.Pull, Brake * 1.5f, .35f, Least), EHold::Body);
				if (Gap < Least)
				{
					Consider(-FMath::Max(3.f, V.Speed * V.Speed / (2 * FMath::Max(Gap - .3f, .1f))), EHold::Body);
				}
			}
			V.Watching = O.Vehicle;

			// nose to nose with somebody on his side of the road: back and into the own lane
			if (V.Side < -1.2f && V.Stuck > 2.5f && V.Reverse <= 0 && O.Vehicle != INDEX_NONE && Dot(O.Dir, FVector2f(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw))) < -.5f)
			{
				const float Behind = LookBack(V, Index, 14);
				if (Behind > 3)
				{
					V.Reverse = FMath::Min(Behind - 1.5f, 14.f);
					V.Passing = INDEX_NONE;
					V.Around = V.SideGoal = 0;
					V.Slow = -6;
					return;
				}
			}

			// something stands in the way: hoot, then drive round it
			const bool bStands = O.Velocity.SizeSquared() < .3f && Gap < 9 && V.Speed < 4;
			const bool bQueue = O.Vehicle != INDEX_NONE && (Vehicles[O.Vehicle].State == EDrive::Driving || Vehicles[O.Vehicle].State == EDrive::Moving)
				&& !(V.bBlueLight && Vehicles[O.Vehicle].SideGoal > .2f);
			V.Calm = bStands && !bQueue ? V.Calm + Step : 0;
			if (V.Calm > Set.HornAfter && FMath::Fmod(V.Calm + V.Id * .37f, 7.f) < .7f)
			{
				V.bHorn = true;
			}
			if (V.Calm > (V.bBlueLight ? .3f : 1.5f) && V.Around <= 0 && !Lane.bPath && !bPerson)
			{
				// pass it on the left if the road is wide enough and nobody comes, else on the right
				const FSpotOnLine Spot = Ahead(V, Gap + O.HalfLength);
				const FVector2f Right = RightOf(Spot.Dir);
				const float Off = Dot(O.P - Flat(Spot.P), Right);
				const float Half = FMath::Abs(Dot(O.Dir, Right)) * O.HalfLength + FMath::Abs(Dot(RightOf(O.Dir), Right)) * O.HalfWidth;
				const float Width = Net.WidthAt(LaneOf(V), V.S);
				const bool bTwoWay = Lane.Opposite != INDEX_NONE;
				const float LeftEdge = bTwoWay ? -Width * .75f : -Width * .5f, RightEdge = bTwoWay ? Width * .25f : Width * .5f;
				const float Need = Kind.Width / 2 + .3f;
				const float ToTheLeft = Off - Half - Need, ToTheRight = Off + Half + Need;
				const float Way = Gap + 2 * O.HalfLength + Kind.Length + 6;
				if (ToTheRight + Kind.Width / 2 < RightEdge + .3f)
				{
					V.SideGoal = ToTheRight;
					V.Around = Way / 2.5f + 2;
					++Counts.WentRound;
				}
				else if (ToTheLeft - Kind.Width / 2 > LeftEdge - .2f && ToJunction > 4 && IsOncomingFree(V, Way, Way / 3))
				{
					V.SideGoal = ToTheLeft;
					V.Around = Way / 2.5f + 2;
					++Counts.WentRound;
				}
				else if (V.Calm > 14 && V.State == EDrive::Driving)
				{
					TurnRound(V, Index);
					if (V.State != EDrive::Driving)
					{
						return;
					}
				}
			}
		}
		else
		{
			V.Calm = 0;
		}
		// the tail of a bus or lorry cuts the corner: is there room for all of it? Not for ever, or two of them wait for each other
		if (Kind.Length > 8 && V.Speed < 8 && V.Stuck < 15)
		{
			constexpr int32 Most = 7;
			constexpr float Every = .6f;
			FVehicle There = V;
			FPose Poses[Most];
			for (int32 i = 0; i < Most; ++i)
			{
				There.S = V.S + (i + 1) * Every;
				SetPose(There);
				Poses[i] = There.Pose;
			}
			const FVector2f P = Flat(V.Pose.P);
			const float Reach = Kind.Length / 2 + 9;
			float Room = 1e9f;
			for (const FBody& O : Bodies)
			{
				if (O.Vehicle == INDEX_NONE || O.Vehicle == Index || (O.P - P).SizeSquared() > (Reach + O.HalfLength) * (Reach + O.HalfLength) || FMath::Abs(O.Z - V.Pose.P.Z) > 2.5f
					|| Touch(P, Heading(V.Pose.Yaw), Kind.Length / 2, Kind.Width / 2, O.P, O.Dir, O.HalfLength, O.HalfWidth))
				{
					continue;
				}
				for (int32 i = 0; i < Most && (i + 1) * Every < Room; ++i)
				{
					const float Soon = (i + 1) * Every / FMath::Max(V.Speed, 1.5f);
					if (Touch(Flat(Poses[i].P), Heading(Poses[i].Yaw), Kind.Length / 2 + .1f, Kind.Width / 2 + .1f, O.P + O.Velocity * Soon, O.Dir, O.HalfLength, O.HalfWidth))
					{
						Room = (i + 1) * Every;
						V.Watching = O.Vehicle;
					}
				}
			}
			if (Room < 1e8f)
			{
				StopAt(Room, EHold::Body);
			}
		}
		if (V.Around > 0)
		{
			V.Around -= Step * (V.Speed > .5f ? 1.f : .25f);
			Consider(V.Speed > 4 ? -1.f : Kind.Pull, EHold::Body);
			if (V.Around <= 0)
			{
				V.SideGoal = 0;
				V.Calm = 0;
			}
		}

		// bus stops
		if (V.AtStop > 0)
		{
			V.AtStop -= Step;
			V.Lights |= V.AtStop < 2 ? LightLeft : LightRight;
			Consider(-3, EHold::Stop);
		}
		else if (Kind.bCalls && V.State == EDrive::Driving)
		{
			float To = -V.S;
			for (int32 i = V.On; i < V.PathCount && To < 70; ++i)
			{
				for (int32 k = FirstStop[V.Path[i]]; k != INDEX_NONE; k = NextStop[k])
				{
					const float ToStop = To + Net.Stops[k].At;
					if (k == V.LastStop || ToStop < -1 || ToStop > 70)
					{
						continue;
					}
					if (ToStop < 40)
					{
						V.Lights |= LightRight;
					}
					if (ToStop < 1.5f && V.Speed < .3f)
					{
						V.LastStop = k;
						V.AtStop = Random.FRandRange(9.f, 22.f);
						++Counts.BusStops;
						if (V.Goal == Net.Goals.Num() + k)
						{
							// the next one is chosen while people get in
							SetGoal(Index, INDEX_NONE);
						}
					}
					StopAt(FMath::Max(ToStop, 0.f), EHold::Stop);
				}
				To += Net.Lanes[V.Path[i]].Length;
			}
		}

		// the goal
		if (V.Goal != INDEX_NONE && LaneOf(V) == Goals[V.Goal].Lane && Goals[V.Goal].Kind != EGoal::Edge && Goals[V.Goal].At > V.S - 2)
		{
			// into a car park it goes on until its middle is at the entrance, if nobody else moves there
			const bool bTurnsIn = V.Place != INDEX_NONE && (LotUser[Net.Places[V.Place].Lot] == INDEX_NONE || LotUser[Net.Places[V.Place].Lot] == Index);
			StopAt(FMath::Max(Goals[V.Goal].At + (bTurnsIn ? Kind.Length / 2 + 2 : 0) - V.S, 0.f), EHold::Nothing);
		}
		else if (Lane.NextCount == 0 && !(V.Goal != INDEX_NONE && Goals[V.Goal].Kind == EGoal::Edge))
		{
			StopAt(Lane.Length - V.S - .5f, EHold::Nothing);
		}
		V.Push = FMath::Clamp(Push, -Hardest, Kind.Pull * 1.2f);
		V.Hold = Hold;
	}

	void FSim::Advance(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		V.Last = V.Pose;
		const FKind& Kind = KindOf(V);
		const float Old = V.Speed;
		V.Speed = V.Reverse > 0 ? V.Speed : FMath::Clamp(V.Speed + V.Push * Step, 0.f, Kind.TopSpeed * 1.1f);
		if (V.Speed < .05f && V.Push < .1f && V.Reverse <= 0)
		{
			V.Speed = 0;
		}
		const float Way = (V.Speed + (V.Reverse > 0 ? V.Speed : Old)) / 2 * Step;
		if (V.Push < -.7f || (V.Speed < .2f && V.Reverse <= 0))
		{
			V.Lights |= LightBrake;
		}
		V.S += Way;
		Counts.Driven += FMath::Abs(Way) / 1000;
		while (V.S < 0 && V.On > 0)
		{
			--V.On;
			V.S += Net.Lanes[V.Path[V.On]].Length;
		}
		V.S = FMath::Max(V.S, 0.f);
		while (V.S > Net.Lanes[LaneOf(V)].Length)
		{
			if (V.On + 1 >= V.PathCount)
			{
				V.S = Net.Lanes[LaneOf(V)].Length;
				V.Speed = FMath::Min(V.Speed, 1.f);
				break;
			}
			V.S -= Net.Lanes[LaneOf(V)].Length;
			++V.On;
		}
		// sideways, only while rolling
		const float Most = FMath::Min(FMath::Abs(V.Speed) * .22f, V.bPanic ? 2.5f : 1.5f) * Step;
		V.Side += FMath::Clamp((V.SideGoal - V.Side) * 2.f * Step, -Most, Most);
		V.SideRear += (V.Side - V.SideRear) * FMath::Min(1.f, FMath::Abs(Way) / Kind.Wheelbase);
		if (V.Speed > .5f)
		{
			V.Wait = FMath::Max(0.f, V.Wait - Step * 4);
			V.Stuck = 0;
		}
		else
		{
			V.Wait += Step;
			V.Stuck += V.Hold == EHold::Signal || V.Hold == EHold::Stop ? 0 : Step;
		}
		Release(V, Index, false);
		SetPose(V);
	}

	// ---- manoeuvres ----------------------------------------------------------------------------------

	void FSim::BeginManoeuvre(FVehicle& V, TSharedPtr<FManoeuvre> Moves)
	{
		const int32 Index = int32(&V - Vehicles.GetData());
		Release(V, Index, true);
		V.GrantedTo = -1;
		Moves->At.SetNumZeroed(Moves->Points.Num());
		for (int32 i = 0; i < Moves->Pieces; ++i)
		{
			for (int32 k = Moves->First[i] + 1; k < Moves->First[i + 1]; ++k)
			{
				Moves->At[k] = Moves->At[k - 1] + Flat(Moves->Points[k] - Moves->Points[k - 1]).Size();
			}
		}
		const FVector3f D = Moves->Points[1] - Moves->Points[0];
		const float Yaw = FMath::Atan2(D.Y, D.X) + (Moves->bBack[0] ? UE_PI : 0);
		Moves->Shift = V.Pose.P - Moves->Points[0];
		Moves->Turn = Between(Yaw, V.Pose.Yaw);
		V.Moves = Moves;
		V.State = EDrive::Moving;
		V.Speed = FMath::Min(V.Speed, 3.f);
		V.Passing = INDEX_NONE;
		V.Around = 0;
		V.Reverse = 0;
	}

	bool FSim::StartParking(FVehicle& V, int32 Index)
	{
		const FPlace& Place = Net.Places[V.Place];
		if (LotUser[Place.Lot] != INDEX_NONE && LotUser[Place.Lot] != Index)
		{
			return false;
		}
		LotUser[Place.Lot] = Index;
		TSharedPtr<FManoeuvre> Moves = MakeShared<FManoeuvre>();
		for (int32 i = 0; i < Place.Into[1]; ++i)
		{
			Moves->Points.Add(Net.WayPoints[Place.Into[0] + i]);
		}
		Moves->Pieces = 1;
		Moves->First[1] = Moves->Points.Num();
		BeginManoeuvre(V, Moves);
		return true;
	}

	void FSim::LeavePlace(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		const FPlace& Place = Net.Places[V.Place];
		if (LotUser[Place.Lot] != INDEX_NONE)
		{
			return;
		}
		LotUser[Place.Lot] = Index;
		TSharedPtr<FManoeuvre> Moves = MakeShared<FManoeuvre>();
		for (const int32* Piece : { Place.Back, Place.Ahead })
		{
			for (int32 i = 0; i < Piece[1]; ++i)
			{
				Moves->Points.Add(Net.WayPoints[Piece[0] + i]);
			}
			Moves->First[++Moves->Pieces] = Moves->Points.Num();
		}
		Moves->bBack[0] = true;
		Moves->EndLane = Place.Lane;
		Moves->EndAt = Place.Out;
		BeginManoeuvre(V, Moves);
		++Counts.Unparked;
	}

	void FSim::TurnRound(FVehicle& V, int32 Index)
	{
		const FLane& Lane = Net.Lanes[LaneOf(V)];
		const FKind& Kind = KindOf(V);
		if (Lane.bPath || Lane.Opposite == INDEX_NONE || Kind.Length > 7 || LookBack(V, Index, 7) < 5 || !IsOncomingFree(V, 20, 7))
		{
			return;
		}
		// forward to the left, back to the right, forward into the other lane
		const float Middle = V.S - Kind.Length / 2;
		const float OtherS = Net.Lanes[Lane.Opposite].Length * (1 - Middle / FMath::Max(Lane.Length, .1f));
		if (Middle < 4 || OtherS < 4 || Net.Lanes[Lane.Opposite].Length - OtherS < 16)
		{
			return;
		}
		const FSpotOnLine Spot = Net.OnLane(LaneOf(V), Middle);
		const FVector2f F = Spot.Dir, R = RightOf(F);
		const FVector2f C = Flat(V.Pose.P);
		const FSpotOnLine Other = Net.OnLane(Lane.Opposite, FMath::Min(OtherS + 9, Net.Lanes[Lane.Opposite].Length - 6));
		const float Across = FMath::Max(Dot(Flat(Net.OnLane(Lane.Opposite, OtherS).P) - C, R * -1.f), 2.f);
		TSharedPtr<FManoeuvre> Moves = MakeShared<FManoeuvre>();
		const auto Add = [&](const FVector2f& A, const FVector2f& B, const FVector2f& D, float Z0, float Z1)
		{
			for (int32 i = 0; i <= 8; ++i)
			{
				const float T = i / 8.f;
				const FVector2f P = A * ((1 - T) * (1 - T)) + B * (2 * T * (1 - T)) + D * (T * T);
				Moves->Points.Add(FVector3f(P.X, P.Y, Z0 + (Z1 - Z0) * T));
			}
			Moves->First[++Moves->Pieces] = Moves->Points.Num();
		};
		const float Z = V.Pose.P.Z;
		const FVector2f A = C + F * 3.2f - R * (Across * .75f);			// nose to the left edge
		const FVector2f B = C - F * .4f - R * (Across * .35f);			// back
		Add(C, C + F * 3.f, A, Z, Z + Spot.Slope * 3);
		Add(A, C + F * 1.4f - R * (Across * .2f), B, Z + Spot.Slope * 3, Z);
		Add(B, C - F * 3.f - R * Across, Flat(Other.P), Z, Other.P.Z);
		Moves->bBack[1] = true;
		Moves->EndLane = Lane.Opposite;
		Moves->EndAt = FMath::Min(OtherS + 9, Net.Lanes[Lane.Opposite].Length - 6);
		BeginManoeuvre(V, Moves);
		V.Goal = V.bKeep ? V.Goal : INDEX_NONE;
		++Counts.Turned;
	}

	void FSim::DriveManoeuvre(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		FManoeuvre& M = *V.Moves;
		const FKind& Kind = KindOf(V);
		V.Last = V.Pose;
		V.Lights &= LightBlue;
		const int32 First = M.First[M.Piece];
		const int32 Count = M.First[M.Piece + 1] - First;
		const float Length = M.At[First + Count - 1];
		const bool bBack = M.bBack[M.Piece];
		const bool bLast = M.Piece == M.Pieces - 1;
		const float Left = Length - M.S;

		float Want = FMath::Min(bBack ? 1.4f : 3.f, FMath::Sqrt(2 * .8f * FMath::Max(Left, .02f)) + (bLast && M.EndLane != INDEX_NONE ? 3.f : 0.f));
		const auto PointAt = [&M](float S)
		{
			const int32 From = M.First[M.Piece];
			const int32 Points = M.First[M.Piece + 1] - From;
			int32 i = From;
			while (i + 2 < From + Points && M.At[i + 1] < S)
			{
				++i;
			}
			const float T = (S - M.At[i]) / FMath::Max(M.At[i + 1] - M.At[i], 1e-3f);		// goes on straight beyond the ends
			return M.Points[i] + (M.Points[i + 1] - M.Points[i]) * T;
		};

		// look where it goes
		const FVector2f Dir = FVector2f(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw)) * (bBack ? -1.f : 1.f);
		const FVector2f Nose = Flat(V.Pose.P) + Dir * (Kind.Length / 2);
		for (const FBody& O : Bodies)
		{
			if (O.Vehicle == Index || (O.Vehicle != INDEX_NONE && Vehicles[O.Vehicle].State == EDrive::Parked)
				|| (O.P - Nose).SizeSquared() > 100 || FMath::Abs(O.Z - V.Pose.P.Z) > 3)
			{
				continue;
			}
			// slowly past people, and with more room; also where they will be in a moment
			const bool bPerson = O.Vehicle == INDEX_NONE;
			if (bPerson)
			{
				Want = FMath::Min(Want, (O.P - Nose).SizeSquared() < 25 ? 1.2f : 2.f);
			}
			const float Wide = Kind.Width / 2 + (bPerson ? .3f : 0.f);
			// vehicles: is there room for all of ours further along the way?
			for (float Way = .3f; !bPerson && Way < 2.8f && Want > 0; Way += .6f)
			{
				const FVector2f Mid = Flat(PointAt(M.S + Way) + M.Shift);
				FVector2f Along = Flat(PointAt(M.S + Way + .9f) - PointAt(M.S + Way - .9f));
				Along = Along * (1 / FMath::Max(Along.Size(), .01f));
				if (Touch(Mid, Along, Kind.Length / 2 + .1f, Kind.Width / 2 + .12f, O.P, O.Dir, O.HalfLength, O.HalfWidth)
					|| (O.Velocity.SizeSquared() > 1 && V.Wait < 15
						&& Touch(Mid, Along, Kind.Length / 2 + .1f, Kind.Width / 2 + .12f, O.P + O.Velocity * (.4f + Way * .4f), O.Dir, O.HalfLength, O.HalfWidth)))
				{
					Want = 0;
				}
			}
			for (float At = .2f - (bPerson ? .6f : 0.f); At < 2.6f; At += .6f)
			{
				for (const float Soon : { 0.f, .8f })
				{
					if (!bPerson)
					{
						break;
					}
					const FVector2f To = Nose + Dir * At - O.P - O.Velocity * Soon;
					if (FMath::Abs(Dot(To, O.Dir)) < O.HalfLength + Wide && FMath::Abs(Dot(To, RightOf(O.Dir))) < O.HalfWidth + Wide)
					{
						Want = 0;
					}
				}
			}
		}
		// back onto the road only when nobody comes
		if (M.EndLane != INDEX_NONE && (bLast ? Left < 11 && Left > 8 : M.Piece == 0 && M.S < .5f))
		{
			const FLane& Lane = Net.Lanes[M.EndLane];
			const auto IsBusy = [&](int32 Which, float At)
			{
				for (int32 e = LaneHead[Which]; e != INDEX_NONE; e = Entries[e].Next)
				{
					const FVehicle& O = Vehicles[Entries[e].Vehicle];
					if (Entries[e].Rear < At + 7 && Entries[e].Front > At - 12 - O.Speed * 5)
					{
						return true;
					}
				}
				// and those who come out of the junction before it
				for (int32 i = Net.FirstPrev[Which]; i < Net.FirstPrev[Which + 1] && At < 70; ++i)
				{
					const int32 Path = Net.Prev[i];
					const float ToPath = At + Net.Lanes[Path].Length;
					for (int32 e = LaneHead[Path]; e != INDEX_NONE; e = Entries[e].Next)
					{
						if (ToPath - Entries[e].Front < 12 + Vehicles[Entries[e].Vehicle].Speed * 5)
						{
							return true;
						}
					}
					for (int32 a = PathHead[Path]; a != INDEX_NONE; a = Arrivals[a].Next)
					{
						const FVehicle& O = Vehicles[Arrivals[a].Vehicle];
						if (O.Speed > 2 && ToPath + Arrivals[a].Distance < 12 + O.Speed * 5)
						{
							return true;
						}
					}
				}
				return false;
			};
			if (V.Wait < 40 && (IsBusy(M.EndLane, M.EndAt)
				|| (Lane.Opposite != INDEX_NONE && IsBusy(Lane.Opposite, Net.Lanes[Lane.Opposite].Length * (1 - M.EndAt / FMath::Max(Lane.Length, .1f))))))
			{
				Want = 0;
			}
		}
		V.Speed = FMath::Clamp(Want, V.Speed - 5 * Step, V.Speed + 1.2f * Step);
		V.Speed = FMath::Max(V.Speed, 0.f);
		V.Wait = V.Speed > .3f ? 0 : V.Wait + Step;
		V.Stuck = V.Speed > .3f ? 0 : V.Stuck + Step;
		V.Hold = V.Speed < .3f ? EHold::Manoeuvre : EHold::Nothing;
		V.Lights |= (bBack ? LightReverse : 0) | (Want < V.Speed ? LightBrake : 0) | (M.EndLane != INDEX_NONE ? LightLeft : LightRight);
		M.S += V.Speed * Step;
		if (M.S >= Length - .03f)
		{
			if (!bLast)
			{
				++M.Piece;
				M.S = 0;
				V.Speed = 0;
			}
			else if (M.EndLane == INDEX_NONE)
			{
				V.State = EDrive::Parked;
				V.Speed = 0;
				V.Lights = 0;
				LotUser[Net.Places[V.Place].Lot] = INDEX_NONE;
				V.Moves.Reset();
				++Counts.Parked;
				V.Last = V.Pose;
				return;
			}
			else
			{
				// on in the lane, from where the vehicle really is
				if (V.Place != INDEX_NONE)
				{
					LotUser[Net.Places[V.Place].Lot] = INDEX_NONE;
					PlaceUser[V.Place] = INDEX_NONE;
					V.Place = INDEX_NONE;
				}
				V.State = EDrive::Driving;
				V.Path[0] = M.EndLane;
				V.PathCount = 1;
				V.On = 0;
				V.GrantedTo = -1;
				V.S = FMath::Min(M.EndAt + Kind.Length / 2, Net.Lanes[M.EndLane].Length);
				const FSpotOnLine Spot = Net.OnLane(M.EndLane, M.EndAt);
				V.Side = V.SideRear = Dot(Flat(V.Pose.P) - Flat(Spot.P), RightOf(Spot.Dir));
				V.SideGoal = 0;
				V.Stuck = V.Calm = 0;
				V.Moves.Reset();
				if (V.Goal == INDEX_NONE)
				{
					ChooseGoal(V, true);
				}
				SetPose(V);
				return;
			}
		}
		const FVector3f D = PointAt(M.S + .9f) - PointAt(M.S - .9f);
		const float Fade = FMath::Exp(-V.Speed * Step * .7f);
		M.Shift = M.Shift * Fade;
		M.Turn *= Fade;
		V.Pose.P = PointAt(M.S) + M.Shift;
		const float Yaw = FMath::Atan2(D.Y, D.X) + (M.bBack[M.Piece] ? UE_PI : 0);
		V.Pose.Yaw = FMath::Atan2(FMath::Sin(Yaw + M.Turn), FMath::Cos(Yaw + M.Turn));
		V.Pose.Pitch = FMath::Atan2(D.Z, FMath::Max(Flat(D).Size(), .1f)) * (M.bBack[M.Piece] ? -1.f : 1.f);
	}

	// ---- blue lights, fear and crashes ----------------------------------------------------------------

	void FSim::MakeWay(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		// where it cannot get past, those ahead drive on for a while instead of standing in front of it
		V.Behind = V.Stuck > 2.5f ? 9 : FMath::Max(V.Behind - Step, 0.f);
		const FVector2f Dir(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw));
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			FVehicle& O = Vehicles[i];
			if (i == Index || O.State != EDrive::Driving || O.bBlueLight || O.bGhost)
			{
				continue;
			}
			const FVector2f To = Flat(O.Pose.P - V.Pose.P);
			const float Ahead_ = Dot(To, Dir);
			if (Ahead_ < -8 || To.SizeSquared() > 90 * 90)
			{
				continue;
			}
			// on its way, in either direction
			bool bSame = false, bMine = false;
			for (int32 k = V.On; k < V.PathCount && !bSame; ++k)
			{
				bMine = V.Path[k] == LaneOf(O);
				bSame = bMine || Net.Lanes[V.Path[k]].Opposite == LaneOf(O);
			}
			if (bMine && V.Behind > 0 && Ahead_ < 30)
			{
				O.Pushed = 2;		// clears the junction for it
			}
			O.bPullOver |= bSame && (V.Behind <= 0 || !bMine);
		}
	}

	void FSim::Frighten(const FVector3f& P, float Radius, float Strength)
	{
		for (FWalker& W : Walkers)
		{
			const FVector2f D = Flat(W.Pose.P - P);
			if (W.State == EWalk::Free || W.State == EWalk::Down || W.State == EWalk::Held || W.bGhost || D.SizeSquared() > Radius * Radius)
			{
				continue;
			}
			W.State = EWalk::Fleeing;
			W.Fear = Flat(P);
			TurnFromFear(W);
			W.Timer = FMath::Max(W.Timer, 6 + 14 * Strength);
			W.Partner = INDEX_NONE;
		}
		for (FWalker& W : Walkers)		// partners that were too far away walk on alone
		{
			if (W.Partner != INDEX_NONE && Walkers[W.Partner].Partner == INDEX_NONE)
			{
				W.Partner = INDEX_NONE;
			}
		}
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			FVehicle& V = Vehicles[i];
			const FVector2f D = Flat(V.Pose.P - P);
			if (V.State != EDrive::Driving || V.bGhost || V.bBlueLight || D.SizeSquared() > Radius * Radius)
			{
				continue;
			}
			const float Luck = Random.FRand();
			if (Luck < .45f * Strength)
			{
				V.bPanic = true;
				V.Haste = 1.1f;
			}
			else if (Luck < .6f * Strength && D.Size() < Radius * .5f && V.Speed < 5)
			{
				Abandon(i, true);
			}
			else if (Dot(D, FVector2f(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw))) < 0)
			{
				V.Calm = FMath::Max(V.Calm, 15.f);		// drives towards it: turn round as soon as possible
				TurnRound(V, i);
			}
		}
	}

	int32 FSim::Abandon(int32 Index, bool bFlee)
	{
		FVehicle& V = Vehicles[Index];
		if (V.State == EDrive::Free || V.State == EDrive::Left)
		{
			return INDEX_NONE;
		}
		const bool bAway = V.State == EDrive::Away;
		Release(V, Index, true);
		V.State = bAway ? EDrive::Away : EDrive::Left;
		V.Speed = V.Push = 0;
		V.Wait = 0;
		V.Lights = LightLeft | LightRight;
		V.Moves.Reset();
		int32 Way = INDEX_NONE;
		float S = 0;
		if (!Net.NearestWay(V.Pose.P, 40, Way, S))
		{
			return INDEX_NONE;
		}
		const int32 Who = AddWalker(Way, S, 1);
		FWalker& W = Walkers[Who];
		// out of the door on the left
		const FVector2f Dir(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw));
		const FVector2f Door = Flat(V.Pose.P) - RightOf(Dir) * (KindOf(V).Width / 2 + .5f);
		W.Pose.P = W.Last.P = FVector3f(Door.X, Door.Y, V.Pose.P.Z);
		W.State = bFlee ? EWalk::Fleeing : EWalk::Standing;
		W.Fear = Flat(V.Pose.P);
		TurnFromFear(W);
		W.Timer = bFlee ? 20 : 90;
		return Who;
	}

	void FSim::TakeOut(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		Release(V, Index, true);
		if (V.Place != INDEX_NONE)
		{
			PlaceUser[V.Place] = PlaceUser[V.Place] == Index ? INDEX_NONE : PlaceUser[V.Place];
			V.Place = INDEX_NONE;
		}
		for (int32& User : LotUser)
		{
			User = User == Index ? INDEX_NONE : User;
		}
		V.Path[0] = LaneOf(V);
		V.On = 0;
		V.PathCount = 1;
		V.GrantedTo = -1;
		V.Moves.Reset();
		V.Passing = INDEX_NONE;
		V.Around = V.Reverse = V.Stuck = V.Wait = V.Behind = V.Pushed = 0;
		V.State = EDrive::Away;
	}

	bool FSim::Rejoin(int32 Index)
	{
		FVehicle& V = Vehicles[Index];
		const FKind& Kind = KindOf(V);
		int32 Lane = INDEX_NONE;
		float S = 0;
		if (!Net.NearestLane(V.Pose.P, 4, false, Lane, S))
		{
			return false;
		}
		const FVector2f Dir(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw));
		if (Dot(Net.OnLane(Lane, S).Dir, Dir) < 0 && Net.Lanes[Lane].Opposite != INDEX_NONE)
		{
			S = Net.Lanes[Net.Lanes[Lane].Opposite].Length * (1 - S / FMath::Max(Net.Lanes[Lane].Length, .1f));
			Lane = Net.Lanes[Lane].Opposite;
		}
		const FSpotOnLine Spot = Net.OnLane(Lane, S);
		const float Side = Dot(Flat(V.Pose.P - Spot.P), RightOf(Spot.Dir));
		if (Dot(Spot.Dir, Dir) < .9f || FMath::Abs(Side) > 1.3f || S < Kind.Length / 2 || S + Kind.Length / 2 > Net.Lanes[Lane].Length - 1)
		{
			return false;
		}
		V.State = EDrive::Driving;
		V.Path[0] = Lane;
		V.On = 0;
		V.PathCount = 1;
		V.GrantedTo = -1;
		V.S = S + Kind.Length / 2;
		V.Side = V.SideRear = Side;
		V.SideGoal = 0;
		V.Goal = V.bKeep ? V.Goal : INDEX_NONE;
		return true;
	}

	void FSim::KnockDown(int32 Index, float Seconds)
	{
		FWalker& W = Walkers[Index];
		if (W.State != EWalk::Free)
		{
			W.State = EWalk::Down;
			W.Timer = Seconds;
			W.Speed = 0;
		}
	}

	void FSim::FindHits()
	{
		Hits.Reset();
		for (int32 b = 0; b < Bodies.Num(); ++b)
		{
			const FBody& A = Bodies[b];
			if (A.Vehicle == INDEX_NONE)
			{
				continue;
			}
			FVehicle& V = Vehicles[A.Vehicle];
			if (V.State != EDrive::Driving && V.State != EDrive::Moving)
			{
				continue;
			}
			const FVector2f PA = Flat(V.Pose.P), DA(FMath::Cos(V.Pose.Yaw), FMath::Sin(V.Pose.Yaw));
			const int32 CX = FMath::FloorToInt32(PA.X / CellSize), CY = FMath::FloorToInt32(PA.Y / CellSize);
			for (int32 Y = CY - 1; Y <= CY + 1; ++Y)
			{
				for (int32 X = CX - 1; X <= CX + 1; ++X)
				{
					for (int32 k = Cells[CellOf(X, Y)]; k != INDEX_NONE; k = Bodies[k].Next)
					{
						const FBody& O = Bodies[k];
						if (k == b || FMath::FloorToInt32(O.P.X / CellSize) != X || FMath::FloorToInt32(O.P.Y / CellSize) != Y || FMath::Abs(O.Z - A.Z) > 2.5f)
						{
							continue;
						}
						FVector2f PO = O.P, DO = O.Dir;
						if (O.Vehicle != INDEX_NONE)
						{
							const FVehicle& Other = Vehicles[O.Vehicle];
							const bool bAlso = Other.State == EDrive::Driving || Other.State == EDrive::Moving;
							if (Other.State == EDrive::Free || (bAlso && O.Vehicle < A.Vehicle))
							{
								continue;		// counted from its side
							}
							PO = Flat(Other.Pose.P);
							DO = FVector2f(FMath::Cos(Other.Pose.Yaw), FMath::Sin(Other.Pose.Yaw));
						}
						else if (O.Walker != INDEX_NONE)
						{
							PO = Flat(Walkers[O.Walker].Pose.P);
						}
						if (Touch(PA, DA, A.HalfLength, A.HalfWidth, PO, DO, O.HalfLength, O.HalfWidth))
						{
							FHit Hit;
							Hit.A = A.Vehicle;
							Hit.B = O.Vehicle;
							Hit.Walker = O.Walker;
							Hit.Obstacle = O.Obstacle != INDEX_NONE ? Obstacles[O.Obstacle].Id : 0;
							Hit.P = V.Pose.P;
							Hit.Speed = (DA * V.Speed - O.Velocity).Size();
							Hits.Add(Hit);
						}
					}
				}
			}
		}
	}

	// ---- on foot -------------------------------------------------------------------------------------

	void FSim::SetPose(FWalker& W, bool bFirst)
	{
		const FSpotOnLine Spot = Net.OnWay(W.Way, W.S);
		const FVector2f Dir = Spot.Dir * float(W.Dir);
		const FVector2f Off = RightOf(Dir) * W.Side;
		const FVector3f Goal = Spot.P + FVector3f(Off.X, Off.Y, 0);
		if (bFirst)
		{
			W.Pose.P = Goal;
			W.Pose.Yaw = FMath::Atan2(Dir.Y, Dir.X);
			W.Last = W.Pose;
			return;
		}
		// the feet follow the place on the way, so that corners are cut and nobody jumps
		const FVector3f D = Goal - W.Pose.P;
		const float Distance = Flat(D).Size();
		const float Reach = FMath::Max(W.Speed * 1.35f, Distance > .6f && W.State != EWalk::Down && W.State != EWalk::Held ? 1.2f : 0.f) * Step;
		if (Distance > 1e-3f && Reach > 0)
		{
			const float Share = FMath::Min(1.f, Reach / Distance);
			W.Pose.P += D * Share;
			if (Share * Distance > .2f * Step)
			{
				const float Turn = Between(W.Pose.Yaw, FMath::Atan2(D.Y, D.X));
				W.Pose.Yaw += FMath::Clamp(Turn, -5 * Step, 5 * Step);
			}
		}
	}

	bool FSim::MayCross(const FWalker& W, int32 Way, int32 Dir) const
	{
		const FWay& Over = Net.Ways[Way];
		const float Pace = FMath::Max(W.Pace, 1.f) * 1.1f;
		for (int32 a = CrossHead[Way]; a != INDEX_NONE; a = CrossArrivals[a].Next)
		{
			const FArrival& Arrival = CrossArrivals[a];
			const FVehicle& V = Vehicles[Arrival.Vehicle];
			if (Arrival.Distance < .3f)
			{
				return false;		// stands on it
			}
			const float Clear = (Over.Length + 1) / Pace;
			const float Speed = V.Speed;
			// it stands, or brakes for us
			if (Speed < .4f ? Arrival.Distance > 1 && (V.Hold == EHold::Crossing || V.Wait > 1) : V.Hold == EHold::Crossing && Speed < 3 && Arrival.Distance > 3)
			{
				continue;
			}
			if (Arrival.Distance / FMath::Max(Speed + .5f, 2.f) < Clear + 1.5f)
			{
				return false;
			}
		}
		for (const FObstacle& O : Obstacles)
		{
			if (O.Kind == FObstacle::EKind::Vehicle && O.Velocity.SizeSquared() > 1)
			{
				const FVector2f D = Flat(W.Pose.P - O.P);
				if (D.Size() < O.Velocity.Size() * 5 && Dot(D, O.Velocity) > 0)
				{
					return false;
				}
			}
		}
		return true;
	}

	/** Turns round if the way leads towards what frightens it */
	void FSim::TurnFromFear(FWalker& W)
	{
		const float Length = Net.Ways[W.Way].Length;
		const FVector2f Ahead = Flat(Net.OnWay(W.Way, FMath::Clamp(W.S + 6.f * W.Dir, 0.f, Length)).P);
		const FVector2f Behind = Flat(Net.OnWay(W.Way, FMath::Clamp(W.S - 6.f * W.Dir, 0.f, Length)).P);
		if ((Ahead - W.Fear).Size() >= (Behind - W.Fear).Size())
		{
			return;
		}
		if (W.bKeep || W.Route.Num() > 0)
		{
			W.Route.Add(W.Way);		// comes back this way later
		}
		W.Dir = int8(-W.Dir);
		W.Side = -W.Side;
		W.SideGoal = -W.SideGoal;
	}

	void FSim::NextWay(FWalker& W)
	{
		const FWay& Way = Net.Ways[W.Way];
		const int32 Node = W.Dir > 0 ? Way.B : Way.A;
		int32 Choice = INDEX_NONE;
		if (W.Route.Num() > 0)
		{
			Choice = W.Route.Last();
			// not towards the danger: waits here until it has calmed down
			const FVector3f Far = Net.Nodes[Net.Ways[Choice].A == Node ? Net.Ways[Choice].B : Net.Ways[Choice].A];
			if (W.State == EWalk::Fleeing && (Choice == W.Way || (Flat(Far) - W.Fear).Size() < (Flat(Net.Nodes[Node]) - W.Fear).Size()))
			{
				W.S = FMath::Clamp(W.S, 0.f, Way.Length);
				W.Speed = 0;
				return;
			}
		}
		else if (W.bKeep)
		{
			W.bDone = true;
			return;
		}
		else if (W.Partner != INDEX_NONE && Walkers[W.Partner].Way != W.Way
			&& (Walkers[W.Partner].Dir > 0 ? Net.Ways[Walkers[W.Partner].Way].A : Net.Ways[Walkers[W.Partner].Way].B) == Node)
		{
			Choice = Walkers[W.Partner].Way;		// where the other one went
		}
		else
		{
			float Total = 0;
			const auto Weight = [&](int32 Index)
			{
				const FWay& Other = Net.Ways[Index];
				float Out = Index == W.Way ? .02f : 1;
				Out *= Other.Kind == EWay::Pavement ? 6 : Other.Kind == EWay::Crossing ? (Other.bMarked ? 2.f : .8f) : Other.Kind == EWay::Path ? 1.5f : .5f;
				if (Other.Kind == EWay::Verge && !Other.bTown)
				{
					Out *= .2f;
				}
				if (W.State == EWalk::Fleeing)
				{
					const FVector3f Far = Net.Nodes[Other.A == Node ? Other.B : Other.A];
					Out *= (Flat(Far) - W.Fear).Size() > (Flat(Net.Nodes[Node]) - W.Fear).Size() ? 20.f : .1f;
				}
				return Out;
			};
			for (int32 i = Net.FirstNodeWay[Node]; i < Net.FirstNodeWay[Node + 1]; ++i)
			{
				Total += Weight(Net.NodeWay[i]);
			}
			float Pick = Random.FRand() * Total;
			for (int32 i = Net.FirstNodeWay[Node]; i < Net.FirstNodeWay[Node + 1]; ++i)
			{
				Pick -= Weight(Net.NodeWay[i]);
				if (Pick <= 0 || i + 1 == Net.FirstNodeWay[Node + 1])
				{
					Choice = Net.NodeWay[i];
					break;
				}
			}
		}
		const int32 Dir = Net.Ways[Choice].A == Node ? 1 : -1;
		if (Net.Ways[Choice].Kind == EWay::Crossing && !W.bGhost && W.State != EWalk::Fleeing && Net.Ways[Choice].CrossCount > 0)
		{
			if (W.State != EWalk::Waiting)
			{
				W.State = EWalk::Waiting;
				W.Timer = 0;
			}
			// waiting is done on the crossing itself, at its very start, so that drivers see it
		}
		if (W.Route.Num() > 0)
		{
			W.Route.Pop(EAllowShrinking::No);
		}
		W.Way = Choice;
		W.Dir = int8(Dir);
		W.S = Dir > 0 ? 0 : Net.Ways[Choice].Length;
		const float Half = FMath::Max(Net.Ways[Choice].Width / 2 - .3f, 0.f);
		W.SideGoal = FMath::Clamp(W.SideGoal, -Half, Half);
	}

	void FSim::Walk(int32 Index)
	{
		FWalker& W = Walkers[Index];
		W.Last = W.Pose;
		const FWay& Way = Net.Ways[W.Way];
		float Want = W.Pace;
		switch (W.State)
		{
		case EWalk::Held:
			W.Speed = 0;
			return;
		case EWalk::Down:
		case EWalk::Standing:
		case EWalk::Sitting:
			W.Speed = 0;
			W.Timer -= Step;
			if (W.Timer <= 0)
			{
				W.State = EWalk::Walking;
				W.Stand = INDEX_NONE;
			}
			return;
		case EWalk::Waiting:
			W.Timer += Step;
			W.Stuck += Step;
			W.Speed = 0;
			// turn to the road and look
			if (W.Timer > .6f && MayCross(W, W.Way, W.Dir))
			{
				W.State = EWalk::Walking;
				W.Stuck = 0;
				++Counts.Crossings;
			}
			SetPose(W);
			return;
		case EWalk::Fleeing:
			Want = 4.2f;
			W.Timer -= Step;
			if (W.Timer <= 0)
			{
				W.State = EWalk::Walking;
				W.Timer = 0;
			}
			break;
		default:
			break;
		}

		const float Half = FMath::Max(Way.Width / 2 - .3f, 0.f);
		if (Way.Kind == EWay::Steps)
		{
			Want *= .65f;
		}
		else if (Way.Kind == EWay::Crossing)
		{
			Want *= 1.15f;
		}
		if (!W.bGhost)
		{
			// others on the same way
			const FVector2f Dir(FMath::Cos(W.Pose.Yaw), FMath::Sin(W.Pose.Yaw));
			for (int32 o = WayHead[W.Way]; o != INDEX_NONE; o = WalkerNext[o])
			{
				const FWalker& O = Walkers[o];
				if (o == Index || o == W.Partner)
				{
					continue;
				}
				const float To = (O.S - W.S) * W.Dir;
				const float Theirs = O.Side * (O.Dir == W.Dir ? 1 : -1);
				if (To <= 0 || To > 4 || FMath::Abs(Theirs - W.SideGoal) > .62f)
				{
					continue;
				}
				// pass on the free side; if there is none, wait behind
				const float A = Theirs + .7f, B = Theirs - .7f;
				if (A <= Half + .25f)
				{
					W.SideGoal = A;
				}
				else if (B >= -Half - .25f)
				{
					W.SideGoal = B;
				}
				else if (To < 1.1f)
				{
					Want = O.Dir == W.Dir ? FMath::Min(Want, O.Speed) : Want * .5f;
				}
			}
			// the player and vehicles
			for (const FObstacle& O : Obstacles)
			{
				const FVector2f D = Flat(O.P - W.Pose.P);
				const float Reach = O.HalfLength + 1.6f;
				if (FMath::Abs(O.P.Z - W.Pose.P.Z) > 2.5f)
				{
					continue;
				}
				const float Fast = O.Velocity.Size();
				if (O.Kind == FObstacle::EKind::Vehicle && Fast > 3)
				{
					// it comes straight at us: jump aside
					const FVector2f OD = O.Velocity * (1 / Fast);
					const float Along = Dot(D, OD) * -1;
					const float Across = Dot(D * -1.f, RightOf(OD));
					if (Along > 0 && Along < Fast * 1.3f + O.HalfLength && FMath::Abs(Across) < O.HalfWidth + .8f)
					{
						const FVector2f Jump = RightOf(OD) * ((Across >= 0 ? 1 : -1) * 4.f * Step);
						W.Pose.P += FVector3f(Jump.X, Jump.Y, 0);
						if (W.State != EWalk::Fleeing)
						{
							W.State = EWalk::Fleeing;
							W.Timer = 3;
							W.Fear = Flat(O.P);
							TurnFromFear(W);
						}
					}
				}
				if (D.SizeSquared() < Reach * Reach && Dot(D, Dir) > .1f)
				{
					const float Off = Dot(D, RightOf(Dir));
					if (FMath::Abs(Off) < O.HalfWidth + .55f)
					{
						W.SideGoal = FMath::Clamp(W.Side + (Off > 0 ? -.8f : .8f), -Half - .3f, Half + .3f);
						Want = D.Size() < O.HalfWidth + .75f ? 0 : FMath::Min(Want, .8f);
					}
				}
			}
			// vehicles: wait until they are out of the way, walk round those that stay
			const FVector2f Next = Flat(W.Pose.P) + Dir * .75f;
			const int32 CX = FMath::FloorToInt32(Next.X / CellSize), CY = FMath::FloorToInt32(Next.Y / CellSize);
			for (int32 Y = CY - 1; Y <= CY + 1; ++Y)
			{
				for (int32 X = CX - 1; X <= CX + 1; ++X)
				{
					for (int32 b = Cells[CellOf(X, Y)]; b != INDEX_NONE; b = Bodies[b].Next)
					{
						const FBody& O = Bodies[b];
						if (O.Walker != INDEX_NONE && O.Walker != Index && FMath::Abs(O.Z - W.Pose.P.Z) < 1)
						{
							// nobody walks through somebody else, whatever way that one is on
							const FVector2f Apart = Flat(W.Pose.P) - O.P;
							const float Gap = Apart.Size();
							if (Gap < .52f)
							{
								const FVector2f Right = RightOf(Dir);
								const float Side = Dot(Apart, Right);
								const float Push = FMath::Min((.52f - Gap) * .5f, .08f) * (Side > .02f || (Side > -.02f && Index > O.Walker) ? 1.f : -1.f);
								W.Pose.P += FVector3f(Right.X * Push, Right.Y * Push, 0);
								Want = Dot(Apart, Dir) < -.2f ? FMath::Min(Want, .7f) : Want;
							}
							continue;
						}
						if (O.Vehicle == INDEX_NONE || FMath::Abs(O.Z - W.Pose.P.Z) > 2.5f || (O.P - Next).SizeSquared() > 64)
						{
							continue;
						}
						const FVector2f To = Next - O.P;
						const float Fast = Dot(O.Velocity, O.Dir);
						const FVector2f Right = RightOf(O.Dir);
						if (FMath::Abs(Fast) > .8f)
						{
							// also where it will be in a moment
							const float Along = Dot(To, O.Dir);
							if (Along > -O.HalfLength - .35f + FMath::Min(Fast, 0.f) && Along < O.HalfLength + .35f + FMath::Max(Fast, 0.f)
								&& FMath::Abs(Dot(To, Right)) < O.HalfWidth + .35f)
							{
								Want = 0;
							}
							continue;
						}
						// it stands: slide along its side
						const FVector2f Mine = Flat(W.Pose.P) - O.P;
						const float U = Dot(Mine, O.Dir), V = Dot(Mine, Right);
						const float OutU = O.HalfLength + .33f - FMath::Abs(U), OutV = O.HalfWidth + .33f - FMath::Abs(V);
						if (OutU > 0 && OutV > 0)
						{
							const float Along = 1.f * Step;
							const FVector2f Slide = OutU < OutV
								? O.Dir * ((U >= 0 ? 1 : -1) * FMath::Min(OutU, .1f)) + Right * (V >= 0 ? Along : -Along)
								: Right * ((V >= 0 ? 1 : -1) * FMath::Min(OutV, .1f)) + O.Dir * (Dot(Dir, O.Dir) >= 0 ? Along : -Along);
							W.Pose.P += FVector3f(Slide.X, Slide.Y, 0);
						}
					}
				}
			}
			// do not run ahead of the own feet
			if ((Flat(Net.OnWay(W.Way, W.S).P) - Flat(W.Pose.P)).SizeSquared() > 2.5f * 2.5f)
			{
				Want = 0;
			}
			if (W.Partner != INDEX_NONE)
			{
				// side by side; the second one follows the first
				FWalker& O = Walkers[W.Partner];
				if ((O.Pose.P - W.Pose.P).Size() > 8)
				{
					W.Partner = O.Partner = INDEX_NONE;		// lost each other
				}
				else if (W.PartnerSide != 0 && O.Way == W.Way && O.Dir == W.Dir)
				{
					// where it is narrow, one behind the other
					const bool bBeside = O.SideGoal + .68f <= Half + .2f, bOther = O.SideGoal - .68f >= -Half - .2f;
					W.SideGoal = bBeside ? O.SideGoal + .68f : bOther ? O.SideGoal - .68f : O.SideGoal;
					const float Gap = (O.S - W.S) * W.Dir - (bBeside || bOther ? 0.f : .85f);
					Want = FMath::Min(Want > 0 ? 2.2f : 0.f, FMath::Clamp(O.Speed + Gap * .8f, 0.f, 2.2f));
				}
			}
		}
		W.Speed += FMath::Clamp(Want - W.Speed, -3 * Step, 2 * Step);
		W.Side += FMath::Clamp(W.SideGoal - W.Side, -.5f * Step, .5f * Step);
		W.S += W.Speed * W.Dir * Step;
		W.Stuck = W.Speed < .15f ? W.Stuck + Step : 0;
		Counts.Walked += W.Speed * Step / 1000;
		if (W.bKeep && W.Route.Num() == 0 && (W.Dir > 0 ? W.S >= W.RouteEnd : W.S <= W.RouteEnd))
		{
			W.S = W.RouteEnd;
			W.bDone = true;
			W.Speed = 0;
		}
		else if (W.S < 0 || W.S > Way.Length)
		{
			NextWay(W);
		}
		SetPose(W);
	}

	bool FSim::RouteOnFoot(int32 FromWay, float FromS, int32 ToWay, float ToS, TArray<int32>& Route, float& Length) const
	{
		Route.Reset();
		if (FromWay == ToWay)
		{
			Length = FMath::Abs(FromS - ToS);
			return true;
		}
		// metres that a way counts as. A crossing costs some extra ones: people walk a bit further to a painted one
		const auto CostOf = [](const FWay& Way, float Metres)
		{
			static constexpr float Costs[] = { 1, 1.6f, 1.15f, 1, 1.4f };
			return Metres * Costs[int32(Way.Kind)] + (Way.Kind != EWay::Crossing ? 0 : Way.bMarked ? 2.f : 8.f);
		};
		struct FOpen
		{
			float Guess, Cost;
			int32 Node;
			bool operator<(const FOpen& O) const { return Guess < O.Guess; }
		};
		struct FSeen
		{
			float Cost;
			int32 Way;
		};
		TArray<FOpen> Open;
		TMap<int32, FSeen> Seen;
		const FWay& First = Net.Ways[FromWay];
		const FWay& Last = Net.Ways[ToWay];
		const FVector2f Goal = Flat(Net.OnWay(ToWay, ToS).P);
		const auto Reach = [&](int32 Node, float Cost, int32 Way)
		{
			FSeen* Old = Seen.Find(Node);
			if (Old && Old->Cost <= Cost)
			{
				return;
			}
			Seen.Add(Node, FSeen{ Cost, Way });
			Open.HeapPush(FOpen{ Cost + (Flat(Net.Nodes[Node]) - Goal).Size(), Cost, Node });
		};
		Reach(First.A, CostOf(First, FromS), FromWay);
		Reach(First.B, CostOf(First, First.Length - FromS), FromWay);
		float Best = 1e9f;
		int32 BestNode = INDEX_NONE;
		while (Open.Num() > 0)
		{
			FOpen Top;
			Open.HeapPop(Top, EAllowShrinking::No);
			if (Top.Guess >= Best)
			{
				break;
			}
			if (Top.Cost > Seen[Top.Node].Cost)
			{
				continue;
			}
			for (const int32 End : { 0, 1 })
			{
				if ((End ? Last.B : Last.A) == Top.Node)
				{
					const float Cost = Top.Cost + CostOf(Last, End ? Last.Length - ToS : ToS);
					if (Cost < Best)
					{
						Best = Cost;
						BestNode = Top.Node;
					}
				}
			}
			for (int32 i = Net.FirstNodeWay[Top.Node]; i < Net.FirstNodeWay[Top.Node + 1]; ++i)
			{
				const FWay& Way = Net.Ways[Net.NodeWay[i]];
				Reach(Way.A == Top.Node ? Way.B : Way.A, Top.Cost + CostOf(Way, Way.Length), Net.NodeWay[i]);
			}
		}
		if (BestNode == INDEX_NONE)
		{
			return false;
		}
		Route.Add(ToWay);
		Length = Net.Nodes[BestNode].X * 0 + (Last.A == BestNode ? ToS : Last.Length - ToS);
		int32 Node = BestNode;
		while (Seen[Node].Way != FromWay)
		{
			const int32 Way = Seen[Node].Way;
			Route.Add(Way);
			Length += Net.Ways[Way].Length;
			Node = Net.Ways[Way].A == Node ? Net.Ways[Way].B : Net.Ways[Way].A;
		}
		Length += Node == First.A ? FromS : First.Length - FromS;
		return true;
	}

	void FSim::SendWalker(int32 Index, TArray<int32>&& Route, float RouteEnd)
	{
		FWalker& W = Walkers[Index];
		W.Route = MoveTemp(Route);
		W.RouteEnd = RouteEnd;
		W.bKeep = true;
		W.bDone = false;
		if (W.Route.Num() > 0)
		{
			// the end of the first way at which the route goes on
			const FWay& Way = Net.Ways[W.Way];
			const FWay& Next = Net.Ways[W.Route.Last()];
			const bool bB = Way.B == Next.A || Way.B == Next.B;
			const bool bA = Way.A == Next.A || Way.A == Next.B;
			W.Dir = bB && (!bA || W.S > Way.Length / 2) ? 1 : -1;
		}
		else
		{
			W.Dir = RouteEnd >= W.S ? 1 : -1;
		}
		if (W.State == EWalk::Standing || W.State == EWalk::Sitting)
		{
			W.State = EWalk::Walking;
		}
	}

	// ---- how many and where --------------------------------------------------------------------------

	void FSim::Populate(bool bFill)
	{
		const int32 Day = Now.bWeekend ? 1 : 0;
		const int32 Hour = FMath::Clamp(int32(Now.Hour), 0, 23);
		const float Within = Now.Hour - Hour;
		const auto ByHour = [&](const float (&Table_)[2][24])
		{
			return Table_[Day][Hour] * (1 - Within) + Table_[Day][(Hour + 1) % 24] * Within;
		};

		if ((Flat(NearCentre) - Flat(Centre)).SizeSquared() > 60 * 60)
		{
			NearCentre = Centre;
			const auto Factor = [this](const FVector2f& P)
			{
				float Out = 1;
				for (const FBusyArea& Area : Set.Areas)
				{
					Out *= (Area.P - P).SizeSquared() < Area.Radius * Area.Radius ? Area.Factor : 1.f;
				}
				return Out;
			};
			TArray<int32> All;
			Net.LanesNear(Flat(Centre), Set.VehicleRadius, All);
			NearLanes.Reset();
			NearLaneShare.Reset();
			for (const int32 i : All)
			{
				const FLane& Lane = Net.Lanes[i];
				const FVector2f P = Flat(Net.OnLane(i, Lane.Length / 2).P);
				if (!Lane.bPath && Lane.Length > 25 && (P - Flat(Centre)).SizeSquared() < Set.VehicleRadius * Set.VehicleRadius)
				{
					const float Speed = FMath::Max(Net.Points[Lane.First].Limit * .8f, 15.f);		// km/h
					NearLanes.Add(i);
					NearLaneShare.Add(Set.Flow[Lane.Class] * Factor(P) / Speed * Lane.Length / 1000);
				}
			}
			Net.WaysNear(Flat(Centre), Set.WalkerRadius, All);
			NearWays.Reset();
			NearWayShare.Reset();
			for (const int32 i : All)
			{
				const FWay& Way = Net.Ways[i];
				const FVector2f P = Flat(Net.OnWay(i, Way.Length / 2).P);
				if (Way.Kind != EWay::Crossing && (P - Flat(Centre)).SizeSquared() < Set.WalkerRadius * Set.WalkerRadius)
				{
					NearWays.Add(i);
					NearWayShare.Add(Set.WalkersPerKm[int32(Way.Kind)] * (Way.bTown ? Set.TownFactor : 1) * Factor(P) * Way.Length / 1000);
				}
			}
		}

		NumVehicles = 0;
		int32 NumParked = 0;
		int32 Anonymous = 0;
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			FVehicle& V = Vehicles[i];
			if (V.State == EDrive::Free)
			{
				continue;
			}
			const float Far = (Flat(V.Pose.P) - Flat(Centre)).Size();
			if (V.State == EDrive::Parked)
			{
				if (Far > Set.WalkerRadius * 1.6f && !V.bKeep && !IsSeen(V.Pose.P))
				{
					RemoveVehicle(i);
				}
				else
				{
					++NumParked;
				}
				continue;
			}
			NumVehicles += !V.bGhost;
			Anonymous += !V.bKeep;
			if (V.bKeep)
			{
				continue;
			}
			const bool bEnd = Net.Lanes[LaneOf(V)].NextCount == 0 && V.S > Net.Lanes[LaneOf(V)].Length - 4;
			if (V.State == EDrive::Driving && (IsAtGoal(i) || bEnd))
			{
				const FGoal* Goal = V.Goal != INDEX_NONE ? &Goals[V.Goal] : nullptr;
				if (Goal && Goal->Kind == EGoal::CarPark && IsAtGoal(i))
				{
					if (V.Place == INDEX_NONE)
					{
						ChooseGoal(V, false);		// the car park is full
					}
				}
				else if (!bEnd && V.Goal >= Net.Goals.Num() && V.Goal < Net.Goals.Num() + Net.Stops.Num())
				{
					// a bus that is about to stop
				}
				else if (!IsSeen(V.Pose.P))
				{
					++Counts.Finished;
					RemoveVehicle(i);
				}
				else if (V.Wait > 3 && bEnd)
				{
					TurnRound(V, i);
				}
				continue;
			}
			if (Far > Set.VehicleRadius * 1.15f && !IsSeen(V.Pose.P))
			{
				++Counts.Finished;
				RemoveVehicle(i);
			}
			else if (V.Stuck > 150 && V.State != EDrive::Left && !IsSeen(V.Pose.P))
			{
				++Counts.GivenUp;
				RemoveVehicle(i);
			}
			else if (V.State == EDrive::Left)
			{
				V.Wait += Step * 10;
				if (V.Wait > 240 && !IsSeen(V.Pose.P))
				{
					RemoveVehicle(i);
				}
			}
			else if (V.State == EDrive::Driving && V.Goal == INDEX_NONE)
			{
				ChooseGoal(V, false);
			}
		}

		// vehicles
		float Total = 0;
		for (const float Share : NearLaneShare)
		{
			Total += Share;
		}
		const float Level = ByHour(Set.FlowHours);
		const int32 Want = Set.bFull ? Set.MostVehicles : FMath::Min(FMath::RoundToInt32(Total * Level), Set.MostVehicles);
		int32 Tries = bFill ? Want * 6 : 5;
		while (Anonymous < Want && Tries-- > 0 && NearLanes.Num() > 0)
		{
			float Pick = Random.FRand() * Total;
			int32 Which = 0;
			while (Which + 1 < NearLanes.Num() && (Pick -= NearLaneShare[Which]) > 0)
			{
				++Which;
			}
			const int32 LaneIndex = NearLanes[Which];
			const FLane& Lane = Net.Lanes[LaneIndex];
			// what drives here at this time
			float Sum = 0;
			TArray<float> Weights;
			for (const FKind& Kind : Set.Kinds)
			{
				float Weight = ByHour(Kind.Hours) * Kind.Months[Now.Month] * Kind.Classes[Lane.Class] * (1 + (Kind.Wet - 1) * Now.Wet);
				Weight = MayUse(LaneIndex, Kind.Roads) ? Weight : 0;
				Weights.Add(Weight);
				Sum += Weight;
			}
			if (Sum <= 0)
			{
				continue;
			}
			float PickKind = Random.FRand() * Sum;
			int32 Kind = 0;
			while (Kind + 1 < Weights.Num() && (PickKind -= Weights[Kind]) > 0)
			{
				++Kind;
			}
			const float Length = Set.Kinds[Kind].Length;
			if (Lane.Length < Length + 20)
			{
				continue;
			}
			const float S = Random.FRandRange(Length + 1, Lane.Length - 12);
			const FVector3f P = Net.OnLane(LaneIndex, S).P;
			const float Far = (Flat(P) - Flat(Centre)).Size();
			// not where somebody sees it, and beside the player only when the area is filled
			if (!bFill && (IsSeen(P) || Far < 250))
			{
				continue;
			}
			// nor in the face of somebody who is overtaking there
			bool bPassing = false;
			for (const int32 Here : { LaneIndex, Lane.Opposite })
			{
				for (int32 e = Here != INDEX_NONE ? LaneHead[Here] : INDEX_NONE; e != INDEX_NONE; e = Entries[e].Next)
				{
					bPassing |= Vehicles[Entries[e].Vehicle].Passing != INDEX_NONE;
				}
			}
			const int32 New = bPassing ? INDEX_NONE : AddVehicle(Kind, LaneIndex, S, INDEX_NONE);
			if (New == INDEX_NONE)
			{
				continue;
			}
			ChooseGoal(Vehicles[New], true);
			++Anonymous;
			++NumVehicles;
			++Counts.Spawned;
		}

		// parked cars, and some of them leave
		const float Taken = Set.Parked * FMath::Clamp(.35f + Level, .35f, 1.f);
		const int32 Lots = Net.LotFirst.Num() - 1;
		for (int32 Lot = 0; Lot < Lots; ++Lot)
		{
			const int32 From = Net.LotFirst[Lot], To = Net.LotFirst[Lot + 1];
			if (From >= To)
			{
				continue;
			}
			const FVector3f P = Net.Places[From].P;
			const float Far = (Flat(P) - Flat(Centre)).Size();
			if (Far > Set.WalkerRadius * 1.5f)
			{
				continue;
			}
			int32 Used = 0;
			for (int32 i = From; i < To; ++i)
			{
				Used += PlaceUser[i] != INDEX_NONE;
			}
			if (Used == 0 && NumParked < 80 && (bFill || !IsSeen(P)))
			{
				for (int32 i = From; i < To; ++i)
				{
					if (Random.FRand() > Taken || NumParked >= 80)
					{
						continue;
					}
					// somebody else, for example a vehicle of the game, may stand there already
					const FPlace& Here = Net.Places[i];
					bool bFree = true;
					for (const FObstacle& O : Obstacles)
					{
						bFree &= FMath::Abs(O.P.Z - Here.P.Z) > 3 || !Touch(Flat(O.P), Heading(O.Yaw), O.HalfLength + .3f, O.HalfWidth + .3f, Flat(Here.P), Heading(Here.Yaw), 2.5f, 1.f);
					}
					if (!bFree)
					{
						continue;
					}
					// only cars and what has two wheels
					const auto Share = [&](const FKind& K)
					{
						return K.Roads == ERoads::Car && K.Length <= 5 ? ByHour(K.Hours) * K.Months[Now.Month] : 0.f;
					};
					float Sum = 0;
					for (const FKind& K : Set.Kinds)
					{
						Sum += Share(K);
					}
					float Pick = Random.FRand() * Sum;
					int32 Kind = 0;
					while (Kind + 1 < Set.Kinds.Num() && (Pick -= Share(Set.Kinds[Kind])) > 0)
					{
						++Kind;
					}
					const int32 New = AddVehicle(Kind, Net.Places[i].Lane, Net.Places[i].At, INDEX_NONE, true);
					FVehicle& V = Vehicles[New];
					V.State = EDrive::Parked;
					V.Place = i;
					V.Speed = 0;
					V.Pose.P = Net.Places[i].P;
					V.Pose.Yaw = Net.Places[i].Yaw;
					V.Pose.Pitch = 0;
					V.Last = V.Pose;
					PlaceUser[i] = New;
					++NumParked;
				}
			}
			else if (Used > 0 && !bFill && LotUser[Lot] == INDEX_NONE && Random.FRand() < Level * Used * .0008f && Anonymous < Set.MostVehicles)
			{
				const int32 i = From + Random.RandHelper(To - From);
				if (PlaceUser[i] != INDEX_NONE && Vehicles[PlaceUser[i]].State == EDrive::Parked && !Vehicles[PlaceUser[i]].bKeep)
				{
					LeavePlace(PlaceUser[i]);
				}
			}
		}

		// people
		NumWalkers = 0;
		Anonymous = 0;
		for (int32 i = 0; i < Walkers.Num(); ++i)
		{
			FWalker& W = Walkers[i];
			if (W.State == EWalk::Free)
			{
				continue;
			}
			if (!W.bKeep && (Flat(W.Pose.P) - Flat(Centre)).Size() > Set.WalkerRadius * 1.15f && !IsSeen(W.Pose.P))
			{
				RemoveWalker(i);
				continue;
			}
			NumWalkers += !W.bGhost;
			Anonymous += !W.bKeep;
			// somebody stops to look around, but not on the road
			if (!W.bKeep && W.State == EWalk::Walking && W.Partner == INDEX_NONE && Net.Ways[W.Way].bTown && Net.Ways[W.Way].Kind != EWay::Crossing && Random.FRand() < .004f)
			{
				W.State = EWalk::Standing;
				W.Timer = Random.FRandRange(5.f, 40.f);
			}
		}
		WaitForBuses(bFill, ByHour(Set.WalkerHours));
		Total = 0;
		for (const float Share : NearWayShare)
		{
			Total += Share;
		}
		const int32 WantWalkers = Set.bFull ? Set.MostWalkers : FMath::Min(FMath::RoundToInt32(Total * ByHour(Set.WalkerHours) * (1 + (Set.WalkerWet - 1) * Now.Wet)), Set.MostWalkers);
		Tries = bFill ? WantWalkers * 4 : 5;
		while (Anonymous < WantWalkers && Tries-- > 0 && NearWays.Num() > 0)
		{
			float Pick = Random.FRand() * Total;
			int32 Which = 0;
			while (Which + 1 < NearWays.Num() && (Pick -= NearWayShare[Which]) > 0)
			{
				++Which;
			}
			const int32 Way = NearWays[Which];
			const float S = Random.FRand() * Net.Ways[Way].Length;
			const FVector3f P = Net.OnWay(Way, S).P;
			if (!bFill && (IsSeen(P) || (EyeDir.SizeSquared() > .1f && (P - Eye).Size() < 60)))
			{
				continue;
			}
			const int32 Dir = Random.FRand() < .5f ? 1 : -1;
			const int32 New = AddWalker(Way, S, Dir);
			++Anonymous;
			++NumWalkers;
			if (Random.FRand() < .3f && Net.Ways[Way].Width > 1.2f)
			{
				// two together
				const int32 Second = AddWalker(Way, FMath::Clamp(S - .2f * Dir, 0.f, Net.Ways[Way].Length), Dir);
				FWalker& A = Walkers[New];
				FWalker& B = Walkers[Second];
				A.Partner = Second;
				B.Partner = New;
				B.PartnerSide = 1;
				B.Pace = A.Pace;
				A.Side = A.SideGoal = -.32f;
				B.Side = B.SideGoal = .32f;
				SetPose(A, true);
				SetPose(B, true);
				++Anonymous;
				++NumWalkers;
			}
		}
	}

	void FSim::WaitForBuses(bool bFill, float Level)
	{
		for (int32 i = 0; i < Net.Stops.Num(); ++i)
		{
			const FStop& Stop = Net.Stops[i];
			if (Stop.Way == INDEX_NONE || (Flat(Stop.P) - Flat(Centre)).SizeSquared() > Set.WalkerRadius * Set.WalkerRadius
				|| (!bFill && (Random.FRand() > .01f || IsSeen(Stop.P))))
			{
				continue;
			}
			int32 Waiting = 0;
			for (const FWalker& W : Walkers)
			{
				Waiting += W.State != EWalk::Free && W.Stand == i;
			}
			const int32 Want = FMath::Min(FMath::RoundToInt32(Level * Random.FRandRange(0.f, 4.f)), 4);
			for (; Waiting < Want && NumWalkers < Set.MostWalkers; ++Waiting)
			{
				const float S = FMath::Clamp(Stop.WayAt - 1 - Waiting * 1.1f, 0.f, Net.Ways[Stop.Way].Length);
				FWalker& W = Walkers[AddWalker(Stop.Way, S, Random.FRand() < .5f ? 1 : -1)];
				W.State = EWalk::Standing;
				W.Stand = i;
				W.Timer = Random.FRandRange(60.f, 500.f);
				++NumWalkers;
			}
		}
	}

	void FSim::Fill()
	{
		NearCentre = FVector3f(1e9f, 0, 0);
		bAtOnce = true;
		Populate(true);
		bAtOnce = false;
	}

	// ---- one step ------------------------------------------------------------------------------------

	void FSim::Tick()
	{
		Time += Step;
		FinishTables();
		if (bPopulate && Steps % 10 == 0)
		{
			Populate(false);
		}
		++Steps;
		Sort();
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			if (Vehicles[i].bBlueLight && Vehicles[i].State == EDrive::Driving && !Vehicles[i].bGhost)
			{
				Vehicles[i].Lights |= LightBlue;
				MakeWay(i);
			}
		}
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			if (Vehicles[i].State == EDrive::Driving)
			{
				Drive(i);
			}
		}
		for (int32 i = 0; i < Vehicles.Num(); ++i)
		{
			FVehicle& V = Vehicles[i];
			if (V.State == EDrive::Moving)
			{
				DriveManoeuvre(i);
			}
			else if (V.State == EDrive::Driving)
			{
				Advance(i);
				// motorways: back to the right hand lane, and the lane that the route needs
				const FLane& Lane = Net.Lanes[LaneOf(V)];
				if ((Lane.Left != INDEX_NONE || Lane.Right != INDEX_NONE) && (Steps + i) % 20 == 0)
				{
					const FTable* Way = V.Goal != INDEX_NONE ? Table(V.Goal, KindOf(V).Roads) : nullptr;
					const uint8 Choice = Way ? Way->Choice[LaneOf(V)] : 0;
					if (Choice == ToLeft && Lane.Length - V.S < 400)
					{
						ChangeLane(V, i, Lane.Left);
					}
					else if (Choice == ToRight || (Lane.Right != INDEX_NONE && Lane.Length - V.S > 400))
					{
						ChangeLane(V, i, Lane.Right);
					}
				}
				// into the car park
				if (V.Goal != INDEX_NONE && Goals[V.Goal].Kind == EGoal::CarPark && LaneOf(V) == Goals[V.Goal].Lane && !V.bGhost)
				{
					if (V.S - KindOf(V).Length / 2 > Goals[V.Goal].At + 3)
					{
						// the entrance is behind it, for example because it has just come out there
						if (V.Place != INDEX_NONE)
						{
							PlaceUser[V.Place] = INDEX_NONE;
							V.Place = INDEX_NONE;
						}
						ChooseGoal(V, false);
					}
					else if (V.Place == INDEX_NONE)
					{
						for (int32 p = 0; p < Net.Places.Num(); ++p)
						{
							if (Net.Places[p].Lane == Goals[V.Goal].Lane && FMath::Abs(Net.Places[p].At - Goals[V.Goal].At) < .5f && PlaceUser[p] == INDEX_NONE)
							{
								V.Place = p;
								PlaceUser[p] = i;
								break;
							}
						}
						if (V.Place == INDEX_NONE)
						{
							ChooseGoal(V, false);
						}
					}
					else if (V.S - KindOf(V).Length / 2 >= Net.Places[V.Place].At - .3f)
					{
						StartParking(V, i);
					}
				}
			}
			else
			{
				V.Last = V.Pose;
			}
			if (V.State != EDrive::Free && V.State != EDrive::Parked && !V.bGhost && V.Speed < .3f)
			{
				Counts.HoldTime[int32(V.Hold)] += (Steps + i) % 20 == 0;
			}
		}
		for (int32 i = 0; i < Walkers.Num(); ++i)
		{
			if (Walkers[i].State != EWalk::Free)
			{
				Walk(i);
			}
		}
		FindHits();
	}
}
