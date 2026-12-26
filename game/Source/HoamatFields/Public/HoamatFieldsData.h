#pragma once

#include "CoreMinimal.h"

class FJsonObject;

// The fields around the villages: rows of vines and apples, trees and shrubs, from Content/Hoamat/Fields. The core
// works in metres with the axes of Unreal: x east, y south, z up. That is the frame of the tile files, too.

enum class EFieldsRole : uint8
{
	Plants,
	Post,
	Wires,
	Net,
	SideNet,
	/** Slanting post with its anchor */
	End,
	Pole,
	Gate,
	Tree,
	Shrub,
	Count
};

/** How the parts of a section look when it is damaged (lean) and broken */
struct HOAMATFIELDS_API FFieldsRoleRule
{
	/** Degrees */
	float Lean = 12, Broken = 82;
	/** Metres that it comes down when broken */
	float Drop = 0;
	/** Until it lies */
	float Seconds = 0.5f;
	/** Takes the broken mesh when it lies, if the type has one */
	bool bSwap = false;
	/** Gone when broken */
	bool bHide = false;
};

/** One mesh of the tile files */
struct HOAMATFIELDS_API FFieldsType
{
	/** Asset name; seasons add _Winter and _Spring, cards _Far */
	FName Name;
	/** Shown as long as there is no such asset */
	FName StandIn;
	/** Takes its place in winter: the folded net */
	FName Winter;
	TArray<FName> Broken;
	EFieldsRole Role = EFieldsRole::Plants;
	float Length = 0, Height = 2, Width = 1;
	/** Metres up to which it is drawn; 0: as long as its section */
	float Far = 0;
	/** The pivot is at the beginning of the section */
	bool bStart = false;
	/** Has own meshes for winter and spring */
	bool bSeasons = false;
};

struct HOAMATFIELDS_API FFieldsKind
{
	FName Name;
	/** Kind of breakables.json (HoamatDestruction); none: by the trunk */
	FName Thing;
};

/** Metres from the viewer. The second one of a pair is where it goes back, so that nothing flickers. */
struct HOAMATFIELDS_API FFieldsRings
{
	/** Real meshes */
	float Near = 150, NearLeave = 175;
	/** One card mesh for each cell; beyond that one for the tile */
	float Cells = 400, CellsLeave = 440;
	/** Cards; beyond that only strips and trees */
	float Cards = 950, CardsLeave = 1030;
	float Far = 3000, FarLeave = 3200;
	/** Sections that can break */
	float Solid = 100, SolidLeave = 125;
	/** Bare soil and grass lanes in the terrain material */
	float Ground = 380;
};

struct HOAMATFIELDS_API FFieldsBudget
{
	/** For each frame on the game thread */
	float ApplyMilliseconds = 1, GroundMilliseconds = 0.4f;
	/** At the same time in the background */
	int32 Jobs = 3, Reads = 3;
	int32 InstancesPerStep = 400, ThingsPerFrame = 80;
};

/** fields.json */
class HOAMATFIELDS_API FFieldsCatalog
{
public:
	/** False if it cannot be used at all; Problems has every single mistake */
	bool Load(const FString& Text);

	const FFieldsRoleRule& RuleOf(int32 Type) const { return Rules[int32(Types[Type].Role)]; }
	/** Kind of breakables.json for a group; Trunk in cm */
	FName ThingOf(int32 Kind, float Trunk) const;

	TArray<FFieldsType> Types;
	TArray<FFieldsKind> Kinds;
	TArray<FString> Places;
	FFieldsRoleRule Rules[int32(EFieldsRole::Count)];
	FFieldsRings Rings;
	FFieldsBudget Budget;
	TArray<FString> Problems;

private:
	struct FTrunk
	{
		float To = 0;
		FName Thing;
	};
	TArray<FTrunk> Trunks;
};

/** As in the file, 24 bytes */
struct FFieldsPacked
{
	uint16 Type, X, Z, Yaw;
	float Height;
	int16 Along, Across;
	uint8 ScaleX, ScaleY, ScaleZ, Random;
	uint32 Group;
};

/** One section of a row with its post, wires and net, or one tree: what breaks together */
struct FFieldsGroup
{
	uint32 First = 0, Field = 0;
	/** Neighbours in the row, only those in the same tile; -1: none */
	int32 Prev = INDEX_NONE, Next = INDEX_NONE;
	uint16 Count = 0, Row = 0;
	int16 Section = 0;
	uint8 Kind = 0;
	uint8 Cell = 0;
	/** Middle of the foot, with the height of the file */
	FVector Foot = FVector(0, 0, 0);
	/** Degrees; the same direction for all sections of a row */
	float Yaw = 0;
	/** Metres along the row */
	float Length = 0;
	/** cm, only trees */
	float Trunk = 0;
};

/** What makes one field different from the next; the same field has the same everywhere and always */
struct HOAMATFIELDS_API FFieldsTone
{
	/** 1 to 255. The materials make the autumn from it, from green to red; apples get only the numbers up to a brownish yellow. */
	static uint8 Number(uint32 Field, bool bApples);
	/** Grapes: 0 blue, 1 white, 2 pink. Most vineyards here are red ones. */
	static uint8 Kind(uint32 Field);
};

/** One tile of 256 m, 4 x 4 cells */
class HOAMATFIELDS_API FFieldsTile
{
public:
	static constexpr double Size = 256;
	static constexpr double Rim = 16;
	static constexpr double CellSize = 64;
	static constexpr int32 Cells = 16;
	/** Pixels of the ground classes on each side */
	static constexpr int32 GroundSize = 512;

	/** The content of an .hfi file */
	bool Read(const TArray<uint8>& Bytes, const FFieldsCatalog& Catalog, FString& Problem);

	FVector PlaceOf(const FFieldsPacked& One) const;
	static float YawOf(const FFieldsPacked& One) { return One.Yaw * (360.f / 65536.f); }

	int32 X = 0, Z = 0;
	TArray<FFieldsPacked> All;
	TArray<FFieldsGroup> Groups;
	TArray<int32> OfCell[Cells];
};

/** Reads one place: where the tiles are in the .hfp file */
struct HOAMATFIELDS_API FFieldsPack
{
	struct FPart
	{
		uint32 At = 0, Packed = 0, Full = 0;
	};
	struct FEntry
	{
		int32 X = 0, Z = 0;
		FPart Rows, Ground;
	};
	/** Bytes of the list at the beginning, from the first 8 bytes; 0 if this is no such file */
	static int64 HeadSize(const TArray<uint8>& First);
	bool ReadHead(const TArray<uint8>& Head);

	TArray<FEntry> Entries;
};
