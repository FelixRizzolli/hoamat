#include "HoamatLanes.h"

namespace HoamatTraffic
{
	static_assert(sizeof(FLanePoint) == 20 && sizeof(FLane) == 60 && sizeof(FConflict) == 24 && sizeof(FJunction) == 16
		&& sizeof(FWay) == 36 && sizeof(FCross) == 16 && sizeof(FPlace) == 56 && sizeof(FStand) == 12 && sizeof(FGoal) == 28,
		"Records must match pipeline/lanes_file.py");

	namespace
	{
		constexpr uint32 Magic = 0x4E4C4F48;
		constexpr uint32 Version = 4;

		struct FReader
		{
			const uint8* At;
			const uint8* End;

			template <typename T>
			bool Read(TArray<T>& Out, uint32 Count)
			{
				const int64 Bytes = int64(Count) * sizeof(T);
				if (End - At < Bytes)
				{
					return false;
				}
				Out.SetNumUninitialized(Count);
				FMemory::Memcpy(Out.GetData(), At, Bytes);
				At += Bytes;
				return true;
			}
		};

		/** Turns (key, value) pairs into the values of each key: First has one entry more than there are keys */
		void Group(int32 Keys, const TArray<FIntPoint>& Pairs, TArray<int32>& First, TArray<int32>& Values)
		{
			First.Init(0, Keys + 1);
			for (const FIntPoint& Pair : Pairs)
			{
				++First[Pair.X + 1];
			}
			for (int32 i = 0; i < Keys; ++i)
			{
				First[i + 1] += First[i];
			}
			TArray<int32> Fill = First;
			Values.SetNumUninitialized(Pairs.Num());
			for (const FIntPoint& Pair : Pairs)
			{
				Values[Fill[Pair.X]++] = Pair.Y;
			}
		}
	}

	bool FNetwork::Load(const uint8* Data, int64 Size, FString& Error)
	{
		FReader Reader{ Data, Data + Size };
		TArray<uint32> Head, Counts;
		if (!Reader.Read(Head, 3) || Head[0] != Magic)
		{
			Error = TEXT("not a lane file");
			return false;
		}
		if (Head[1] != Version || Head[2] != 12)
		{
			Error = TEXT("written by another version of pipeline/lanes.py");
			return false;
		}
		if (!Reader.Read(Counts, 12)
			|| !Reader.Read(Points, Counts[0]) || !Reader.Read(Lanes, Counts[1]) || !Reader.Read(Next, Counts[2])
			|| !Reader.Read(Conflicts, Counts[3]) || !Reader.Read(Junctions, Counts[4]) || !Reader.Read(Nodes, Counts[5])
			|| !Reader.Read(Ways, Counts[6]) || !Reader.Read(WayPoints, Counts[7]) || !Reader.Read(Crosses, Counts[8])
			|| !Reader.Read(Places, Counts[9]) || !Reader.Read(Stands, Counts[10]) || !Reader.Read(Goals, Counts[11]))
		{
			Error = TEXT("the lane file is cut off");
			return false;
		}
		Finish();
		return true;
	}

