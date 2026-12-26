#include "HoamatFieldsCore.h"

namespace
{
	constexpr double Cm = 100;

	uint64 KeyOf(double X, double Y)
	{
		return (uint64(uint32(FMath::FloorToInt32(X))) << 32) | uint32(FMath::FloorToInt32(Y));
	}

	FVector Heading(float Yaw)
	{
		const float Angle = FMath::DegreesToRadians(Yaw);
		return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0);
	}

	double Dot(const FVector& A, const FVector& B) { return A.X * B.X + A.Y * B.Y; }

	bool IsRow(EFieldsRole Role) { return Role <= EFieldsRole::End; }

	/** Falling begins slowly and stops at once */
	float Fall(float T) { return T * T * (1.6f - 0.6f * T); }
}

// --- ground

void FFieldsGround::Init(double TileX, double TileY, const FVector& Origin, double Step)
{
	Grid = Step;
	// one step more on each side than the rim of the tile
	const double From = FFieldsTile::Rim + Step;
	X0 = Origin.X + FMath::FloorToDouble((TileX - From - Origin.X) / Step) * Step;
	Y0 = Origin.Y + FMath::FloorToDouble((TileY - From - Origin.Y) / Step) * Step;
	Side = int32((FFieldsTile::Size + 2 * From) / Step) + 3;
	Heights.Reset();
	Heights.SetNum(Side * Side);
	for (float& Height : Heights)
	{
		Height = NAN;
	}
}

bool FFieldsGround::At(double X, double Y, float& Out) const
{
	const double GX = (X - X0) / Grid, GY = (Y - Y0) / Grid;
	const int32 IX = FMath::FloorToInt32(GX), IY = FMath::FloorToInt32(GY);
	if (IX < 0 || IY < 0 || IX + 1 >= Side || IY + 1 >= Side)
	{
		return false;
	}
	const float FX = float(GX - IX), FY = float(GY - IY);
	const int32 I = IY * Side + IX;
	const float A = Heights[I], B = Heights[I + 1], C = Heights[I + Side], D = Heights[I + Side + 1];
	// two triangles, cut from the first corner to the last one
	Out = FX > FY ? A + (B - A) * FX + (D - B) * FY : A + (C - A) * FY + (D - C) * FX;
	return Out == Out;
}

// --- wounds

void FFieldsWounds::Set(const FVector& Foot, const FFieldsWound& Wound)
{
	for (int32 i = 0; i < 9; ++i)
	{
		TArray<FOne>* Near = ByMetre.Find(KeyOf(Foot.X + i % 3 - 1, Foot.Y + i / 3 - 1));
		for (int32 k = 0; Near && k < Near->Num(); ++k)
		{
			FOne& One = (*Near)[k];
			if (FMath::Abs(One.X - Foot.X) < 0.2 && FMath::Abs(One.Y - Foot.Y) < 0.2)
			{
				One.Wound = Wound;
				if (Wound.Stage == 0)
				{
					Near->RemoveAt(k);
					Number -= 1;
				}
				return;
			}
		}
	}
	if (Wound.Stage > 0)
	{
		FOne New;
		New.X = Foot.X;
		New.Y = Foot.Y;
		New.Wound = Wound;
		ByMetre.FindOrAdd(KeyOf(Foot.X, Foot.Y)).Add(New);
		Number += 1;
	}
}

const FFieldsWound* FFieldsWounds::Find(const FVector& Foot) const
{
	if (Number == 0)
	{
		return nullptr;
	}
	for (int32 i = 0; i < 9; ++i)
	{
		const TArray<FOne>* Near = ByMetre.Find(KeyOf(Foot.X + i % 3 - 1, Foot.Y + i / 3 - 1));
		if (Near)
		{
			for (const FOne& One : *Near)
			{
				if (FMath::Abs(One.X - Foot.X) < 0.2 && FMath::Abs(One.Y - Foot.Y) < 0.2)
				{
					return &One.Wound;
				}
			}
		}
	}
	return nullptr;
}

