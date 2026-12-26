#pragma once

#include "HoamatLanes.h"
#include "Math/RandomStream.h"

/**
 * Traffic and passers-by on a FNetwork. Uses no engine object, so that an hour can be simulated in seconds
 * in a test. Metres, seconds, x east, y south, z up. The same seed and the same calls give the same result.
 */
namespace HoamatTraffic
{
	/** Which roads a vehicle may use and what they cost it */
	enum class ERoads : uint8 { Car, Bus, Slow, Rescue, Count };

	/** One kind of vehicle, from traffic.json */
	struct FKind
	{
		FName Name;
		float Length = 4.3f, Width = 1.8f, Height = 1.5f;
		float Wheelbase = 2.6f;
		float RearAxle = .8f;			// from the rear end
		float TopSpeed = 45;			// m/s
		float Pull = 2;					// m/s2
		float Brake = 2.5f;				// comfortable, m/s2
		float Bends = 1;				// speed in bends compared with a careful car
		ERoads Roads = ERoads::Car;
		bool bTwoWheels = false;
		bool bCalls = false;			// stops at bus stops
		float Hours[2][24] = {};		// share of the traffic on working days and at weekends
		float Months[12] = {};			// factor
		float Classes[8] = {};			// factor for each class of road
		float Wet = 1;					// factor in rain
	};

	/** More or less traffic around a place */
	struct FBusyArea
	{
		FVector2f P;
		float Radius = 0, Factor = 1;
	};

	struct FSettings
	{
		TArray<FKind> Kinds;
		TArray<FBusyArea> Areas;
		float Flow[8] = {};				// vehicles an hour in one lane, for each class of road, at the busiest hour
		float FlowHours[2][24] = {};
		int32 MostVehicles = 150, MostWalkers = 200;
		bool bFull = false;			// always as many as allowed, for measuring
		float VehicleRadius = 900, WalkerRadius = 260;
		float WalkersPerKm[5] = {};		// for each EWay
		float WalkerHours[2][24] = {};
		float TownFactor = 3, WalkerWet = .35f;
		float Parked = .55f;			// share of the parking places that is taken by day
		float HornAfter = 5;
	};

	/** Game time and weather, given by whoever owns them */
	struct FNow
	{
		float Hour = 9;
		int32 Month = 5;				// 0 to 11
		bool bWeekend = false;
		float Wet = 0;
	};

	/** The player on foot, the player's vehicle, wrecks, barriers: everything that traffic has to mind but does not move */
	struct FObstacle
	{
		enum class EKind : uint8 { Person, Vehicle, Thing };
		uint32 Id = 0;
		EKind Kind = EKind::Thing;
		FVector3f P = FVector3f::ZeroVector;
		float Yaw = 0;					// radians
		float HalfLength = .3f, HalfWidth = .3f;
		FVector2f Velocity = FVector2f::ZeroVector;
		bool bBlueLight = false;
	};

	enum class EDrive : uint8
	{
		Free,		// not in use
		Driving,
		Moving,		// along the points of a manoeuvre: parking, turning round
		Parked,
		Left,		// standing on the road without a driver: crashed or given up
		Away		// moved by somebody else, for example by the physics after a hit
	};

	/** Why a vehicle does not drive faster. For tests and for the drivers' temper. */
	enum class EHold : uint8 { Nothing, Leader, Junction, Signal, Crossing, Body, Narrow, Manoeuvre, Stop };

	enum ELights : uint8 { LightLeft = 1, LightRight = 2, LightBrake = 4, LightReverse = 8, LightBlue = 16 };

	struct FPose
	{
		FVector3f P = FVector3f::ZeroVector;	// on the ground, under the middle
		float Yaw = 0, Pitch = 0;				// radians, pitch up is positive
	};

	/** A path of its own, forwards and backwards, for parking and turning round */
	struct FManoeuvre
	{
		TArray<FVector3f> Points;
		TArray<float> At;
		int32 First[4] = {};				// first point of each piece; one entry more than pieces
		bool bBack[3] = {};
		int32 Pieces = 0, Piece = 0;
		float S = 0;
		int32 EndLane = INDEX_NONE;			// goes on here, or stays parked
		float EndAt = 0;
		FVector3f Shift = FVector3f::ZeroVector;	// from the path to where the vehicle was, fades out
		float Turn = 0;
	};

	struct FVehicle
	{
		static constexpr int32 PathMax = 20;

