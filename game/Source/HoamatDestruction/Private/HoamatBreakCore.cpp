#include "HoamatBreakCore.h"

namespace
{
	constexpr double CellSize = 4;
	constexpr float Gravity = 9.81f;
	const TCHAR* const Fall = TEXT("Fall");
	const TCHAR* const Pull = TEXT("Pull");

	FVector Heading(float Degrees)
	{
		const float Angle = Degrees * UE_PI / 180;
		return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0);
	}

	float YawOf(const FVector& Dir)
	{
		return float(FMath::Atan2(Dir.Y, Dir.X)) * 180 / UE_PI;
	}

	double Dot2(const FVector& A, const FVector& B) { return A.X * B.X + A.Y * B.Y; }

	/** Small and the same in every session */
	uint32 Mix(uint32 X)
	{
		X ^= X >> 16;
		X *= 0x7feb352dU;
		X ^= X >> 15;
		X *= 0x846ca68bU;
		return X ^ (X >> 16);
	}

	/** 0..1 */
	float Dice(uint32& Seed)
	{
		Seed = Mix(Seed + 0x9e3779b9U);
		return float(Seed & 0xffffff) / float(0x1000000);
	}

	struct FBox2
	{
		FVector At, X, Y;
		double HalfX = 0, HalfY = 0;

		double Reach(const FVector& Axis) const { return HalfX * FMath::Abs(Dot2(X, Axis)) + HalfY * FMath::Abs(Dot2(Y, Axis)); }
	};

	FBox2 BoxOf(const FBreakThing& Thing, const FBreakKind& Kind)
	{
		FBox2 Box;
		Box.At = Thing.At;
		Box.X = Heading(Thing.Yaw);
		Box.Y = FVector(-Box.X.Y, Box.X.X, 0);
		Box.HalfX = Kind.Size.X * Thing.Stretch * 0.5;
		Box.HalfY = Kind.Size.Y * 0.5;
		return Box;
	}

	/** How deep two boxes are in each other along an axis; below zero they do not touch */
	double Depth(const FBox2& A, const FBox2& B, const FVector& Axis)
	{
		return A.Reach(Axis) + B.Reach(Axis) - FMath::Abs(Dot2(B.At - A.At, Axis));
	}
}

void FBreakCore::Init(const FBreakData& InData)
{
	*this = FBreakCore();
	Data = &InData;
}

// --- building

uint64 FBreakCore::CellOf(double X, double Y) const
{
	const int64 Cx = int64(FMath::FloorToDouble(X / CellSize)), Cy = int64(FMath::FloorToDouble(Y / CellSize));
	return (uint64(uint32(int32(Cx))) << 32) | uint64(uint32(int32(Cy)));
}

void FBreakCore::Cells(const FBreakThing& Thing, TArray<uint64>& Out) const
{
	const FBox2 Box = BoxOf(Thing, Data->Kinds[Thing.Kind]);
	const double ReachX = Box.Reach(FVector(1, 0, 0)), ReachY = Box.Reach(FVector(0, 1, 0));
	for (double X = FMath::FloorToDouble((Thing.At.X - ReachX) / CellSize); X <= FMath::FloorToDouble((Thing.At.X + ReachX) / CellSize); ++X)
	{
		for (double Y = FMath::FloorToDouble((Thing.At.Y - ReachY) / CellSize); Y <= FMath::FloorToDouble((Thing.At.Y + ReachY) / CellSize); ++Y)
		{
			Out.Add(CellOf((X + 0.5) * CellSize, (Y + 0.5) * CellSize));
		}
	}
}

int32 FBreakCore::Add(FName KindName, int64 Id, const FVector& At, float Yaw, float Stretch)
{
	const int32 KindIndex = Data->FindKind(KindName);
	if (KindIndex == INDEX_NONE)
	{
		return INDEX_NONE;
	}
	// built twice at the same place is one thing
	if (const int32 There = FindById(Id); There != INDEX_NONE)
	{
		return There;
	}
	int32 Index;
	if (Free.Num() > 0)
	{
		Index = Free.Last();
		Free.RemoveAt(Free.Num() - 1);
		Things[Index] = FBreakThing();
	}
	else
	{
		Index = Things.Add(FBreakThing());
	}
	FBreakThing& Thing = Things[Index];
	Thing.Id = Id;
	Thing.Kind = KindIndex;
	Thing.At = At;
	Thing.Yaw = Yaw;
	Thing.Stretch = Stretch;
	Thing.bLive = true;
	const FBreakKind& Kind = Data->Kinds[KindIndex];
	Thing.bProtected = Kind.bProtected;
	if (Kind.bBuilding)
	{
		for (const FBreakSafePlace& Place : Data->Safe)
		{
			Thing.bProtected |= FMath::Square(At.X - Place.At.X) + FMath::Square(At.Y - Place.At.Y) < FMath::Square(double(Place.Radius));
		}
	}
	ById.Add(Id, Index);
	TArray<uint64> Where;
	Cells(Thing, Where);
	for (const uint64 Cell : Where)
	{
		Grid.FindOrAdd(Cell).Add(Index);
	}
	Live += 1;
	return Index;
}

void FBreakCore::Link(int32 Before, int32 After)
{
	if (IsLive(Before) && IsLive(After) && Before != After && Things[Before].Next == INDEX_NONE && Things[After].Prev == INDEX_NONE)
	{
		Things[Before].Next = After;
		Things[After].Prev = Before;
	}
}