	void FNetwork::Finish()
	{
		for (const FLane& Lane : Lanes)
		{
			float Width = 100, Radius = 1000;
			for (int32 i = Lane.First; i < Lane.First + Lane.Count; ++i)
			{
				Width = FMath::Min(Width, Points[i].Width * .1f);
				Radius = FMath::Min(Radius, Points[i].Radius == 255 ? 1000.f : Points[i].Radius * .5f);
			}
			MinWidth.Add(Width);
			MinRadius.Add(Radius);
		}
		TArray<FBox2f> Boxes;
		const auto Measure = [&Boxes](auto& Items, auto&& PointOf, TArray<float>& Lengths, int32 Total)
		{
			Lengths.SetNumZeroed(Total);
			Boxes.Reset();
			for (auto& Item : Items)
			{
				FBox2f Box(ForceInit);
				float S = 0;
				for (int32 i = Item.First; i < Item.First + Item.Count; ++i)
				{
					const FVector3f P = PointOf(i);
					if (i > Item.First)
					{
						const FVector3f Last = PointOf(i - 1);
						S += FVector2f(P.X - Last.X, P.Y - Last.Y).Size();
					}
					Lengths[i] = S;
					Box += FVector2f(P.X, P.Y);
				}
				Item.Length = S;
				Boxes.Add(Box);
			}
		};
		Measure(Lanes, [this](int32 i) { return Points[i].P; }, PointAt, Points.Num());
		Fill(LaneCells, Boxes);
		Measure(Ways, [this](int32 i) { return WayPoints[i]; }, WayPointAt, WayPoints.Num());
		Fill(WayCells, Boxes);
		for (const FPlace& Place : Places)
		{
			for (const int32* Piece : { Place.Into, Place.Back, Place.Ahead })
			{
				for (int32 i = Piece[0] + 1; i < Piece[0] + Piece[1]; ++i)
				{
					const FVector3f D = WayPoints[i] - WayPoints[i - 1];
					WayPointAt[i] = WayPointAt[i - 1] + FVector2f(D.X, D.Y).Size();
				}
			}
		}

		TArray<FIntPoint> Pairs;
		for (int32 Lane = 0; Lane < Lanes.Num(); ++Lane)
		{
			for (int32 i = 0; i < Lanes[Lane].NextCount; ++i)
			{
				Pairs.Add(FIntPoint(Next[Lanes[Lane].FirstNext + i], Lane));
			}
		}
		Group(Lanes.Num(), Pairs, FirstPrev, Prev);

		Pairs.Reset();
		for (int32 i = 0; i < Crosses.Num(); ++i)
		{
			Pairs.Add(FIntPoint(Crosses[i].Lane, i));
		}
		Pairs.StableSort([this](const FIntPoint& A, const FIntPoint& B) { return Crosses[A.Y].LaneAt < Crosses[B.Y].LaneAt; });
		Group(Lanes.Num(), Pairs, FirstLaneCross, LaneCross);

		Pairs.Reset();
		for (int32 i = 0; i < Ways.Num(); ++i)
		{
			Pairs.Add(FIntPoint(Ways[i].A, i));
			Pairs.Add(FIntPoint(Ways[i].B, i));
		}
		Group(Nodes.Num(), Pairs, FirstNodeWay, NodeWay);

		LotFirst.Reset();
		for (int32 i = 0; i < Places.Num(); ++i)
		{
			while (LotFirst.Num() <= Places[i].Lot)
			{
				LotFirst.Add(i);
			}
		}
		LotFirst.Add(Places.Num());
		FindStopBack();
	}

	void FNetwork::FindStopBack()
	{
		StopBack.Init(0, Lanes.Num());
		TArray<FIntPoint> Pairs;
		for (int32 i = 0; i < Lanes.Num(); ++i)
		{
			if (!Lanes[i].bPath && Lanes[i].End >= 0 && Lanes[i].NextCount > 0)
			{
				Pairs.Add(FIntPoint(Lanes[i].End, i));
			}
		}
		TArray<int32> First, Into;
		Group(Junctions.Num(), Pairs, First, Into);
		for (int32 j = 0; j < Junctions.Num(); ++j)
		{
			for (int32 a = First[j]; a < First[j + 1]; ++a)
			{
				const FLane& A = Lanes[Into[a]];
				const bool bFree = Lanes[Next[A.FirstNext]].Arm == EArm::Free;
				for (int32 b = First[j]; b < First[j + 1]; ++b)
				{
					const FLane& B = Lanes[Into[b]];
					const bool bOtherFree = Lanes[Next[B.FirstNext]].Arm == EArm::Free;
					// the one that gives way stays back, of two equal ones always the same
					if (a == b || A.Road == B.Road || A.Left == Into[b] || A.Right == Into[b] || (bFree != bOtherFree ? bFree : a < b))
					{
						continue;
					}
					for (float Back = 1; Back < FMath::Min(45.f, A.Length - 8); Back += 1.5f)
					{
						const FVector3f P = OnLane(Into[a], A.Length - Back).P;
						float Best = 1e9f;
						for (float Other = 0; Other < FMath::Min(Back + 8, B.Length); Other += 1.5f)
						{
							const FVector3f D = OnLane(Into[b], B.Length - Other).P - P;
							Best = FMath::Min(Best, D.X * D.X + D.Y * D.Y + D.Z * D.Z);
						}
						if (Best > 2.7f * 2.7f)
						{
							break;
						}
						StopBack[Into[a]] = FMath::Max(StopBack[Into[a]], Back + 1.5f);
					}
				}
			}
		}
	}

