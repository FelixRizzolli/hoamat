#pragma once

#include "CoreMinimal.h"
#include "HoamatFieldsData.h"

/** Heights of the game's own terrain around one tile, read once at its corners. Coarser than the land in the files. */
class HOAMATFIELDS_API FFieldsGround
{
public:
	/** Lays the points on the corners of the terrain. Origin and step in metres. */
	void Init(double TileX, double TileY, const FVector& Origin, double Step);
	int32 Num() const { return Side * Side; }
	/** Where the point is, for reading the terrain */
	FVector PointOf(int32 Index) const { return FVector(X0 + Index % Side * Grid, Y0 + Index / Side * Grid, 0); }
	/** NaN: there is no terrain */
	void Set(int32 Index, float Height) { Heights[Index] = Height; }
	/** As the triangles of the terrain have it. False if there is no terrain. */
	bool At(double X, double Y, float& Out) const;

private:
	double X0 = 0, Y0 = 0, Grid = 1;
	int32 Side = 0;
	TArray<float> Heights;
};

/** What happened to a group */
struct FFieldsWound
{
	/** 0 whole, 1 damaged, 2 broken */
	uint8 Stage = 0;
	/** Where the blow went to, in degrees */
	float Yaw = 0;
};

/** Everything that is damaged, by place. It stays while the tiles come and go. */
class HOAMATFIELDS_API FFieldsWounds
{
public:
	/** Stage 0 takes it out */
	void Set(const FVector& Foot, const FFieldsWound& Wound);
	/** Places within 20 cm are the same */
	const FFieldsWound* Find(const FVector& Foot) const;
	/** Something in this square of metres */
	bool Any(double X, double Y, double Size) const;
	/** A copy of that square, for a job in the background */
	FFieldsWounds Within(double X, double Y, double Size) const;
	void Reset() { ByMetre.Reset(); Number = 0; }
	int32 Num() const { return Number; }

private:
	struct FOne
	{
		double X = 0, Y = 0;
		FFieldsWound Wound;
	};
	TMap<uint64, TArray<FOne>> ByMetre;
	int32 Number = 0;
};

/** One mesh, ready to be drawn */
struct FFieldsPut
{
	int32 Type = 0;
	/** Broken mesh of the type, or INDEX_NONE */
	int32 Swap = INDEX_NONE;
	/** Metres */
	FVector At = FVector(0, 0, 0);
	FQuat Turn = FQuat::Identity;
	FVector Scale = FVector(1, 1, 1);
	/** Rise of the ground along x and y of the mesh. The material moves the points up by it, so that posts stay upright. */
	float Along = 0, Across = 0;
	float Random = 0;
	bool bHidden = false;
};

/** Where the meshes of a group are, whole or broken */
class HOAMATFIELDS_API FFieldsPose
{
public:
	FFieldsPose(const FFieldsCatalog& InCatalog, const FFieldsTile& InTile, const FFieldsGround* InGround) : Catalog(InCatalog), Tile(InTile), Ground(InGround) {}

	/** Progress 0..1 on the way into the new stage, from the old one. False: there is no ground, so it is not there. */
	bool Of(int32 Instance, const FFieldsWound& Wound, uint8 Old, float Progress, FFieldsPut& Out) const;
	/** Foot of a group on the ground of the game. The same for the same tile, always. */
	bool FootOf(int32 Group, FVector& Out) const;
	/** Seconds until a group lies */
	float Seconds(int32 Group) const;

private:
	const FFieldsCatalog& Catalog;
	const FFieldsTile& Tile;
	const FFieldsGround* Ground;
};

// --- cards: one mesh for many plants that are far away

struct FFieldsPoint
{
	float X, Y, Z;
	float NX, NY, NZ;
	float TX, TY, TZ, TW;
	float U0, V0, U1, V1;
	uint32 Colour;
};

/** The card mesh of one type, in centimetres as in the asset */
struct FFieldsCard
{
	struct FPart
	{
		/** Which material, for everybody the same number */
		int32 Material = 0;
		TArray<FFieldsPoint> Points;
		TArray<uint32> Triangles;
	};
	TArray<FPart> Parts;
	bool IsEmpty() const { return Parts.Num() == 0; }
};