void FBreakCore::PutOn(int32 Thing, int32 On)
{
	if (!IsLive(Thing) || !IsLive(On) || Things[Thing].Parent != INDEX_NONE)
	{
		return;
	}
	for (int32 Up = On; Up != INDEX_NONE; Up = Things[Up].Parent)
	{
		if (Up == Thing)
		{
			return;
		}
	}
	Things[Thing].Parent = On;
	Things[Thing].Sibling = Things[On].Child;
	Things[On].Child = Thing;
}

void FBreakCore::SetCircuit(int32 Thing, int32 Circuit)
{
	if (IsLive(Thing) && Things[Thing].Circuit == 0 && Circuit != 0)
	{
		Things[Thing].Circuit = Circuit;
		Circuits.FindOrAdd(Circuit).Add(Thing);
		if (KindOf(Thing).bPower && Things[Thing].Stage == 2)
		{
			Switch(Circuit, 1);
		}
	}
}

void FBreakCore::Remove(int32 Index)
{
	if (!IsLive(Index))
	{
		return;
	}
	FBreakThing& Thing = Things[Index];
	TArray<uint64> Where;
	Cells(Thing, Where);
	for (const uint64 Cell : Where)
	{
		if (TArray<int32>* List = Grid.Find(Cell))
		{
			List->Remove(Index);
			if (List->Num() == 0)
			{
				Grid.Remove(Cell);
			}
		}
	}
	if (Thing.Prev != INDEX_NONE)
	{
		Things[Thing.Prev].Next = INDEX_NONE;
	}
	if (Thing.Next != INDEX_NONE)
	{
		Things[Thing.Next].Prev = INDEX_NONE;
	}
	if (Thing.Parent != INDEX_NONE)
	{
		int32* Place = &Things[Thing.Parent].Child;
		while (*Place != Index)
		{
			Place = &Things[*Place].Sibling;
		}
		*Place = Thing.Sibling;
	}
	for (int32 Child = Thing.Child; Child != INDEX_NONE;)
	{
		const int32 After = Things[Child].Sibling;
		Things[Child].Parent = Things[Child].Sibling = INDEX_NONE;
		Child = After;
	}
	if (Thing.Circuit != 0)
	{
		// a broken box that is streamed out keeps nobody in the dark who is still there
		if (KindOf(Index).bPower && Thing.Stage == 2)
		{
			Switch(Thing.Circuit, -1);
		}
		Circuits.FindOrAdd(Thing.Circuit).Remove(Index);
	}
	Moving.Remove(Index);
	Since.Remove(Index);
	ById.Remove(Thing.Id);
	Thing.bLive = false;
	Free.Add(Index);
	Live -= 1;
}

// --- looking

int32 FBreakCore::FindById(int64 Id) const
{
	const int32* Found = ById.Find(Id);
	return Found ? *Found : INDEX_NONE;
}

void FBreakCore::Near(const FVector& At, float Radius, TArray<int32>& Out)
{
	Stamp += 1;
	for (double X = FMath::FloorToDouble((At.X - Radius) / CellSize); X <= FMath::FloorToDouble((At.X + Radius) / CellSize); ++X)
	{
		for (double Y = FMath::FloorToDouble((At.Y - Radius) / CellSize); Y <= FMath::FloorToDouble((At.Y + Radius) / CellSize); ++Y)
		{
			const TArray<int32>* List = Grid.Find(CellOf((X + 0.5) * CellSize, (Y + 0.5) * CellSize));
			if (!List)
			{
				continue;
			}
			for (const int32 Index : *List)
			{
				FBreakThing& Thing = Things[Index];
				if (Thing.Seen == Stamp)
				{
					continue;
				}
				Thing.Seen = Stamp;
				const FBox2 Box = BoxOf(Thing, Data->Kinds[Thing.Kind]);
				const FVector Way = At - Thing.At;
				const double Dx = FMath::Max(0.0, FMath::Abs(Dot2(Way, Box.X)) - Box.HalfX), Dy = FMath::Max(0.0, FMath::Abs(Dot2(Way, Box.Y)) - Box.HalfY);
				if (Dx * Dx + Dy * Dy <= double(Radius) * Radius)
				{
					Out.Add(Index);
				}
			}
		}
	}
}

bool FBreakCore::IsLit(int32 Thing) const
{
	const FBreakThing& One = Things[Thing];
	return KindOf(Thing).bLamp && One.Stage < 2 && (One.Circuit == 0 || Broken.FindRef(One.Circuit) == 0);
}

float FBreakCore::Progress(int32 Thing) const
{
	const FMovingSince* From = Since.Find(Thing);
	return From ? FMath::Clamp(float((Now - From->Since) / FMath::Max(0.05f, KindOf(Thing).Seconds)), 0.f, 1.f) : 1.f;
}