	void FNetwork::Fill(FCells& Cells, const TArray<FBox2f>& Boxes)
	{
		FBox2f All(ForceInit);
		for (const FBox2f& Box : Boxes)
		{
			All += Box;
		}
		if (!All.bIsValid)
		{
			return;
		}
		Cells.X0 = FMath::FloorToInt32(All.Min.X / Cells.Size);
		Cells.Y0 = FMath::FloorToInt32(All.Min.Y / Cells.Size);
		Cells.NX = FMath::FloorToInt32(All.Max.X / Cells.Size) - Cells.X0 + 1;
		Cells.NY = FMath::FloorToInt32(All.Max.Y / Cells.Size) - Cells.Y0 + 1;
		TArray<FIntPoint> Pairs;
		for (int32 i = 0; i < Boxes.Num(); ++i)
		{
			if (!Boxes[i].bIsValid)
			{
				continue;
			}
			for (int32 Y = FMath::FloorToInt32(Boxes[i].Min.Y / Cells.Size); Y <= FMath::FloorToInt32(Boxes[i].Max.Y / Cells.Size); ++Y)
			{
				for (int32 X = FMath::FloorToInt32(Boxes[i].Min.X / Cells.Size); X <= FMath::FloorToInt32(Boxes[i].Max.X / Cells.Size); ++X)
				{
					Pairs.Add(FIntPoint((Y - Cells.Y0) * Cells.NX + X - Cells.X0, i));
				}
			}
		}
		Group(Cells.NX * Cells.NY, Pairs, Cells.First, Cells.Items);
	}

	void FNetwork::Find(const FCells& Cells, const FVector2f& P, float Reach, TArray<int32>& Out)
	{
		Out.Reset();
		const int32 XA = FMath::Max(FMath::FloorToInt32((P.X - Reach) / Cells.Size) - Cells.X0, 0);
		const int32 XB = FMath::Min(FMath::FloorToInt32((P.X + Reach) / Cells.Size) - Cells.X0, Cells.NX - 1);
		const int32 YA = FMath::Max(FMath::FloorToInt32((P.Y - Reach) / Cells.Size) - Cells.Y0, 0);
		const int32 YB = FMath::Min(FMath::FloorToInt32((P.Y + Reach) / Cells.Size) - Cells.Y0, Cells.NY - 1);
		for (int32 Y = YA; Y <= YB; ++Y)
		{
			for (int32 X = XA; X <= XB; ++X)
			{
				const int32 Cell = Y * Cells.NX + X;
				for (int32 i = Cells.First[Cell]; i < Cells.First[Cell + 1]; ++i)
				{
					Out.Add(Cells.Items[i]);
				}
			}
		}
		Out.Sort();
		int32 Kept = 0;
		for (int32 i = 0; i < Out.Num(); ++i)
		{
			if (Kept == 0 || Out[Kept - 1] != Out[i])
			{
				Out[Kept++] = Out[i];
			}
		}
		Out.SetNum(Kept);
	}