		EDrive State = EDrive::Free;
		EHold Hold = EHold::Nothing;
		uint8 Lights = 0;
		uint8 Kind = 0;
		uint8 Look = 0;						// colour and model variant
		bool bHorn = false;
		bool bBlueLight = false;
		bool bPanic = false;
		bool bPullOver = false;				// makes way
		bool bStopped = false;				// has stood at the stop line
		bool bKeep = false;					// is not removed by the population, belongs to a trip or a task
		bool bGhost = false;				// far away from everybody: moves, but minds nothing
		int8 PathCount = 0, On = 0;			// lanes from the one under the tail to the ones ahead, On is under the front
		int8 GrantedTo = -1;				// last lane of the path that it may enter
		int32 Path[PathMax] = {};
		uint32 Id = 0;
		float S = 0;						// front end on the lane Path[On]
		float Speed = 0, Push = 0;			// m/s, m/s2
		float Side = 0, SideRear = 0, SideGoal = 0;	// off the middle of the lane, right is positive
		float Haste = 1, Headway = 1.4f;	// the driver
		float Wait = 0, Stuck = 0, Slow = 0, Calm = 0;
		float GrantedAt = 0;				// when it was let into the junction ahead
		float Reverse = 0;					// metres to go back
		float Behind = 0;					// blue light: seconds in which those ahead drive on
		float Pushed = 0;					// seconds in which it may go first because a blue light is behind it
		float Around = 0;					// seconds in which it drives round something standing
		int32 Passing = INDEX_NONE;			// vehicle that it overtakes
		int32 Goal = INDEX_NONE;
		int32 Wish = INDEX_NONE;			// goal whose way is not known yet
		int32 Place = INDEX_NONE;			// parking place
		int32 LastStop = INDEX_NONE;		// bus stop where it stands or stood last
		float AtStop = 0;					// seconds that it still stands there
		int32 Watching = INDEX_NONE;		// vehicle in the way
		TSharedPtr<FManoeuvre> Moves;
		FPose Pose, Last;
	};

	enum class EWalk : uint8
	{
		Free,
		Walking,
		Waiting,	// for a gap in the traffic
		Standing,
		Sitting,
		Fleeing,
		Down,		// knocked over, gets up again
		Held		// stopped by somebody else, for example to talk
	};

	struct FWalker
	{
		EWalk State = EWalk::Free;
		uint8 Look = 0;
		bool bKeep = false, bGhost = false;
		bool bDone = false;					// has reached the end of its route
		int8 Dir = 1;
		int8 PartnerSide = 0;
		uint32 Id = 0;
		int32 Way = 0;
		float S = 0, Side = 0, SideGoal = 0;
		float Speed = 0, Pace = 1.35f;
		float Timer = 0, Stuck = 0;
		int32 Partner = INDEX_NONE;			// walks beside this one
		int32 Stand = INDEX_NONE;
		FVector2f Fear = FVector2f::ZeroVector;
		TArray<int32> Route;				// ways still to go, the next one last
		float RouteEnd = 0;					// length on the last way
		FPose Pose, Last;
	};

	/** What a test wants to know, counted since the start */
	struct FCounts
	{
		int32 Spawned = 0, Finished = 0, Overtaken = 0, Parked = 0, Unparked = 0, Turned = 0, WentBack = 0, WentRound = 0, BusStops = 0;
		int32 Collisions = 0;				// vehicles that touched
		int32 WalkersHit = 0;				// persons that were touched by a vehicle of the traffic
		int32 ObstaclesHit = 0;
		int32 OffRoad = 0;					// seconds that a vehicle spent beside the road
		int32 BlockedJunctions = 0;			// times that somebody stood in a junction for a minute
		int32 GivenUp = 0;					// vehicles removed because they could not go on
		int32 Meetings = 0;					// narrow places where one waited for the other
		int32 Crossings = 0, StopsForWalkers = 0;
		double Driven = 0, Walked = 0;		// km
		int32 HoldTime[8] = {};				// vehicle seconds of standing, by EHold
	};

	struct FHit
	{
		int32 A = INDEX_NONE, B = INDEX_NONE;		// vehicles
		int32 Walker = INDEX_NONE;
		uint32 Obstacle = 0;
		FVector3f P = FVector3f::ZeroVector;
		float Speed = 0;							// of the two against each other, m/s
	};

	/** Whether two boxes overlap: middle, direction, half length and half width of each */
	bool Touch(const FVector2f& PA, const FVector2f& DA, float LA, float WA, const FVector2f& PB, const FVector2f& DB, float LB, float WB);