FBreakPose FBreakCore::PoseOf(int32 Index, const FBreakPart& Part, float Progress) const
{
	const FBreakThing& Thing = Things[Index];
	const FBreakKind& Kind = Data->Kinds[Thing.Kind];
	const float Rad = UE_PI / 180;
	FVector At(Part.At.X * Thing.Stretch, Part.At.Y, Part.At.Z);
	FQuat Turn = FQuat(FVector(0, 0, 1), float(Part.Turn.X) * Rad) * FQuat(FVector(0, 1, 0), float(Part.Turn.Y) * Rad) * FQuat(FVector(1, 0, 0), float(Part.Turn.Z) * Rad);

	const auto Degrees = [&](uint8 Stage) { return Stage == 0 ? 0.f : Stage == 1 ? Kind.LeanDegrees : Thing.Lies >= 0 ? Thing.Lies : Kind.BrokenDegrees; };
	const EBreakPose How = Thing.Stage == 2 ? Kind.Broken : Thing.Stage == 1 ? Kind.Lean : EBreakPose::None;
	if (How != EBreakPose::None && !Part.bFixed)
	{
		const FMovingSince* From = Since.Find(Index);
		const bool bSame = From && From->Old == 1 && Kind.Lean == How;
		const float Start = bSame ? Degrees(1) : 0;
		const float Angle = FMath::Lerp(Start, Degrees(Thing.Stage), Progress * Progress) * Rad;
		// the direction of the blow as the thing sees it
		const FVector Blow = Heading(Thing.BlowYaw - Thing.Yaw);
		const double Side = Blow.Y >= 0 ? 1 : -1;
		FQuat Tilt;
		FVector Round(0, 0, Kind.Pivot);
		switch (How)
		{
		case EBreakPose::Tilt:
			Tilt = FQuat(Kind.IsFlat() ? FVector(-Side, 0, 0) : FVector(-Blow.Y, Blow.X, 0), Angle);
			break;
		case EBreakPose::Swing:
			Tilt = FQuat(FVector(0, 0, 1), Angle * float(Side));
			Round = FVector(-Kind.Size.X * Thing.Stretch * 0.5, 0, 0);
			break;
		default:
			Tilt = FQuat(FVector(0, 1, 0), Angle);
			Round = FVector(-Kind.Size.X * Thing.Stretch * 0.5, 0, Kind.Size.Z);
			break;
		}
		At = Round + Tilt.RotateVector(At - Round);
		Turn = Tilt * Turn;
	}
	const FQuat Yaw(FVector(0, 0, 1), Thing.Yaw * Rad);
	FBreakPose Out;
	Out.At = Thing.At + Yaw.RotateVector(At);
	Out.Turn = Yaw * Turn;
	return Out;
}

void FBreakCore::SetLies(int32 Thing, float Degrees)
{
	Things[Thing].Lies = FMath::Clamp(Degrees, 0.f, 120.f);
}

void FBreakCore::Shatter(int32 Index, uint8 Old, uint8 New, const FVector& Dir, float Speed, int32 Most, TArray<FBreakPiece>& Out) const
{
	const FBreakThing& Thing = Things[Index];
	const FBreakKind& Kind = Data->Kinds[Thing.Kind];
	uint32 Seed = Mix(uint32(Thing.Id) ^ (uint32(New) << 28));
	TArray<int32> Loose;
	for (int32 i = 0; i < Kind.Parts.Num(); ++i)
	{
		if (Kind.Parts[i].IsSeen(Old) && !Kind.Parts[i].IsSeen(New) && Kind.Parts[i].Comes != 0 && !Kind.Parts[i].bCloth)
		{
			Loose.Add(i);
		}
	}
	const auto Weight = [&Kind](int32 i) { return Kind.Parts[i].Share; };
	Loose.Sort([&Weight](int32 A, int32 B) { return Weight(A) > Weight(B) || (Weight(A) == Weight(B) && A < B); });
	int32 Left = Most;
	for (int32 n = 0; n < Loose.Num() && Left > 0; ++n)
	{
		const FBreakPart& Part = Kind.Parts[Loose[n]];
		// every loose part gets at least one before a part is split
		const int32 Split = FMath::Clamp(Left - (Loose.Num() - n - 1), 1, Part.Split);
		Left -= Split;
		const FBreakPose Pose = PoseOf(Index, Part, 0);
		const int32 Long = Part.Size.X >= Part.Size.Y && Part.Size.X >= Part.Size.Z ? 0 : Part.Size.Y >= Part.Size.Z ? 1 : 2;
		for (int32 s = 0; s < Split; ++s)
		{
			FBreakPiece Piece;
			Piece.Shape = Part.Shape;
			Piece.Look = Part.Look;
			Piece.Mesh = Part.Mesh;
			Piece.Size = Part.Size;
			Piece.Size.X *= Thing.Stretch;
			Piece.Colour = Part.Colour;
			Piece.Mass = FMath::Max(0.05f, Kind.Mass * Part.Share / Split);
			FVector Off(0, 0, 0);
			double& Length = Long == 0 ? Piece.Size.X : Long == 1 ? Piece.Size.Y : Piece.Size.Z;
			(Long == 0 ? Off.X : Long == 1 ? Off.Y : Off.Z) = ((s + 0.5) / Split - 0.5) * Length;
			Length /= Split;
			Piece.At = Pose.At + Pose.Turn.RotateVector(Off);
			Piece.Turn = Pose.Turn;
			// light pieces fly, heavy ones roll
			const float Light = FMath::Clamp(1.2f - 0.12f * FMath::Loge(1 + Piece.Mass), 0.25f, 1.f);
			const float Push = Speed * Light * (0.25f + 0.65f * Dice(Seed));
			const FVector Wild(Dice(Seed) - 0.5, Dice(Seed) - 0.5, Dice(Seed) * 0.9);
			Piece.Velocity = Dir * Push + Wild * double(0.6f + 0.35f * Push);
			Piece.Spin = FVector(Dice(Seed) - 0.5, Dice(Seed) - 0.5, Dice(Seed) - 0.5) * double(2 + Push * 1.5f);
			Out.Add(Piece);
		}
	}
}

// --- breaking

void FBreakCore::Say(EBreakNews What, int32 Thing, const FBreakBlow& Blow, uint8 Old, float Strength)
{
	FBreakNews One;
	One.What = What;
	One.Thing = Thing;
	One.Old = Old;
	One.Stage = Things[Thing].Stage;
	One.At = Blow.At;
	One.Dir = Blow.Dir;
	One.Speed = Blow.Speed;
	One.Strength = Strength;
	One.Cause = Blow.Cause;
	One.bPlayer = Blow.bPlayer;
	News.Add(One);
}