	namespace
	{
		/** Index of the last of Count sorted lengths that is not above S, but never the last point */
		int32 Before(const float* At, int32 Count, float S)
		{
			int32 Low = 0;
			int32 High = Count - 1;
			while (High - Low > 1)
			{
				const int32 Middle = (Low + High) / 2;
				(At[Middle] <= S ? Low : High) = Middle;
			}
			return Low;
		}

		FSpotOnLine Between(const FVector3f& A, const FVector3f& B, float SA, float SB, float S)
		{
			FSpotOnLine Out;
			const float Length = FMath::Max(SB - SA, 1e-4f);
			const float T = FMath::Clamp((S - SA) / Length, 0.f, 1.f);
			Out.P = A + (B - A) * T;
			Out.Dir = FVector2f(B.X - A.X, B.Y - A.Y) * (1 / Length);
			Out.Slope = (B.Z - A.Z) / Length;
			return Out;
		}

		/** Nearest place on a line to P */
		float Nearest(const FVector3f& A, const FVector3f& B, const FVector3f& P, float& Share)
		{
			const FVector3f D = B - A;
			Share = FMath::Clamp(((P.X - A.X) * D.X + (P.Y - A.Y) * D.Y) / FMath::Max(D.X * D.X + D.Y * D.Y, 1e-6f), 0.f, 1.f);
			const FVector3f Q = A + D * Share - P;
			return Q.X * Q.X + Q.Y * Q.Y + 16 * Q.Z * Q.Z;
		}
	}

	FSpotOnLine FNetwork::OnLane(int32 Lane, float S) const
	{
		const FLane& L = Lanes[Lane];
		if (L.Count < 2)
		{
			FSpotOnLine Out;
			Out.P = Points[L.First].P;
			Out.Point = L.First;
			return Out;
		}
		const int32 i = L.First + Before(&PointAt[L.First], L.Count, S);
		FSpotOnLine Out = Between(Points[i].P, Points[i + 1].P, PointAt[i], PointAt[i + 1], S);
		Out.Point = i;
		return Out;
	}

	FSpotOnLine FNetwork::OnPoints(int32 First, int32 Count, float S) const
	{
		const int32 i = First + Before(&WayPointAt[First], Count, S);
		FSpotOnLine Out = Between(WayPoints[i], WayPoints[i + 1], WayPointAt[i], WayPointAt[i + 1], S);
		Out.Point = i;
		return Out;
	}

	FSpotOnLine FNetwork::OnWay(int32 Way, float S) const
	{
		return OnPoints(Ways[Way].First, Ways[Way].Count, S);
	}

	const FLanePoint& FNetwork::PointBefore(int32 Lane, float S) const
	{
		const FLane& L = Lanes[Lane];
		return Points[L.First + (L.Count > 1 ? Before(&PointAt[L.First], L.Count, S) : 0)];
	}

	bool FNetwork::NearestLane(const FVector3f& P, float Reach, bool bNoMotorway, int32& Lane, float& S, const TFunction<bool(int32)>& Fits) const
	{
		TArray<int32> Near;
		LanesNear(FVector2f(P.X, P.Y), Reach, Near);
		float Best = Reach * Reach;
		Lane = INDEX_NONE;
		for (const int32 i : Near)
		{
			const FLane& L = Lanes[i];
			if (L.bPath || (bNoMotorway && L.Class == 0) || (Fits && !Fits(i)))
			{
				continue;
			}
			for (int32 k = L.First; k + 1 < L.First + L.Count; ++k)
			{
				float Share;
				const float D = Nearest(Points[k].P, Points[k + 1].P, P, Share);
				if (D < Best)
				{
					Best = D;
					Lane = i;
					S = PointAt[k] + Share * (PointAt[k + 1] - PointAt[k]);
				}
			}
		}
		return Lane != INDEX_NONE;
	}