FFieldsWounds FFieldsWounds::Within(double X, double Y, double Size) const
{
	FFieldsWounds Out;
	for (const auto& Pair : ByMetre)
	{
		for (const FOne& One : Pair.Value)
		{
			if (One.X >= X && One.X < X + Size && One.Y >= Y && One.Y < Y + Size)
			{
				Out.ByMetre.FindOrAdd(Pair.Key).Add(One);
				Out.Number += 1;
			}
		}
	}
	return Out;
}

bool FFieldsWounds::Any(double X, double Y, double Size) const
{
	if (Number > 0)
	{
		for (const auto& Pair : ByMetre)
		{
			for (const FOne& One : Pair.Value)
			{
				if (One.X >= X && One.X < X + Size && One.Y >= Y && One.Y < Y + Size)
				{
					return true;
				}
			}
		}
	}
	return false;
}

// --- pose

bool FFieldsPose::FootOf(int32 Group, FVector& Out) const
{
	Out = Tile.Groups[Group].Foot;
	float Height = float(Out.Z);
	if (Ground && !Ground->At(Out.X, Out.Y, Height))
	{
		return false;
	}
	Out.Z = Height;
	return true;
}

float FFieldsPose::Seconds(int32 Group) const
{
	const FFieldsGroup& One = Tile.Groups[Group];
	float Most = 0;
	for (int32 i = 0; i < One.Count; ++i)
	{
		Most = FMath::Max(Most, Catalog.RuleOf(Tile.All[int32(One.First) + i].Type).Seconds);
	}
	return Most;
}

bool FFieldsPose::Of(int32 Instance, const FFieldsWound& Wound, uint8 Old, float Progress, FFieldsPut& Out) const
{
	const FFieldsPacked& One = Tile.All[Instance];
	const FFieldsType& Type = Catalog.Types[One.Type];
	const FFieldsRoleRule& Rule = Catalog.Rules[int32(Type.Role)];
	Out = FFieldsPut();
	Out.Type = One.Type;
	Out.At = Tile.PlaceOf(One);
	Out.Scale = FVector(One.ScaleX, One.ScaleY, One.ScaleZ) * (1 / 128.0);
	Out.Random = One.Random / 255.f;
	float Yaw = FFieldsTile::YawOf(One);
	FVector Ahead = Heading(Yaw);
	const FVector Right = FVector(-Ahead.Y, Ahead.X, 0);

	// height and rise from the terrain of the game, or from the file when it is far away
	if (Ground)
	{
		float Height = 0;
		if (!Ground->At(Out.At.X, Out.At.Y, Height))
		{
			return false;
		}
		Out.At.Z = Height;
		if (IsRow(Type.Role))
		{
			// from end to end, so that the next section begins where this one stops
			const double Length = FMath::Max(1.5, double(Type.Length) * Out.Scale.X);
			const FVector Begin = Type.bStart ? Out.At : Out.At - Ahead * (Length / 2), End = Begin + Ahead * Length;
			const FVector Side = Right * FMath::Max(0.6, double(Type.Width) * Out.Scale.Y / 2);
			float A = Height, B = Height;
			if (Ground->At(Begin.X, Begin.Y, A) && Ground->At(End.X, End.Y, B))
			{
				Out.Along = float((B - A) / Length);
				if (!Type.bStart)
				{
					Out.At.Z = (A + B) / 2;
				}
			}
			if (Ground->At(Out.At.X - Side.X, Out.At.Y - Side.Y, A) && Ground->At(Out.At.X + Side.X, Out.At.Y + Side.Y, B))
			{
				Out.Across = float((B - A) / (2 * Side.Size()));
			}
		}
	}
	else if (IsRow(Type.Role))
	{
		// the files count to the left of the row, Unreal's y goes to the right
		Out.Along = One.Along / 10000.f;
		Out.Across = -One.Across / 10000.f;
	}

	const uint8 Stage = Wound.Stage;
	if (Stage == 0)
	{
		Out.Turn = FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(Yaw));
		return true;
	}
	const FVector Blow = Heading(Wound.Yaw);
	const bool bSide = IsRow(Type.Role) && Type.Role != EFieldsRole::End;
	const bool bRight = Dot(Blow, Right) > 0;
	if (Stage == 2 && Progress >= 1)
	{
		if (Rule.bHide)
		{
			Out.bHidden = true;
			return true;
		}
		if (Rule.bSwap && Type.Broken.Num() > 0)
		{
			Out.Swap = One.Random % Type.Broken.Num();
			// they are built lying to the left
			if (bRight)
			{
				Yaw += 180;
				Out.Along = -Out.Along;
				Out.Across = -Out.Across;
			}
			Out.Turn = FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(Yaw));
			return true;
		}
	}
	const FVector To = bSide ? Right * (bRight ? 1 : -1) : Blow;
	const float Before = Old == 0 ? 0.f : Old == 1 ? Rule.Lean : Rule.Broken;
	float Degrees = Stage == 1 ? Rule.Lean : Rule.Broken;
	if (Stage == 2)
	{
		// up the slope it lies earlier, down the slope later
		float Here = 0, There = 0;
		const double Reach = FMath::Max(1.0, 0.6 * double(Type.Height) * Out.Scale.Z);
		if (Ground && Ground->At(Out.At.X, Out.At.Y, Here) && Ground->At(Out.At.X + To.X * Reach, Out.At.Y + To.Y * Reach, There))
		{
			Degrees -= FMath::RadiansToDegrees(float(FMath::Atan2(double(There - Here), Reach)));
		}
	}
	const float T = Fall(FMath::Clamp(Progress, 0.f, 1.f));
	const float Angle = FMath::DegreesToRadians(Before + (Degrees - Before) * T);
	Out.Turn = FQuat(FVector(-To.Y, To.X, 0), Angle) * FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(Yaw));
	if (Stage == 2)
	{
		Out.At.Z -= Rule.Drop * T;
		Out.Across *= 1 - T;
	}
	return true;
}