	/** The quickest way to one goal from every lane */
	struct FTable
	{
		TArray<uint8> Choice;			// which of the next lanes; ToLeft, ToRight, NoWay
		TArray<uint16> Cost;			// quarter seconds
		int32 Version = -1;				// of the open roads; below 0 there is none
		bool bAsked = false;
	};

	/** A table that is worked out beside the game. Everything it needs is in here or never changes. */
	struct FTableJob
	{
		const FNetwork* Net = nullptr;
		TArray<uint8> Closed;			// per lane
		int32 Lane = 0;
		ERoads Roads = ERoads::Car;
		FTable Result;
		int32 Index = 0;				// in the list of tables
		int64 ReadyAt = 0;				// step in which it is used, however fast it was

		void Run();
	};

	class FSim
	{
	public:
		static constexpr float Step = .05f;

		FSim(const FNetwork& InNet, const FSettings& InSet, int32 Seed);

		// input
		FNow Now;
		TArray<FObstacle> Obstacles;		// set before every step
		FVector3f Centre = FVector3f::ZeroVector;
		FVector3f Eye = FVector3f::ZeroVector;		// nothing appears or vanishes where the camera sees it
		FVector2f EyeDir = FVector2f::ZeroVector;	// zero without a camera
		bool bPopulate = true;
		/** Set both to work out routes in other threads: starts one, and waits for one. The result is the same without. */
		TFunction<void(const TSharedPtr<FTableJob>&)> StartJob;
		TFunction<void(FTableJob&)> FinishJob;

		/** One step of Step seconds */
		void Tick();
		/** Fills the area around the centre at once, for the start of the game and after a jump */
		void Fill();

		// output
		TArray<FVehicle> Vehicles;
		TArray<FWalker> Walkers;
		TArray<FHit> Hits;					// of the last step
		FCounts Counts;
		double Time = 0;
		int32 NumVehicles = 0, NumWalkers = 0;	// that drive or walk

		// single vehicles and persons
		int32 AddVehicle(int32 Kind, int32 Lane, float S, int32 Goal, bool bForce = false);
		void RemoveVehicle(int32 Index);
		int32 AddWalker(int32 Way, float S, int32 Dir);
		void RemoveWalker(int32 Index);
		/** A goal at any place, for trips and tasks. Goals made this way are kept until ReleaseGoal. */
		int32 AddGoal(int32 Lane, float S);
		void ReleaseGoal(int32 Goal);
		void SetGoal(int32 Vehicle, int32 Goal);
		/** Asks for the way to a goal; true when it is known */
		bool Prepare(int32 Goal, ERoads Roads) { return Table(Goal, Roads) != nullptr; }
		bool IsAtGoal(int32 Vehicle) const;
		/** Seconds to the goal at free speed, below 0 without a way or while the way is not known yet */
		float TimeToGoal(int32 Lane, float S, int32 Goal, ERoads Roads);

		/** The nearest lane that such a vehicle can use */
		bool NearestLane(const FVector3f& P, float Reach, ERoads Roads, int32& Lane, float& S) const;
		bool RouteOnFoot(int32 FromWay, float FromS, int32 ToWay, float ToS, TArray<int32>& Route, float& Length) const;
		void SendWalker(int32 Walker, TArray<int32>&& Route, float RouteEnd);

		// chaos
		/** People run away and drivers lose their heads. Strength 0 to 1. */
		void Frighten(const FVector3f& P, float Radius, float Strength);
		/** The vehicle stays where it is and its driver gets out. Returns the driver, or INDEX_NONE. */
		int32 Abandon(int32 Vehicle, bool bFlee);
		void KnockDown(int32 Walker, float Seconds);
		/** The vehicle is moved by somebody else from now on: set its Pose and Speed before every step */
		void TakeOut(int32 Vehicle);
		/** Drives on by itself. False if it does not stand on its lane, in the direction of the traffic. */
		bool Rejoin(int32 Vehicle);
		/** Closes the lanes that touch a circle, or opens them again. Vehicles go another way or turn round. */
		void SetClosed(const FVector2f& P, float Radius, bool bClosed);

		const FNetwork& Net;
		const FSettings& Set;

		FBox2f BoxOf(const FVehicle& V) const;
		bool IsSeen(const FVector3f& P) const;