void FBreakCore::Come(double After, int32 Thing, uint8 What, const FBreakBlow& Blow, int32 Left)
{
	FLater One;
	One.At = Now + After;
	One.Thing = Thing;
	One.Id = Things[Thing].Id;
	One.What = What;
	One.Left = Left;
	One.Blow = Blow;
	Later.Add(One);
}

float FBreakCore::Hit(int32 Index, const FBreakBlow& Blow)
{
	if (!IsLive(Index) || Blow.Force <= 0 || Blow.Energy <= 0)
	{
		return 0;
	}
	FBreakThing& Thing = Things[Index];
	const FBreakKind& Kind = Data->Kinds[Thing.Kind];
	if (Thing.Stage >= 2)
	{
		return 0;
	}
	const float Share = Blow.Force / Kind.Force;
	if (Kind.TipForce > 0 && Thing.Stage == 0 && !Thing.bProtected && Blow.Force >= Kind.TipForce && Share < 1)
	{
		// only pushed over
		Thing.Wear = FMath::Max(Thing.Wear, FMath::Min(Kind.LeanAt, 0.9f));
		SetStage(Index, 1, Blow, INDEX_NONE);
		return FMath::Min(Blow.Energy, 0.2f * Kind.Energy);
	}
	if (Thing.bProtected || Share < 0.3f || (Kind.bHard && Share < 1))
	{
		Say(EBreakNews::Knock, Index, Blow, Thing.Stage, FMath::Clamp(0.15f + 0.5f * Share, 0.f, 0.6f));
		return FMath::Min(Blow.Energy, 0.1f * Kind.Energy);
	}
	const float Needed = Kind.Energy * (1 - Thing.Wear);
	float Used = FMath::Min(Blow.Energy, Needed);
	// too weak for the material: it only gets tired
	const float Wear = Share >= 1 ? Used / Kind.Energy : FMath::Min(0.34f, 0.35f * Share * Share * FMath::Min(1.f, Blow.Energy / Kind.Energy));
	if (Share < 1)
	{
		Used *= 0.5f;
	}
	Thing.Wear = FMath::Min(1.f, Thing.Wear + Wear);
	const uint8 Stage = Thing.Wear > 0.995f ? 2 : Thing.Wear >= Kind.LeanAt ? 1 : 0;
	if (Stage > Thing.Stage)
	{
		SetStage(Index, Stage, Blow, INDEX_NONE);
	}
	else
	{
		Say(EBreakNews::Knock, Index, Blow, Thing.Stage, FMath::Clamp(0.2f + 0.5f * Share, 0.f, 0.8f));
	}
	return Used;
}

void FBreakCore::SetStage(int32 Index, uint8 Stage, const FBreakBlow& Blow, int32 Left)
{
	FBreakThing& Thing = Things[Index];
	const FBreakKind& Kind = Data->Kinds[Thing.Kind];
	if (!Thing.bLive || Thing.bProtected || Stage <= Thing.Stage)
	{
		return;
	}
	const uint8 Old = Thing.Stage;
	Thing.Stage = Stage;
	Thing.Wear = Stage == 2 ? 1 : FMath::Max(Thing.Wear, Kind.LeanAt);
	if (FMath::Abs(Blow.Dir.X) + FMath::Abs(Blow.Dir.Y) > 0.01)
	{
		Thing.BlowYaw = YawOf(Blow.Dir);
	}
	if ((Stage == 2 ? Kind.Broken : Kind.Lean) != EBreakPose::None)
	{
		if (!Moving.Contains(Index))
		{
			Moving.Add(Index);
		}
		FMovingSince Start;
		Start.Since = Now;
		Start.Old = Old;
		Since.Add(Index, Start);
	}
	Say(EBreakNews::Stage, Index, Blow, Old, FMath::Clamp((Stage == 2 ? 0.45f : 0.25f) + 0.03f * FMath::Sqrt(Kind.Mass) + 0.01f * Blow.Speed, 0.f, 1.f));

	// what stands or hangs on it
	int32 Order = 0;
	for (int32 Child = Thing.Child; Child != INDEX_NONE; Child = Things[Child].Sibling)
	{
		if (Stage == 2 || KindOf(Child).bLoose)
		{
			FBreakBlow Down = Blow;
			Down.Cause = Fall;
			Down.At = Things[Child].At;
			Down.Speed = FMath::Min(Blow.Speed, 3.f);
			Come(0.04 + 0.05 * Order++, Child, 2, Down);
		}
	}
	if (Stage < 2)
	{
		return;
	}
	if (Kind.bPower && Thing.Circuit != 0)
	{
		Switch(Thing.Circuit, 1);
	}
	else if (Kind.bLamp)
	{
		Say(EBreakNews::Dark, Index, Blow);
	}
	if (Kind.Water > 0)
	{
		Say(EBreakNews::WaterOn, Index, Blow);
		Come(Kind.Water, Index, 4, Blow);
	}
	if (Kind.Fall > 0)
	{
		Come(Kind.Seconds, Index, 3, Blow);
	}

	// the row: wires go slack, and many lost posts pull the next ones
	const auto Side = [this](int32 From, bool bNext) { return bNext ? Things[From].Next : Things[From].Prev; };
	int32 Run = 1;
	int32 Ends[2] = { INDEX_NONE, INDEX_NONE };
	for (int32 Way = 0; Way < 2; ++Way)
	{
		int32 At = Side(Index, Way == 1);
		int32 Hung = 0;
		// a fence all around a garden has no end
		while (At != INDEX_NONE && At != Index && Things[At].Stage == 2)
		{
			Run += 1;
			At = Side(At, Way == 1);
		}
		Ends[Way] = At;
		for (; At != INDEX_NONE && Hung < Kind.Slack && Things[At].Stage < 2; At = Side(At, Way == 1))
		{
			Hung += 1;
			if (Things[At].Stage == 0)
			{
				FBreakBlow Slack = Blow;
				Slack.Cause = Pull;
				Slack.At = Things[At].At;
				Slack.Speed = 0.5f;
				Come(0.1 * Hung, At, 1, Slack);
			}
		}
	}
	const int32 May = Left == INDEX_NONE ? Kind.DownMost : Left;
	if (Kind.DownAfter > 0 && Run >= Kind.DownAfter && May > 0)
	{
		for (const int32 End : Ends)
		{
			if (End != INDEX_NONE)
			{
				FBreakBlow Drag = Blow;
				Drag.Cause = Pull;
				Drag.At = Things[End].At;
				Drag.Speed = 1;
				Come(0.35, End, 2, Drag, May - 1);
			}
		}
	}
}