// --- cards

int32 FFieldsMerged::NumPoints() const
{
	int32 Sum = 0;
	for (const FFieldsCard::FPart& Part : Parts)
	{
		Sum += Part.Points.Num();
	}
	return Sum;
}

int32 FFieldsMerged::NumTriangles() const
{
	int32 Sum = 0;
	for (const FFieldsCard::FPart& Part : Parts)
	{
		Sum += Part.Triangles.Num() / 3;
	}
	return Sum;
}

FFieldsCard::FPart& FFieldsMerged::PartOf(int32 Material)
{
	for (FFieldsCard::FPart& Part : Parts)
	{
		if (Part.Material == Material)
		{
			return Part;
		}
	}
	FFieldsCard::FPart& New = Parts.AddDefaulted_GetRef();
	New.Material = Material;
	return New;
}

void FFieldsMerged::Add(const FFieldsPoint& Point, FFieldsCard::FPart& To)
{
	Lowest = FVector(FMath::Min(Lowest.X, double(Point.X)), FMath::Min(Lowest.Y, double(Point.Y)), FMath::Min(Lowest.Z, double(Point.Z)));
	Highest = FVector(FMath::Max(Highest.X, double(Point.X)), FMath::Max(Highest.Y, double(Point.Y)), FMath::Max(Highest.Z, double(Point.Z)));
	To.Points.Add(Point);
}