	private:
		struct FEntry
		{
			int32 Vehicle;
			float Rear, Front;
			int32 Next;
		};
		struct FArrival
		{
			int32 Vehicle;
			float Distance;				// to the start of the junction path, or to the crossing
			int32 Next;
		};
		struct FBody
		{
			FVector2f P, Dir, Velocity;
			float HalfLength, HalfWidth, Z;
			int32 Vehicle, Walker, Obstacle;
			int32 Next;
		};
		struct FGrant
		{
			int32 Vehicle, Path;
		};
		FRandomStream Random;
		uint32 NextId = 1;
		int64 Steps = 0;

		// built new in every step
		TArray<int32> LaneHead, PathHead, CrossHead, WayHead;
		TArray<int32> FirstStop, NextStop;	// bus stops of a lane
		TArray<int32> UsedLanes, UsedPaths, UsedCrosses, UsedWays;
		TArray<FEntry> Entries;
		TArray<FArrival> Arrivals, CrossArrivals;
		TArray<int32> WalkerNext;
		TArray<FBody> Bodies;
		TArray<int32> Cells;
		TArray<int32> Found;

		TArray<TArray<FGrant>> Grants;		// per junction
		TArray<FGoal> Goals;
		TArray<FTable> Tables;				// goal * ERoads::Count + roads
		TArray<int32> PlaceUser;			// vehicle, or INDEX_NONE
		TArray<int32> LotUser;				// the one that moves in a car park
		TArray<uint8> Closed;				// per lane, how many times
		TArray<TSharedPtr<FTableJob>> Jobs;
		bool bAtOnce = false;				// routes without waiting, when the area is filled
		int32 NetVersion = 0;
		TArray<int32> NearLanes, NearWays;
		TArray<float> NearLaneShare, NearWayShare;
		FVector3f NearCentre = FVector3f(1e9f, 0, 0);
		TArray<int32> FreeVehicles, FreeWalkers;

		const FKind& KindOf(const FVehicle& V) const { return Set.Kinds[V.Kind]; }
		int32 LaneOf(const FVehicle& V) const { return V.Path[V.On]; }

		// routes
		/** Null while it is worked out. After a road was closed the old one is given until the new one is ready. */
		const FTable* Table(int32 Goal, ERoads Roads);
		void FinishTables();
		static bool MayUse(const FNetwork& Net, const TArray<uint8>& Closed, int32 Lane, ERoads Roads);
		bool MayUse(int32 Lane, ERoads Roads) const { return MayUse(Net, Closed, Lane, Roads); }
		friend struct FTableJob;
		void ExtendPath(FVehicle& V);
		void CutPath(FVehicle& V, int32 Index, int32 Keep);
		void ChooseGoal(FVehicle& V, bool bAtStart);

		// one step
		void Sort();
		void AddBody(const FBody& Body);
		void WaitForBuses(bool bFill, float Level);
		void Drive(int32 Index);
		void Advance(int32 Index);
		void DriveManoeuvre(int32 Index);
		void Walk(int32 Index);
		void FindHits();
		void Populate(bool bFill);

		// driving
		FSpotOnLine Ahead(const FVehicle& V, float Distance) const;
		float FreeSpeed(const FVehicle& V, float Look) const;
		static float Follow(float Speed, float Free, float Gap, float Lead, float Pull, float Brake, float Headway, float Least);
		float LookAhead(const FVehicle& V, int32 Index, float Look, float Side, float Margin, int32& Body, float& Lead);
		float LookBack(const FVehicle& V, int32 Index, float Look);
		bool MayEnter(FVehicle& V, int32 Index, int32 PathIndex, float Distance, EHold& Why);
		bool IsGreen(const FLane& Path) const;
		void Release(FVehicle& V, int32 Index, bool bAll);
		void MeetOncoming(FVehicle& V, int32 Index, float& Top, float& Stop, EHold& Why);
		float NeededWidth(const FVehicle& V, float Radius) const;
		void StartPassing(FVehicle& V, int32 Index, int32 Leader, float Gap, float Free);
		bool IsOncomingFree(const FVehicle& V, float Distance, float Seconds) const;
		bool ChangeLane(FVehicle& V, int32 Index, int32 To);
		bool StartParking(FVehicle& V, int32 Index);
		void LeavePlace(int32 Index);
		void TurnRound(FVehicle& V, int32 Index);
		void BeginManoeuvre(FVehicle& V, TSharedPtr<FManoeuvre> Moves);
		void SetPose(FVehicle& V, bool bFirst = false);
		void MakeWay(int32 Index);

		// walking
		bool MayCross(const FWalker& W, int32 Way, int32 Dir) const;
		void NextWay(FWalker& W);
		void TurnFromFear(FWalker& W);
		void SetPose(FWalker& W, bool bFirst = false);
	};
}