void FBreakCore::Switch(int32 Circuit, int32 Change)
{
	int32& Count = Broken.FindOrAdd(Circuit);
	const bool bWasOn = Count == 0;
	Count = FMath::Max(0, Count + Change);
	if (bWasOn == (Count == 0))
	{
		return;
	}
	for (const int32 Thing : Circuits.FindOrAdd(Circuit))
	{
		if (KindOf(Thing).bLamp && Things[Thing].Stage < 2)
		{
			FBreakBlow None;
			None.At = Things[Thing].At;
			Say(Count == 0 ? EBreakNews::Light : EBreakNews::Dark, Thing, None);
		}
	}
}

void FBreakCore::ComeDown(int32 Index, const FBreakBlow& Blow)
{
	const FBreakKind& Kind = KindOf(Index);
	const FVector Foot = Things[Index].At, Way = Heading(Things[Index].BlowYaw);
	FBreakBlow Down;
	Down.Dir = Way;
	Down.Cause = Fall;
	Down.bPlayer = Blow.bPlayer;
	Down.At = Foot + Way * double(Kind.Fall);
	Down.Speed = FMath::Sqrt(2 * Gravity * Kind.Fall) * 0.5f;
	Say(EBreakNews::Thud, Index, Down, 2, FMath::Clamp(0.3f + Kind.Mass / 600, 0.f, 1.f));

	TArray<int32> Around;
	Near(Foot + Way * double(Kind.Fall * 0.5f), Kind.Fall * 0.5f + 1, Around);
	for (const int32 Other : Around)
	{
		const FBreakThing& Thing = Things[Other];
		if (Other == Index || Thing.Stage == 2 || Thing.Parent == Index || Thing.At.Z > Foot.Z + 2.5 || Thing.At.Z < Foot.Z - 4)
		{
			continue;
		}
		const FBox2 Box = BoxOf(Thing, KindOf(Other));
		const FVector To = Thing.At - Foot, Across(-Way.Y, Way.X, 0);
		const double Along = Dot2(To, Way);
		if (Along < 0.5 || Along - Box.Reach(Way) > Kind.Fall || FMath::Abs(Dot2(To, Across)) > 0.5 + Box.Reach(Across))
		{
			continue;
		}
		const float Part = FMath::Clamp(float(Along) / Kind.Fall, 0.1f, 1.f);
		FBreakBlow On = Down;
		On.At = Foot + Way * Along;
		On.Speed = Down.Speed * Part;
		On.Force = FMath::Min(Kind.Mass * 0.08f, 90.f);
		On.Energy = Kind.Mass * Gravity * Kind.Fall * 0.5f * Part / 1000;
		Hit(Other, On);
	}
}

