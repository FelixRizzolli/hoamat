#pragma once

#include "CoreMinimal.h"

/**
 * The lanes, junction paths, foot paths and parking places of one area, as written by pipeline/lanes.py.
 * Metres; x east, y south, z up. Nothing here changes while the game runs.
 */
namespace HoamatTraffic
{
	enum class ETurn : uint8 { Straight, Right, Left };

	/** How traffic enters a junction */
	enum class EArm : uint8 { Free, Yield, Stop, RightFirst, Signal };

	enum class EWay : uint8 { Pavement, Verge, Path, Crossing, Steps };

	enum class EGoal : uint8 { Edge, End, CarPark };

	enum EPointFlags : uint8 { InTunnel = 1, OnBridge = 2, InTown = 4, HasPavement = 8 };

	// These records are read from the file as they are: keep them in step with pipeline/lanes_file.py.
	struct FLanePoint
	{
		FVector3f P;
		uint8 Width;	// of the whole road, 0.1 m
		uint8 Limit;	// km/h
		uint8 Bend;		// highest comfortable speed, 0.25 m/s
		uint8 Open;		// free sight for overtaking, 4 m
		uint8 Radius;	// of the bend, 0.5 m
		uint8 Flags;
		uint8 Pad[2];
	};

	struct FLane
	{
		int32 First, Count;
		float Length;
		int32 Road, Opposite, Left, Right;
		int32 FirstNext, NextCount;
		int32 Start, End;		// junctions
		int32 FirstConflict, ConflictCount;
		int32 From;				// of a junction path: the lane it comes from
		uint8 Class;			// 0 motorway ... 7 service
		uint8 bPath;			// inside a junction
		ETurn Turn;
		EArm Arm;
	};

	/** Two junction paths that touch: [From, To] on this one, [OtherFrom, OtherTo] on the other */
	struct FConflict
	{
		int32 Path;
		float From, To, OtherFrom, OtherTo;
		int32 Rule;				// 1 this one waits, 2 the other one waits, 0 whoever comes first; +4 both go the same way

		int32 Wait() const { return Rule & 3; }
		bool IsSameWay() const { return (Rule & 4) != 0; }
	};

	struct FJunction
	{
		FVector3f P;
		int32 Kind;
	};

	struct FWay
	{
		int32 A, B;
		int32 First, Count;
		float Length, Width;
		int32 FirstCross, CrossCount;
		EWay Kind;
		uint8 bMarked, bTown, Pad;
	};

	/** Where a crossing meets a lane */
	struct FCross
	{
		int32 Lane;
		float LaneAt, At;
		int32 Way;
	};

	struct FPlace
	{
		FVector3f P;
		float Yaw;
		int32 Lane;
		float At, Out;			// where a car leaves the lane and where it comes back to it
		int32 Lot;
		int32 Into[2], Back[2], Ahead[2];	// first point and number of points in WayPoints
	};

	struct FStand
	{
		int32 Way;
		float At;
		int32 Kind;				// 0 stand, 1 sit
	};

	struct FGoal
	{
		FVector3f P;
		int32 Lane;
		float At, Weight;
		EGoal Kind;
		uint8 Pad[3];
	};

	/** Where buses stop */
	struct FStop
	{
		int32 Lane = 0;
		float At = 0;			// front of the bus
		int32 Way = INDEX_NONE;	// where people wait
		float WayAt = 0;
		FVector3f P = FVector3f::ZeroVector;	// the post
	};

	/** Place and direction on a lane or way */
	struct FSpotOnLine
	{
		FVector3f P = FVector3f::ZeroVector;
		FVector2f Dir = FVector2f(1, 0);
		float Slope = 0;
		int32 Point = 0;		// index of the point before it
	};

	class FNetwork
	{
	public:
		TArray<FLanePoint> Points;
		TArray<FLane> Lanes;
		TArray<int32> Next;
		TArray<FConflict> Conflicts;
		TArray<FJunction> Junctions;
		TArray<FVector3f> Nodes;
		TArray<FWay> Ways;
		TArray<FVector3f> WayPoints;
		TArray<FCross> Crosses;
		TArray<FPlace> Places;
		TArray<FStand> Stands;
		TArray<FGoal> Goals;
		TArray<FStop> Stops;						// not in the file, see AddStop

		// worked out when loading
		TArray<float> PointAt, WayPointAt;			// running length
		TArray<float> MinWidth, MinRadius;			// of a lane
		TArray<float> StopBack;						// where a lane lies on another one before their junction: wait so far before its end
		TArray<int32> FirstPrev, Prev;				// lanes that lead to a lane
		TArray<int32> FirstLaneCross, LaneCross;	// crossings of a lane in driving order
		TArray<int32> FirstNodeWay, NodeWay;		// ways that meet at a node
		TArray<int32> LotFirst;						// first place of each lot; places of a lot follow each other

		/** False with a reason if the bytes are not a network of this version */
		bool Load(const uint8* Data, int64 Size, FString& Error);

		FSpotOnLine OnLane(int32 Lane, float S) const;
		FSpotOnLine OnWay(int32 Way, float S) const;
		FSpotOnLine OnPoints(int32 First, int32 Count, float S) const;
		float LengthOf(int32 First, int32 Count) const { return WayPointAt[First + Count - 1] - WayPointAt[First]; }

		/** Point of a lane before S */
		const FLanePoint& PointBefore(int32 Lane, float S) const;
		float WidthAt(int32 Lane, float S) const { return PointBefore(Lane, S).Width * .1f; }

		/** Nearest place on a lane that is no junction path. Height counts four times, so that bridges stay apart. */
		bool NearestLane(const FVector3f& P, float Reach, bool bNoMotorway, int32& Lane, float& S, const TFunction<bool(int32)>& Fits = nullptr) const;
		bool NearestWay(const FVector3f& P, float Reach, int32& Way, float& S) const;
		/** The middle of a lane or of a junction path passes closer than Reach */
		bool IsLaneWithin(const FVector3f& P, float Reach) const;

		/** Lanes or ways with a point in this circle */
		void LanesNear(const FVector2f& P, float Reach, TArray<int32>& Out) const;
		void WaysNear(const FVector2f& P, float Reach, TArray<int32>& Out) const;

		/** The points of a way on foot as FSim::RouteOnFoot gives it: the route is the list of ways after the first one, last one first */
		void RoutePoints(int32 FromWay, float FromS, int32 ToWay, float ToS, const TArray<int32>& Route, TArray<FVector3f>& Out) const;
		/** On the part of a road where vehicles drive; bCrossing: and there on a crossing for people */
		bool IsOnRoad(const FVector3f& P, bool& bCrossing) const;

		/** A bus stop beside the road, for the nearest lane that has it on its right. False: no such lane, or already one there. */
		bool AddStop(const FVector3f& P);

	private:
		struct FCells
		{
			float Size = 128;
			int32 X0 = 0, Y0 = 0, NX = 0, NY = 0;
			TArray<int32> First, Items;
		};
		FCells LaneCells, WayCells;

		void Finish();
		void FindStopBack();
		static void Fill(FCells& Cells, const TArray<FBox2f>& Boxes);
		static void Find(const FCells& Cells, const FVector2f& P, float Reach, TArray<int32>& Out);
	};
}