namespace
{
	void Begin(const FFieldsTile& Tile, int32 Cell, FFieldsMerged& Out)
	{
		Out = FFieldsMerged();
		const double Half = Cell < 0 ? FFieldsTile::Size / 2 : FFieldsTile::CellSize / 2;
		Out.Middle = FVector(Tile.X * FFieldsTile::Size + Half, Tile.Z * FFieldsTile::Size + Half, 0);
		if (Cell >= 0)
		{
			Out.Middle.X += Cell % 4 * FFieldsTile::CellSize;
			Out.Middle.Y += Cell / 4 * FFieldsTile::CellSize;
		}
		// the first group gives the height; the box then only grows
		for (const FFieldsGroup& Group : Tile.Groups)
		{
			if (Cell < 0 || Group.Cell == Cell)
			{
				Out.Middle.Z = Group.Foot.Z;
				break;
			}
		}
	}

	/** Colour for M_FieldCards: how high in the plant, a number for the plant, the field (0: none), row or tree. The normals make a row or a crown round, a flat card would be lit as a wall. */
	void AddCard(const FFieldsCard& Card, const FFieldsPut& Put, const FFieldsType& Type, uint8 Field, FFieldsMerged& Out)
	{
		const bool bTree = Type.Role == EFieldsRole::Tree;
		const double High = FMath::Max(0.5, double(Type.Height)) * Cm, Half = FMath::Max(0.4, double(Type.Width)) * Cm / 2;
		const uint32 Rest = (bTree ? 0u : 0xff000000u) | (uint32(FMath::Clamp(Put.Random, 0.f, 1.f) * 255) << 8) | Field;
		const FVector Base = (Put.At - Out.Middle) * Cm;
		const FVector AxisX = Put.Turn.RotateVector(FVector(1, 0, 0)), AxisY = Put.Turn.RotateVector(FVector(0, 1, 0)), AxisZ = Put.Turn.RotateVector(FVector(0, 0, 1));
		for (const FFieldsCard::FPart& Part : Card.Parts)
		{
			FFieldsCard::FPart& To = Out.PartOf(Part.Material);
			const uint32 First = uint32(To.Points.Num());
			for (const FFieldsPoint& From : Part.Points)
			{
				const double X = From.X * Put.Scale.X, Y = From.Y * Put.Scale.Y, Z = From.Z * Put.Scale.Z;
				const FVector Off = AxisX * X + AxisY * Y + AxisZ * Z;
				FFieldsPoint Point = From;
				Point.X = float(Base.X + Off.X);
				Point.Y = float(Base.Y + Off.Y);
				Point.Z = float(Base.Z + Off.Z + Put.Along * X + Put.Across * Y);
				const FVector Round = (bTree ? FVector(X, Y, FMath::Max(Z, 0.) * 0.35 + 180) : FVector(0, FMath::Clamp(Y / Half, -1., 1.) * 0.7, 1)).GetSafeNormal();
				const FVector Normal = AxisX * Round.X + AxisY * Round.Y + AxisZ * Round.Z, Tangent = AxisX * From.TX + AxisY * From.TY + AxisZ * From.TZ;
				Point.NX = float(Normal.X);
				Point.NY = float(Normal.Y);
				Point.NZ = float(Normal.Z);
				Point.TX = float(Tangent.X);
				Point.TY = float(Tangent.Y);
				Point.TZ = float(Tangent.Z);
				Point.Colour = Rest | (uint32(FMath::Clamp(From.Z / High, 0., 1.) * 255) << 16);
				Out.Add(Point, To);
			}
			for (const uint32 Index : Part.Triangles)
			{
				To.Triangles.Add(First + Index);
			}
		}
	}