void FBreakCore::Drive(FBreakMover& Mover, float Seconds, TArray<FBreakContact>& Contacts)
{
	double Speed = FMath::Sqrt(Mover.Velocity.X * Mover.Velocity.X + Mover.Velocity.Y * Mover.Velocity.Y);
	if (Speed < 0.25 || Mover.Mass <= 0)
	{
		return;
	}
	const FVector Way(Mover.Velocity.X / Speed, Mover.Velocity.Y / Speed, 0);
	FBox2 Body;
	Body.X = Heading(Mover.Yaw);
	Body.Y = FVector(-Body.X.Y, Body.X.X, 0);
	Body.HalfX = Mover.Half.X;
	Body.HalfY = Mover.Half.Y;
	// where it will be, a little further than one frame, so that physics never meets what gives way. The next frame may be
	// longer than this one, physics goes on for a thirtieth of a second then
	const double Ahead = Speed * FMath::Max(Seconds * 1.6, 0.036) + 0.12;
	Body.At = Mover.At;

	TArray<int32> Around;
	const float Reach = float(FMath::Sqrt(Body.HalfX * Body.HalfX + Body.HalfY * Body.HalfY) + Ahead);
	Near(Mover.At, Reach, Around);
	struct FTouch
	{
		int32 Thing;
		double Front;
		bool bScrape;
	};
	TArray<FTouch> Touches;
	const FVector Across(-Way.Y, Way.X, 0);
	const double Bottom = Mover.At.Z - Mover.Half.Z, Top = Mover.At.Z + Mover.Half.Z;
	for (const int32 Index : Around)
	{
		const FBreakThing& Thing = Things[Index];
		const FBreakKind& Kind = Data->Kinds[Thing.Kind];
		// a vehicle also catches what begins a little below its floor, and rides over what is lower than that
		if (Thing.Stage == 2 || Thing.At.Z > Top || Thing.At.Z + Kind.Size.Z < Bottom)
		{
			continue;
		}
		const FBox2 Box = BoxOf(Thing, Kind);
		// swept: the box may be anywhere between now and Ahead
		const double Front = Dot2(Thing.At - Body.At, Way);
		const double Gap = Front - Body.Reach(Way) - Box.Reach(Way);
		const double Beside = Depth(Body, Box, Across);
		if (Gap > Ahead || Front + Box.Reach(Way) < 0 || Beside <= 0)
		{
			continue;
		}
		// the way on which they overlap, seen from each side of both: a row that is not quite across the way is met later than Gap
		double Enter = -1e9, Leave = 1e9;
		for (const FVector& Axis : { Body.X, Body.Y, Box.X, Box.Y })
		{
			const double Both = Body.Reach(Axis) + Box.Reach(Axis), Off = Dot2(Thing.At - Body.At, Axis), Pace = Dot2(Way, Axis);
			if (FMath::Abs(Pace) > 1e-6)
			{
				Enter = FMath::Max(Enter, FMath::Min((Off - Both) / Pace, (Off + Both) / Pace));
				Leave = FMath::Min(Leave, FMath::Max((Off - Both) / Pace, (Off + Both) / Pace));
			}
			else if (FMath::Abs(Off) >= Both)
			{
				Leave = -1e9;
			}
		}
		if (Enter >= Leave || Enter > Ahead || Leave < 0)
		{
			continue;
		}
		FTouch Touch;
		Touch.Thing = Index;
		Touch.Front = Enter;
		// already beside it and only brushing along
		Touch.bScrape = Gap < -0.6 && Beside < 0.35;
		Touches.Add(Touch);
	}
	Touches.Sort([](const FTouch& A, const FTouch& B) { return A.Front < B.Front || (A.Front == B.Front && A.Thing < B.Thing); });

	for (const FTouch& Touch : Touches)
	{
		FBreakThing& Thing = Things[Touch.Thing];
		const FBreakKind& Kind = Data->Kinds[Thing.Kind];
		if (Thing.Stage == 2)
		{
			continue;
		}
		const FBox2 Box = BoxOf(Thing, Kind);
		float Factor = Touch.bScrape ? 0.25f : 1.f;
		if (!Touch.bScrape && Kind.IsFlat())
		{
			// along a rail or a row only the part of the speed counts that goes against it, except at an open end
			const double Along = Dot2(Mover.At - Thing.At, Box.X);
			const int32 Beyond = Along > 0 ? Thing.Next : Thing.Prev;
			const bool bEnd = FMath::Abs(Along) > Box.HalfX && (Beyond == INDEX_NONE || Things[Beyond].Stage == 2);
			Factor = bEnd ? 1.f : FMath::Max(0.12f, float(FMath::Abs(Dot2(Way, Box.Y))));
		}
		const float Peak = float(Speed) * Factor * FMath::Sqrt(Mover.Mass * Mover.Stiff * 1000) / 1000;
		const float Force = FMath::Max(Mover.Push * Factor, FMath::Min(Mover.Crush, Peak));
		const float Kinetic = 0.5f * Mover.Mass * float(Speed * Speed) / 1000;
		FWound& Wires = Wound.FindOrAdd(Mover.Key);
		if (Now - Wires.At > 8)
		{
			Wires.Drag = 0;
		}
		// the more wire is wound around it, the dearer the next row; the engine of a strong one goes on pulling
		const float Dearer = 1 + Wires.Drag;
		const bool bPushes = Mover.Push * Factor >= Kind.Force;
		const float Has = (Kinetic * Factor * Factor + (bPushes ? Kind.Energy * Dearer : 0)) / Dearer;

		FBreakBlow Blow;
		Blow.Dir = Way;
		const double Sideways = FMath::Clamp(Dot2(Mover.At - Thing.At, Box.X), -Box.HalfX, Box.HalfX);
		Blow.At = Thing.At + Box.X * Sideways;
		Blow.At.Z = FMath::Clamp(Mover.At.Z, Thing.At.Z + 0.1, Thing.At.Z + FMath::Max(0.1, Kind.Size.Z * 0.9));
		Blow.Speed = float(Speed) * Factor;
		Blow.Force = Force;
		Blow.Energy = Has;
		Blow.Cause = Mover.Cause;
		Blow.bPlayer = Mover.bPlayer;

		const bool bGives = !Thing.bProtected && Force >= Kind.Force && Has >= Kind.Energy * (1 - Thing.Wear);
		if (!bGives)
		{
			// it holds. Physics makes the crash; here it only counts once.
			if (Now >= Thing.NextKnock)
			{
				Thing.NextKnock = Now + 0.6;
				if (!Touch.bScrape)
				{
					Hit(Touch.Thing, Blow);
				}
				FBreakContact Contact;
				Contact.Thing = Touch.Thing;
				Contact.At = Blow.At;
				Contact.Dir = Way;
				Contact.bHeld = true;
				Contacts.Add(Contact);
			}
			if (!Touch.bScrape)
			{
				break;
			}
			continue;
		}
		const float Used = Hit(Touch.Thing, Blow) * Dearer;
		const float Before = float(Speed);
		// energy, and the thing itself has to be set in motion
		float After = FMath::Sqrt(FMath::Max(0.f, Before * Before - 2000 * Used / Mover.Mass));
		After *= Mover.Mass / (Mover.Mass + FMath::Min(0.25f * Kind.Mass, 0.5f * Mover.Mass) * Factor);
		if (bPushes)
		{
			After = FMath::Max(After, Before * 0.75f);
		}
		Speed = After;
		Wires.Drag = FMath::Min(3.f, Wires.Drag + Kind.Tangle);
		Wires.At = Now;
		FBreakContact Contact;
		Contact.Thing = Touch.Thing;
		Contact.At = Blow.At;
		Contact.Dir = Way;
		Contact.Lost = (Before - After) * 3.6f;
		Contacts.Add(Contact);
		if (Speed < 0.1)
		{
			break;
		}
	}
	Mover.Velocity.X = Way.X * Speed;
	Mover.Velocity.Y = Way.Y * Speed;
}