	bool FNetwork::IsLaneWithin(const FVector3f& P, float Reach) const
	{
		TArray<int32> Near;
		LanesNear(FVector2f(P.X, P.Y), Reach, Near);
		for (const int32 i : Near)
		{
			const FLane& L = Lanes[i];
			for (int32 k = L.First; k + 1 < L.First + L.Count; ++k)
			{
				// what is above or below on a bridge does not count
				if (FMath::Abs(Points[k].P.Z - P.Z) > 4)
				{
					continue;
				}
				float Share;
				const FVector3f A(Points[k].P.X, Points[k].P.Y, 0), B(Points[k + 1].P.X, Points[k + 1].P.Y, 0);
				if (Nearest(A, B, FVector3f(P.X, P.Y, 0), Share) < Reach * Reach)
				{
					return true;
				}
			}
		}
		return false;
	}

	bool FNetwork::AddStop(const FVector3f& P)
	{
		constexpr float Reach = 14;
		TArray<int32> Near;
		LanesNear(FVector2f(P.X, P.Y), Reach, Near);
		FStop Stop;
		Stop.P = P;
		float Best = Reach * Reach;
		bool bFound = false;
		for (const int32 i : Near)
		{
			const FLane& L = Lanes[i];
			if (L.bPath || L.Class == 0 || L.Length < 20)
			{
				continue;
			}
			for (int32 k = L.First; k + 1 < L.First + L.Count; ++k)
			{
				const FVector3f& A = Points[k].P;
				const FVector3f D = Points[k + 1].P - A;
				float Share;
				const float Far = Nearest(A, Points[k + 1].P, P, Share);
				if (Far < Best && D.X * (P.Y - A.Y) - D.Y * (P.X - A.X) > 0)
				{
					Best = Far;
					bFound = true;
					Stop.Lane = i;
					// the front door is at the post; the bus stays clear of the junctions
					Stop.At = FMath::Clamp(PointAt[k] + Share * (PointAt[k + 1] - PointAt[k]) + 1.5f, FMath::Min(14.f, L.Length - 6), L.Length - 5);
				}
			}
		}
		if (!bFound)
		{
			return false;
		}
		for (const FStop& Other : Stops)
		{
			if (Other.Lane == Stop.Lane && FMath::Abs(Other.At - Stop.At) < 25)
			{
				return false;
			}
		}
		if (!NearestWay(P, 8, Stop.Way, Stop.WayAt))
		{
			Stop.Way = INDEX_NONE;
		}
		Stops.Add(Stop);
		return true;
	}

	bool FNetwork::NearestWay(const FVector3f& P, float Reach, int32& Way, float& S) const
	{
		TArray<int32> Near;
		WaysNear(FVector2f(P.X, P.Y), Reach, Near);
		float Best = Reach * Reach;
		Way = INDEX_NONE;
		for (const int32 i : Near)
		{
			const FWay& W = Ways[i];
			if (W.Kind == EWay::Crossing)
			{
				continue;
			}
			for (int32 k = W.First; k + 1 < W.First + W.Count; ++k)
			{
				float Share;
				const float D = Nearest(WayPoints[k], WayPoints[k + 1], P, Share);
				if (D < Best)
				{
					Best = D;
					Way = i;
					S = WayPointAt[k] + Share * (WayPointAt[k + 1] - WayPointAt[k]);
				}
			}
		}
		return Way != INDEX_NONE;
	}