	void AddGroup(const FFieldsCatalog& Catalog, const FFieldsTile& Tile, const FFieldsPose& Pose, const FFieldsWounds* Wounds, const FFieldsCards& From, const FFieldsGroup& Group, FFieldsMerged& Out)
	{
		const FFieldsWound* Known = Wounds ? Wounds->Find(Group.Foot) : nullptr;
		const FFieldsWound Wound = Known ? *Known : FFieldsWound();
		for (int32 i = 0; i < Group.Count; ++i)
		{
			const int32 Index = int32(Group.First) + i, Type = Tile.All[Index].Type;
			const TArray<FFieldsCard>& Cards = From.Of[Type];
			if (Cards.Num() == 0 || Cards[0].IsEmpty())
			{
				continue;
			}
			FFieldsPut Put;
			if (!Pose.Of(Index, Wound, Wound.Stage, 1, Put) || Put.bHidden)
			{
				continue;
			}
			const FFieldsCard* Card = &Cards[0];
			if (Put.Swap != INDEX_NONE)
			{
				if (Cards.IsValidIndex(Put.Swap + 1) && !Cards[Put.Swap + 1].IsEmpty())
				{
					Card = &Cards[Put.Swap + 1];
				}
				else
				{
					// no card for the broken one: the whole one, nearly flat
					Put.Scale.Z *= 0.25;
				}
			}
			const FFieldsType& Is = Catalog.Types[Type];
			AddCard(*Card, Put, Is, Is.Role == EFieldsRole::Tree ? 0 : FFieldsTone::Number(Group.Field, Is.Height > 3), Out);
		}
	}
}

void FFieldsMerger::Cards(const FFieldsCatalog& Catalog, const FFieldsTile& Tile, const FFieldsGround* Ground, const FFieldsWounds& Wounds, const FFieldsCards& From, int32 Cell, FFieldsMerged& Out)
{
	Begin(Tile, Cell, Out);
	const FFieldsPose Pose(Catalog, Tile, Ground);
	const FFieldsWounds* Known = Wounds.Any(Tile.X * FFieldsTile::Size, Tile.Z * FFieldsTile::Size, FFieldsTile::Size) ? &Wounds : nullptr;
	if (Cell < 0)
	{
		for (const FFieldsGroup& Group : Tile.Groups)
		{
			AddGroup(Catalog, Tile, Pose, Known, From, Group, Out);
		}
		return;
	}
	for (const int32 Group : Tile.OfCell[Cell])
	{
		AddGroup(Catalog, Tile, Pose, Known, From, Tile.Groups[Group], Out);
	}
}

uint8 FFieldsTone::Number(uint32 Field, bool bApples)
{
	uint32 H = Field * 2654435761u;
	H = (H ^ (H >> 15)) * 2246822519u;
	uint32 Out = (H ^ (H >> 13)) % 255u;
	// as in the materials: 0 green, 1 red
	while (bApples && FMath::Frac((Out + 1) / 255.f * 7.13f + 0.31f) > 0.5f)
	{
		Out = (Out + 37u) % 255u;
	}
	return uint8(Out + 1);
}

uint8 FFieldsTone::Kind(uint32 Field)
{
	uint32 H = (Field + 77u) * 3266489917u;
	H = (H ^ (H >> 16)) * 668265263u;
	const uint32 Of100 = (H ^ (H >> 14)) % 100u;
	return Of100 < 74 ? 0 : Of100 < 91 ? 1 : 2;
}