void FBreakCore::Explode(const FVector& At, float Strength, bool bPlayer)
{
	Strength = FMath::Clamp(Strength, 0.f, 1.f);
	const float Radius = 5 + 15 * Strength;
	TArray<int32> Around;
	Near(At, Radius, Around);
	for (const int32 Index : Around)
	{
		const FBreakThing& Thing = Things[Index];
		if (Thing.Stage == 2)
		{
			continue;
		}
		const FBreakKind& Kind = KindOf(Index);
		const FVector Way(Thing.At.X - At.X, Thing.At.Y - At.Y, Thing.At.Z + Kind.Size.Z * 0.5 - At.Z);
		const float Distance = FMath::Max(1.f, float(Way.Size()));
		// the wave presses on the whole face of the thing
		const float Face = FMath::Clamp(float(FMath::Max(Kind.Size.X, Kind.Size.Y) * Kind.Size.Z), 0.1f, 4.f);
		FBreakBlow Blow;
		Blow.At = Thing.At;
		Blow.At.Z += Kind.Size.Z * 0.5;
		Blow.Dir = FVector(Way.X, Way.Y, 0) * (1 / FMath::Max(0.2, FMath::Sqrt(Way.X * Way.X + Way.Y * Way.Y)));
		Blow.Speed = FMath::Min(16.f, 26 * Strength / FMath::Sqrt(Distance) + 2);
		Blow.Force = 260 * Strength * Face / FMath::Pow(Distance, 1.7f);
		Blow.Energy = 90 * Strength * Face / (Distance * Distance);
		Blow.Cause = TEXT("Explosion");
		Blow.bPlayer = bPlayer;
		Hit(Index, Blow);
	}
}

void FBreakCore::Tick(float Seconds)
{
	Now += Seconds;
	// what comes due may add more, that waits for the next frame
	TArray<FLater> Due;
	for (int32 i = 0; i < Later.Num();)
	{
		if (Later[i].At <= Now)
		{
			Due.Add(Later[i]);
			Later[i] = Later.Last();
			Later.RemoveAt(Later.Num() - 1);
		}
		else
		{
			++i;
		}
	}
	for (const FLater& One : Due)
	{
		// streamed out, or another thing has the number now
		if (!IsLive(One.Thing) || Things[One.Thing].Id != One.Id)
		{
			continue;
		}
		if (One.What <= 2)
		{
			SetStage(One.Thing, One.What, One.Blow, One.Left);
		}
		else if (Things[One.Thing].Stage == 2)
		{
			if (One.What == 3)
			{
				ComeDown(One.Thing, One.Blow);
			}
			else
			{
				Say(EBreakNews::WaterOff, One.Thing, One.Blow);
			}
		}
	}
	for (int32 i = Moving.Num() - 1; i >= 0; --i)
	{
		const FMovingSince* From = Since.Find(Moving[i]);
		// one frame more than needed, so that the last pose is shown
		if (!From || Now - From->Since > KindOf(Moving[i]).Seconds + 2 * Seconds)
		{
			Since.Remove(Moving[i]);
			Moving.RemoveAt(i);
		}
	}
}

// --- over time

void FBreakCore::Burn(int32 Index, bool bPlayer)
{
	if (!IsLive(Index) || Things[Index].bProtected || Things[Index].bBurnt)
	{
		return;
	}
	// before it falls, so that its pieces are black already
	Things[Index].bBurnt = true;
	FBreakBlow Blow;
	Blow.At = Things[Index].At;
	Blow.Dir = FVector(0, 0, 0);
	Blow.Speed = 0.6f;
	Blow.Cause = TEXT("Fire");
	Blow.bPlayer = bPlayer;
	SetStage(Index, 2, Blow, INDEX_NONE);
	Say(EBreakNews::Burnt, Index, Blow);
}

void FBreakCore::Restore(int32 Index, uint8 Stage, float BlowYaw)
{
	if (!IsLive(Index) || Things[Index].bProtected)
	{
		return;
	}
	FBreakThing& Thing = Things[Index];
	const uint8 Old = Thing.Stage;
	Thing.Stage = FMath::Min<uint8>(Stage, 2);
	Thing.bBurnt = Stage == 3;
	Thing.Wear = Thing.Stage == 2 ? 1 : Thing.Stage == 1 ? KindOf(Index).LeanAt : 0;
	Thing.BlowYaw = BlowYaw;
	Thing.Lies = -1;
	Moving.Remove(Index);
	Since.Remove(Index);
	if (KindOf(Index).bPower && Thing.Circuit != 0 && (Old == 2) != (Thing.Stage == 2))
	{
		Switch(Thing.Circuit, Thing.Stage == 2 ? 1 : -1);
	}
}

void FBreakCore::Heal(int32 Index)
{
	FBreakThing& Thing = Things[Index];
	const uint8 Old = Thing.Stage;
	if (Old == 0)
	{
		Thing.Wear = 0;
		return;
	}
	Thing.Stage = 0;
	Thing.bBurnt = false;
	Thing.Wear = 0;
	Thing.Lies = -1;
	Moving.Remove(Index);
	Since.Remove(Index);
	FBreakBlow None;
	None.At = Thing.At;
	Say(EBreakNews::Repaired, Index, None, Old);
	if (Old == 2)
	{
		if (KindOf(Index).Water > 0)
		{
			Say(EBreakNews::WaterOff, Index, None);
		}
		if (KindOf(Index).bPower && Thing.Circuit != 0)
		{
			Switch(Thing.Circuit, -1);
		}
		else if (IsLit(Index))
		{
			Say(EBreakNews::Light, Index, None);
		}
	}
}