/** By type and broken mesh; made on the game thread, read by the jobs */
struct FFieldsCards
{
	/** [type][0 = whole, 1.. = broken] */
	TArray<TArray<FFieldsCard>> Of;
};

struct FFieldsMerged
{
	/** In centimetres from Middle */
	TArray<FFieldsCard::FPart> Parts;
	FVector Middle = FVector(0, 0, 0);
	FVector Lowest = FVector(0, 0, 0), Highest = FVector(0, 0, 0);

	int32 NumPoints() const;
	int32 NumTriangles() const;
	FFieldsCard::FPart& PartOf(int32 Material);
	void Add(const FFieldsPoint& Point, FFieldsCard::FPart& To);
};

class HOAMATFIELDS_API FFieldsMerger
{
public:
	/** Cell -1: the whole tile */
	static void Cards(const FFieldsCatalog& Catalog, const FFieldsTile& Tile, const FFieldsGround* Ground, const FFieldsWounds& Wounds, const FFieldsCards& From, int32 Cell, FFieldsMerged& Out);
	/** Rows as strips with a roof shape, trees as cards */
	static void Strips(const FFieldsCatalog& Catalog, const FFieldsTile& Tile, const FFieldsWounds& Wounds, const FFieldsCards& From, int32 Material, FFieldsMerged& Out);
};

// --- plan: what has to be there, and in which order it comes

enum class EFieldsShow : uint8 { None, Near, Cards, Strips };

struct FFieldsOrder
{
	enum class EWhat : uint8 { Read, Ground, Build, Drop, Unload };
	EWhat What = EWhat::Read;
	int32 Tile = 0;
	/** Cell, or FFieldsPlan::Whole */
	int32 Part = 0;
	EFieldsShow Show = EFieldsShow::None;
	/** Metres; the smaller the sooner */
	double Rank = 0;
};

/** Knows all tiles, decides by the distance, and never takes something away before the other thing is there */
class HOAMATFIELDS_API FFieldsPlan
{
public:
	static constexpr int32 Whole = FFieldsTile::Cells;

	void Init(const FFieldsRings& InRings, const FFieldsBudget& InBudget) { Rings = InRings; Budget = InBudget; Tiles.Reset(); }
	int32 AddTile(int32 X, int32 Z);
	/** Ahead: where the viewer will be in a second or two; the nearer of both places counts */
	void Update(const FVector& Eye, const FVector& Ahead, TArray<FFieldsOrder>& Out);

	void ReadDone(int32 Tile, bool bGood);
	void GroundDone(int32 Tile);
	/** False: nobody wants it any more, throw it away */
	bool BuildDone(int32 Tile, int32 Part, EFieldsShow Show);
	/** It has changed, make it again */
	void Renew(int32 Tile, int32 Part);
	void RenewAll();

	EFieldsShow ShownOf(int32 Tile, int32 Part) const { return Tiles[Tile].Parts[Part].Shown; }
	bool IsRead(int32 Tile) const { return Tiles[Tile].Data == EState::Ready; }
	bool IsBad(int32 Tile) const { return Tiles[Tile].Data == EState::Bad; }
	bool IsBuilding(int32 Tile, int32 Part) const { return Tiles[Tile].Parts[Part].bBuilding; }
	bool HasGround(int32 Tile) const { return Tiles[Tile].Ground == EState::Ready; }
	double DistanceTo(int32 Tile, int32 Cell, const FVector& Eye) const;
	int32 Num() const { return Tiles.Num(); }
	int32 NumBusy() const { return Building + Reading; }
	/** Everything within the rings is there */
	bool IsSettled() const { return bSettled; }

private:
	enum class EState : uint8 { None, Asked, Ready, Bad };
	struct FPart
	{
		EFieldsShow Shown = EFieldsShow::None, Wanted = EFieldsShow::None;
		bool bBuilding = false, bOld = false;
	};
	struct FTile
	{
		int32 X = 0, Z = 0;
		EState Data = EState::None, Ground = EState::None;
		/** 0 cells, 1 cards, 2 strips, 3 nothing */
		uint8 Zone = 3;
		/** Jobs that are still running for a tile that is gone already */
		int32 Orphans = 0;
		FPart Parts[Whole + 1];
	};

	FFieldsRings Rings;
	FFieldsBudget Budget;
	TArray<FTile> Tiles;
	int32 Building = 0, Reading = 0;
	bool bSettled = false;
};