void FFieldsMerger::Strips(const FFieldsCatalog& Catalog, const FFieldsTile& Tile, const FFieldsWounds& Wounds, const FFieldsCards& From, int32 Material, FFieldsMerged& Out)
{
	Begin(Tile, INDEX_NONE, Out);
	const FFieldsPose Pose(Catalog, Tile, nullptr);
	const FFieldsWounds* Known = Wounds.Any(Tile.X * FFieldsTile::Size, Tile.Z * FFieldsTile::Size, FFieldsTile::Size) ? &Wounds : nullptr;
	const auto PlantOf = [&](const FFieldsGroup& Group) -> const FFieldsPacked*
	{
		for (int32 i = 0; i < Group.Count; ++i)
		{
			const FFieldsPacked& One = Tile.All[int32(Group.First) + i];
			if (Catalog.Types[One.Type].Role == EFieldsRole::Plants)
			{
				return &One;
			}
		}
		return nullptr;
	};
	const auto Stands = [&](int32 Index)
	{
		if (Index == INDEX_NONE || Tile.Groups[Index].Section < 0 || !PlantOf(Tile.Groups[Index]))
		{
			return false;
		}
		const FFieldsWound* Wound = Known ? Known->Find(Tile.Groups[Index].Foot) : nullptr;
		return !Wound || Wound->Stage < 2;
	};
	FFieldsCard::FPart Strip;
	Strip.Material = Material;
	// a cut through the row: two feet, two shoulders
	const auto Cut = [&](const FVector& At, const FVector& Ahead, const FFieldsType& Type, uint32 Colour)
	{
		const FVector Right(-Ahead.Y, Ahead.X, 0), Base = (At - Out.Middle) * Cm;
		const double Half = Type.Width * Cm / 2, Height = Type.Height * Cm;
		for (int32 i = 0; i < 4; ++i)
		{
			const double Side = i < 2 ? -1 : 1, Up = i == 0 || i == 3 ? 0.12 : 1;
			FFieldsPoint Point = {};
			Point.X = float(Base.X + Right.X * Side * Half * (Up == 1 ? 0.8 : 1));
			Point.Y = float(Base.Y + Right.Y * Side * Half * (Up == 1 ? 0.8 : 1));
			Point.Z = float(Base.Z + Height * Up);
			// shoulders look half up, so that the strip is lit like something round
			Point.NX = float(Right.X * Side * (Up == 1 ? 0.6 : 0.95));
			Point.NY = float(Right.Y * Side * (Up == 1 ? 0.6 : 0.95));
			Point.NZ = Up == 1 ? 0.8f : 0.31f;
			Point.TX = float(Ahead.X);
			Point.TY = float(Ahead.Y);
			Point.TW = 1;
			Point.V0 = float(Up);
			Point.Colour = Colour;
			Out.Add(Point, Strip);
		}
	};
	const auto Join = [&]
	{
		const uint32 New = uint32(Strip.Points.Num()) - 4, Last = New - 4;
		for (uint32 i = 0; i < 3; ++i)
		{
			const uint32 Quad[] = { Last + i, Last + i + 1, New + i, New + i, Last + i + 1, New + i + 1 };
			for (const uint32 Index : Quad)
			{
				Strip.Triangles.Add(Index);
			}
		}
	};
	for (int32 i = 0; i < Tile.Groups.Num(); ++i)
	{
		const FFieldsGroup& Group = Tile.Groups[i];
		if (Catalog.Types[Tile.All[int32(Group.First)].Type].Role == EFieldsRole::Tree)
		{
			AddGroup(Catalog, Tile, Pose, Known, From, Group, Out);
			continue;
		}
		// the end posts are too small, and a section in the middle of its row is done with the first one
		if (!Stands(i) || Stands(Group.Prev))
		{
			continue;
		}
		const FFieldsType& Type = Catalog.Types[PlantOf(Group)->Type];
		// red: 0 vines, 0.5 pergola, 1 apples; green: different for each row; blue: the field
		const uint32 Kind = Type.Height > 3 ? 255 : Type.Width > 2 ? 128 : 0;
		const uint32 Colour = 0xff000000u | (Kind << 16) | (((Group.Row * 37u + Group.Field * 11u) & 0xffu) << 8) | FFieldsTone::Number(Group.Field, Type.Height > 3);
		Cut(Group.Foot - Heading(Group.Yaw) * (Group.Length / 2), Heading(Group.Yaw), Type, Colour);
		int32 At = i, Since = 0, Guard = Tile.Groups.Num();
		while (Guard-- > 0)
		{
			const int32 Next = Tile.Groups[At].Next;
			const bool bLast = !Stands(Next);
			Since += 1;
			if (bLast || Since == 4)
			{
				const FFieldsGroup& Here = Tile.Groups[At];
				Cut(Here.Foot + Heading(Here.Yaw) * (Here.Length / 2), Heading(Here.Yaw), Type, Colour);
				Join();
				Since = 0;
			}
			if (bLast)
			{
				break;
			}
			At = Next;
		}
	}
	if (Strip.Points.Num() > 0)
	{
		Out.Parts.Add(MoveTemp(Strip));
	}
}