void FBreakCore::Repair(int32 Index)
{
	if (!IsLive(Index) || (Things[Index].Stage == 0 && Things[Index].Wear == 0))
	{
		return;
	}
	Heal(Index);
	// what stood on it comes back with it, and the wires are tight again
	for (int32 Child = Things[Index].Child; Child != INDEX_NONE; Child = Things[Child].Sibling)
	{
		Repair(Child);
	}
	for (int32 Way = 0; Way < 2; ++Way)
	{
		int32 At = Way ? Things[Index].Next : Things[Index].Prev;
		for (int32 n = 0; n < KindOf(Index).Slack && At != INDEX_NONE && Things[At].Stage < 2; ++n)
		{
			Heal(At);
			At = Way ? Things[At].Next : Things[At].Prev;
		}
	}
}

// --- small things

void FBreakSmall::Throw(FName Name, int32 Count, const FVector& At, const FVector& Extent, const FVector& Dir, float Speed, float Ground, const FVector& Colour, float Scale)
{
	const EKind Kind = Name == TEXT("Leaves") ? EKind::Leaf : Name == TEXT("Glass") ? EKind::Glass : Name == TEXT("Dust") ? EKind::Dust
		: Name == TEXT("Water") ? EKind::Water : Name == TEXT("Sparks") ? EKind::Spark : Name == TEXT("Paper") ? EKind::Paper : EKind::Chip;
	for (int32 i = 0; i < Count && All.Num() > 0; ++i)
	{
		FOne& One = All[First];
		First = (First + 1) % All.Num();
		One = FOne();
		One.Kind = Kind;
		One.At = At + FVector((Dice(Seed) - 0.5) * Extent.X, (Dice(Seed) - 0.5) * Extent.Y, (Dice(Seed) - 0.5) * Extent.Z);
		const FVector Wild(Dice(Seed) - 0.5, Dice(Seed) - 0.5, Dice(Seed));
		const float Fast = Speed * (0.2f + 0.7f * Dice(Seed));
		One.Velocity = Dir * Fast + Wild * double(1 + 0.4f * Fast);
		One.Ground = Ground;
		One.Turn = Dice(Seed) * 360;
		const double Shade = 0.75 + 0.5 * Dice(Seed);
		One.Colour = Colour * Shade;
		switch (Kind)
		{
		case EKind::Chip: One.Size = 0.03f + 0.07f * Dice(Seed); One.Life = 4 + 5 * Dice(Seed); break;
		case EKind::Leaf: One.Size = 0.06f + 0.06f * Dice(Seed); One.Life = 7 + 8 * Dice(Seed); break;
		case EKind::Glass: One.Size = 0.008f + 0.022f * Dice(Seed); One.Life = 5 + 6 * Dice(Seed); break;
		case EKind::Dust: One.Size = 0.35f + 0.5f * Dice(Seed); One.Life = 1.2f + 1.6f * Dice(Seed); One.Velocity = One.Velocity * 0.35; One.Size *= Scale; One.Life *= Scale; break;
		case EKind::Water: One.Size = 0.04f + 0.05f * Dice(Seed); One.Life = 1.6f + 0.6f * Dice(Seed); break;
		case EKind::Spark: One.Size = 0.012f; One.Life = 0.4f + 0.6f * Dice(Seed); break;
		case EKind::Paper: One.Size = 0.15f; One.Life = 9 + 8 * Dice(Seed); break;
		}
	}
}

void FBreakSmall::Clear()
{
	for (FOne& One : All)
	{
		One.Life = 0;
	}
	Alive = 0;
}

void FBreakSmall::Tick(float Seconds)
{
	Alive = 0;
	for (FOne& One : All)
	{
		if (One.Life <= 0)
		{
			continue;
		}
		One.Age += Seconds;
		if (One.Age >= One.Life)
		{
			One.Life = 0;
			continue;
		}
		Alive += 1;
		const bool bAir = One.Kind == EKind::Leaf || One.Kind == EKind::Paper;
		const bool bLies = One.At.Z <= One.Ground + 0.02;
		if (One.Kind == EKind::Dust)
		{
			One.Velocity = One.Velocity * double(FMath::Exp(-1.8f * Seconds));
			One.Velocity.Z += 0.15 * Seconds;
		}
		else if (!bLies)
		{
			One.Velocity.Z -= Gravity * Seconds;
			// leaves and paper sail
			const float Drag = bAir ? 5.f : 0.25f;
			One.Velocity = One.Velocity * double(FMath::Exp(-Drag * Seconds));
			One.Turn += Seconds * (bAir ? 160.f : 500.f);
		}
		One.At = One.At + One.Velocity * double(Seconds);
		if (One.Kind != EKind::Dust && One.At.Z < One.Ground + 0.02)
		{
			One.At.Z = One.Ground + 0.015;
			const bool bJumps = One.Velocity.Z < -1.5 && !bAir && One.Kind != EKind::Water;
			One.Velocity = bJumps ? FVector(One.Velocity.X * 0.5, One.Velocity.Y * 0.5, -One.Velocity.Z * 0.3) : FVector(0, 0, 0);
			if (bJumps)
			{
				One.At.Z = One.Ground + 0.021;
			}
			else if (One.Kind == EKind::Water)
			{
				One.Life = 0;
			}
		}
	}
}