	void FNetwork::RoutePoints(int32 FromWay, float FromS, int32 ToWay, float ToS, const TArray<int32>& Route, TArray<FVector3f>& Out) const
	{
		const auto Walk = [&](int32 Way, float A, float B)
		{
			const FWay& W = Ways[Way];
			Out.Add(OnWay(Way, A).P);
			for (int32 k = 0; k < W.Count; ++k)
			{
				const int32 i = W.First + (B > A ? k : W.Count - 1 - k);
				if (WayPointAt[i] > FMath::Min(A, B) && WayPointAt[i] < FMath::Max(A, B))
				{
					Out.Add(WayPoints[i]);
				}
			}
			Out.Add(OnWay(Way, B).P);
		};
		if (FromWay == ToWay)
		{
			Walk(FromWay, FromS, ToS);
			return;
		}
		// the end of the first way at which the route goes on, chosen as in FSim::SendWalker
		const FWay& First = Ways[FromWay];
		const FWay& Second = Ways[Route.Last()];
		const bool bB = First.B == Second.A || First.B == Second.B;
		const bool bA = First.A == Second.A || First.A == Second.B;
		const bool bToB = bB && (!bA || FromS > First.Length / 2);
		Walk(FromWay, FromS, bToB ? First.Length : 0);
		int32 Node = bToB ? First.B : First.A;
		for (int32 i = Route.Num() - 1; i >= 0; --i)
		{
			const FWay& W = Ways[Route[i]];
			const bool bFromA = W.A == Node;
			Walk(Route[i], bFromA ? 0 : W.Length, i == 0 ? ToS : bFromA ? W.Length : 0);
			Node = bFromA ? W.B : W.A;
		}
	}

	bool FNetwork::IsOnRoad(const FVector3f& P, bool& bCrossing) const
	{
		bCrossing = false;
		// within so many metres of the line, seen from above, and not on a bridge over it
		const auto IsNear = [&](const FVector3f& A, const FVector3f& B, float Reach)
		{
			const FVector2f D(B.X - A.X, B.Y - A.Y), To(P.X - A.X, P.Y - A.Y);
			const float Share = FMath::Clamp((To.X * D.X + To.Y * D.Y) / FMath::Max(D.SizeSquared(), 1e-6f), 0.f, 1.f);
			return (To - D * Share).SizeSquared() < Reach * Reach && FMath::Abs(A.Z + (B.Z - A.Z) * Share - P.Z) < 2.5f;
		};
		bool bRoad = false;
		TArray<int32> Near;
		LanesNear(FVector2f(P.X, P.Y), 8, Near);
		for (int32 n = 0; n < Near.Num() && !bRoad; ++n)
		{
			// the width is that of the whole road: each lane has its share of it
			const FLane& L = Lanes[Near[n]];
			const FLane& Of = L.bPath && L.From != INDEX_NONE ? Lanes[L.From] : L;
			int32 Side = 1;
			for (int32 i = Of.Left; i != INDEX_NONE && Side < 8; i = Lanes[i].Left)
			{
				++Side;
			}
			for (int32 i = Of.Right; i != INDEX_NONE && Side < 8; i = Lanes[i].Right)
			{
				++Side;
			}
			const float Share = .05f / (Side * (Of.Opposite != INDEX_NONE ? 2 : 1));
			for (int32 k = L.First; k + 1 < L.First + L.Count && !bRoad; ++k)
			{
				bRoad = IsNear(Points[k].P, Points[k + 1].P, Points[k].Width * Share);
			}
		}
		if (bRoad)
		{
			WaysNear(FVector2f(P.X, P.Y), 3, Near);
			for (const int32 i : Near)
			{
				const FWay& W = Ways[i];
				for (int32 k = W.First; k + 1 < W.First + W.Count && W.Kind == EWay::Crossing && !bCrossing; ++k)
				{
					bCrossing = IsNear(WayPoints[k], WayPoints[k + 1], W.Width / 2);
				}
			}
		}
		return bRoad;
	}

	void FNetwork::LanesNear(const FVector2f& P, float Reach, TArray<int32>& Out) const
	{
		Find(LaneCells, P, Reach, Out);
	}

	void FNetwork::WaysNear(const FVector2f& P, float Reach, TArray<int32>& Out) const
	{
		Find(WayCells, P, Reach, Out);
	}
}