// --- plan

int32 FFieldsPlan::AddTile(int32 X, int32 Z)
{
	FTile Tile;
	Tile.X = X;
	Tile.Z = Z;
	return Tiles.Add(Tile);
}

double FFieldsPlan::DistanceTo(int32 Tile, int32 Cell, const FVector& Eye) const
{
	double X = Tiles[Tile].X * FFieldsTile::Size, Y = Tiles[Tile].Z * FFieldsTile::Size, Size = FFieldsTile::Size;
	if (Cell < Whole)
	{
		X += Cell % 4 * FFieldsTile::CellSize;
		Y += Cell / 4 * FFieldsTile::CellSize;
		Size = FFieldsTile::CellSize;
	}
	const double DX = FMath::Max(0.0, FMath::Max(X - Eye.X, Eye.X - X - Size)), DY = FMath::Max(0.0, FMath::Max(Y - Eye.Y, Eye.Y - Y - Size));
	return FMath::Sqrt(DX * DX + DY * DY);
}

void FFieldsPlan::Update(const FVector& Eye, const FVector& Ahead, TArray<FFieldsOrder>& Out)
{
	Out.Reset();
	TArray<FFieldsOrder> Wishes;
	bSettled = true;
	const float Enter[] = { Rings.Cells, Rings.Cards, Rings.Far }, Leave[] = { Rings.CellsLeave, Rings.CardsLeave, Rings.FarLeave };
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		FTile& Tile = Tiles[i];
		const double Distance = FMath::Min(DistanceTo(i, Whole, Eye), DistanceTo(i, Whole, Ahead));
		uint8 Zone = 0;
		while (Zone < 3 && Distance > (Zone < Tile.Zone ? Enter[Zone] : Leave[Zone]))
		{
			Zone += 1;
		}
		Tile.Zone = Zone;
		const auto Order = [&](TArray<FFieldsOrder>& To, FFieldsOrder::EWhat What, int32 Part, EFieldsShow Show, double Rank)
		{
			FFieldsOrder New;
			New.What = What;
			New.Tile = i;
			New.Part = Part;
			New.Show = Show;
			New.Rank = Rank;
			To.Add(New);
		};
		if (Zone == 3)
		{
			if (Tile.Data == EState::Ready)
			{
				for (int32 k = 0; k <= Whole; ++k)
				{
					FPart& Part = Tile.Parts[k];
					if (Part.Shown != EFieldsShow::None)
					{
						Order(Out, FFieldsOrder::EWhat::Drop, k, EFieldsShow::None, 0);
					}
					Tile.Orphans += Part.bBuilding ? 1 : 0;
					Part = FPart();
				}
				Tile.Data = Tile.Ground = EState::None;
				Order(Out, FFieldsOrder::EWhat::Unload, Whole, EFieldsShow::None, 0);
			}
			continue;
		}
		if (Tile.Data == EState::Bad)
		{
			continue;
		}
		if (Tile.Data != EState::Ready)
		{
			bSettled = false;
			if (Tile.Data == EState::None && Tile.Orphans == 0)
			{
				Order(Wishes, FFieldsOrder::EWhat::Read, Whole, EFieldsShow::None, Distance);
			}
			continue;
		}
		// what every part should be
		bool bMissing = false, bCells = false;
		for (int32 k = 0; k < Whole; ++k)
		{
			bCells |= Tile.Parts[k].Shown != EFieldsShow::None;
		}
		for (int32 k = 0; k <= Whole; ++k)
		{
			FPart& Part = Tile.Parts[k];
			Part.Wanted = EFieldsShow::None;
			double Rank = Distance;
			if (Zone == 0 && k < Whole)
			{
				Rank = FMath::Min(DistanceTo(i, k, Eye), DistanceTo(i, k, Ahead));
				Part.Wanted = Rank < (Part.Shown == EFieldsShow::Near ? Rings.NearLeave : Rings.Near) ? EFieldsShow::Near : EFieldsShow::Cards;
			}
			else if (Zone > 0 && k == Whole)
			{
				Part.Wanted = Zone == 1 ? EFieldsShow::Cards : EFieldsShow::Strips;
			}
			if (Part.Wanted == EFieldsShow::None)
			{
				continue;
			}
			const bool bChange = Part.Shown != Part.Wanted;
			bMissing |= Part.Shown == EFieldsShow::None;
			if (bChange || Part.bOld)
			{
				bSettled = false;
				if (Part.bBuilding)
				{
					continue;
				}
				if (Zone == 0 && Tile.Ground != EState::Ready)
				{
					if (Tile.Ground == EState::None)
					{
						Tile.Ground = EState::Asked;
						Order(Out, FFieldsOrder::EWhat::Ground, Whole, EFieldsShow::None, Distance);
					}
					continue;
				}
				// holes first, then what is near, last what only gets cheaper
				const bool bHole = Part.Shown == EFieldsShow::None && (k == Whole ? !bCells : Tile.Parts[Whole].Shown == EFieldsShow::None);
				Rank = bHole ? Rank * 0.25 : Rank + (Part.Wanted == EFieldsShow::Near ? 40 : 400);
				Order(Wishes, FFieldsOrder::EWhat::Build, k, Part.Wanted, Rank);
			}
		}
		// the old picture goes when the new one is complete
		if (!bMissing)
		{
			for (int32 k = 0; k <= Whole; ++k)
			{
				FPart& Part = Tile.Parts[k];
				if (Part.Wanted == EFieldsShow::None && Part.Shown != EFieldsShow::None)
				{
					Order(Out, FFieldsOrder::EWhat::Drop, k, EFieldsShow::None, 0);
					Part.Shown = EFieldsShow::None;
					Part.bOld = false;
				}
			}
		}
	}
	Wishes.Sort([](const FFieldsOrder& A, const FFieldsOrder& B) { return A.Rank < B.Rank || (A.Rank == B.Rank && (A.Tile < B.Tile || (A.Tile == B.Tile && A.Part < B.Part))); });
	for (const FFieldsOrder& Wish : Wishes)
	{
		if (Wish.What == FFieldsOrder::EWhat::Read && Reading < Budget.Reads)
		{
			Reading += 1;
			Tiles[Wish.Tile].Data = EState::Asked;
			Out.Add(Wish);
		}
		else if (Wish.What == FFieldsOrder::EWhat::Build && Building < Budget.Jobs)
		{
			Building += 1;
			FPart& Part = Tiles[Wish.Tile].Parts[Wish.Part];
			Part.bBuilding = true;
			Part.bOld = false;
			Out.Add(Wish);
		}
	}
}

void FFieldsPlan::ReadDone(int32 Tile, bool bGood)
{
	Reading -= 1;
	Tiles[Tile].Data = bGood ? EState::Ready : EState::Bad;
}

void FFieldsPlan::GroundDone(int32 Tile)
{
	if (Tiles[Tile].Ground == EState::Asked)
	{
		Tiles[Tile].Ground = EState::Ready;
	}
}

bool FFieldsPlan::BuildDone(int32 Tile, int32 Part, EFieldsShow Show)
{
	Building -= 1;
	FTile& One = Tiles[Tile];
	if (One.Orphans > 0)
	{
		One.Orphans -= 1;
		return false;
	}
	One.Parts[Part].bBuilding = false;
	One.Parts[Part].Shown = Show;
	return true;
}

void FFieldsPlan::Renew(int32 Tile, int32 Part)
{
	FPart& One = Tiles[Tile].Parts[Part];
	One.bOld = One.Shown != EFieldsShow::None || One.bBuilding;
}

void FFieldsPlan::RenewAll()
{
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		for (int32 k = 0; k <= Whole; ++k)
		{
			Renew(i, k);
		}
	}
}
