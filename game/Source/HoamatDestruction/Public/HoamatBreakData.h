#pragma once

#include "CoreMinimal.h"

class FJsonObject;

// What can break and how, from Content/Hoamat/Destruction/breakables.json. The core works in metres, kilograms,
// kilonewtons, kilojoules and seconds, with the axes of Unreal: x along a thing, y through it, z up.

enum class EBreakShape : uint8 { Box, Cylinder, Ball };
enum class EBreakLook : uint8 { Solid, Glass, Leaves };

/** How a thing stands when it is damaged but still there */
enum class EBreakPose : uint8
{
	None,
	/** Falls over from its foot, away from the blow */
	Tilt,
	/** Swings open around its left edge, like a gate */
	Swing,
	/** Hangs from its upper left corner, like a shutter on one pin */
	Hang
};

/** One simple body of a thing. The parts are the stand-in look, and the pieces that fly when it breaks. */
struct HOAMATDESTRUCTION_API FBreakPart
{
	EBreakShape Shape = EBreakShape::Box;
	EBreakLook Look = EBreakLook::Solid;
	FVector Size = FVector(1, 1, 1);
	/** Centre, from the middle of the foot of the thing */
	FVector At = FVector(0, 0, 0);
	/** Degrees around z, then the tilt around y and x */
	FVector Turn = FVector(0, 0, 0);
	FVector Colour = FVector(0.5, 0.5, 0.5);
	/** Stage in which it comes off: 1, 2, or 0 for never */
	int32 Comes = 2;
	/** Only seen from this stage on, for example a stump */
	int32 From = 0;
	/** Pieces it breaks into, along its longest side */
	int32 Split = 1;
	/** Stands as it was built, whatever the rest does */
	bool bFixed = false;
	/** Nets and cloth: no piece flies when it comes off, another part takes its place */
	bool bCloth = false;
	/** Share of the mass of the thing */
	float Share = 0;
	/** Kilograms, 0: from its volume */
	float Mass = 0;
	/** Own mesh with its origin in the middle of the box, instead of the simple body */
	FString Mesh;

	bool IsSeen(int32 Stage) const { return Stage >= From && (Comes == 0 || Stage < Comes); }
};

struct HOAMATDESTRUCTION_API FBreakKind
{
	FName Id;
	/** Kind of repair.json of HoamatTasks; none: only the damage list remembers it */
	FName Repair;
	/** Metal, Glass, Wood, Stone, Vines, Crates: what it sounds like (HoamatSound) */
	FName Material;
	float Mass = 10;
	/** Below this force nothing gives way (kN) */
	float Force = 5;
	/** What it takes to break it (kJ) */
	float Energy = 1;
	FVector Size = FVector(1, 1, 1);
	TArray<FBreakPart> Parts;

	/** Never breaks: crosses, shrines, memorials */
	bool bProtected = false;
	/** Weak blows do not add up: walls of houses, big trees */
	bool bHard = false;
	/** Belongs to a building, so it is safe within the places that must not be broken, such as churches */
	bool bBuilding = false;
	/** Falls already when that on which it stands is damaged */
	bool bLoose = false;
	/** Its street goes dark when it breaks */
	bool bPower = false;
	/** Gives light */
	bool bLamp = false;
	/** Damaged from this share of the energy on */
	float LeanAt = 0.4f;
	EBreakPose Lean = EBreakPose::None, Broken = EBreakPose::None;
	float LeanDegrees = 0, BrokenDegrees = 0;
	/** Height above the foot around which it tilts */
	float Pivot = 0;
	/** Seconds until it lies or leans */
	float Seconds = 0.3f;
	/** Height of the top that comes down on others. 0: hits nobody */
	float Fall = 0;

	/** In a row: so many neighbours on each side hang when this one breaks */
	int32 Slack = 0;
	/** In a row: when so many next to each other are down, they pull down the next ones ... */
	int32 DownAfter = 0;
	/** ... but not more than these on each side */
	int32 DownMost = 0;
	/** Wires and nets that wind around a vehicle make every next one dearer */
	float Tangle = 0;

	/** Small things that fly: Dust, Chips, Leaves, Glass, Sparks, Paper, with their number at the full break */
	TMap<FName, int32> Small;
	/** Seconds of water */
	float Water = 0;
	/** People look up or run, in metres; 0: nobody cares */
	float Danger = 0;
	/** Meshes that take the place of the parts, when they are there: whole, damaged, broken */
	FString Mesh, MeshLean, MeshBroken;
	/** MeshBroken lies already, so it is only turned around. If its name ends with _A, a mesh with _B is used too. */
	bool bFallen = false;
	/** Keeps the mesh it was built with when it leans or falls: masts of the railway */
	bool bKeepMesh = false;
	/** The same for MeshLean: something that was knocked over */
	bool bLeanLies = false;
	/** Force at its top that turns it over, kN. 0: only what damages it does that. */
	float TipForce = 0;
	/** Fire in it, metres above the foot: it lights what is near when it is knocked over. 0: none */
	float Fire = 0;
	/** Strength 0..1 of the explosion when it breaks or burns */
	float Explodes = 0;
	/** False: somebody else draws it and listens to OnBroke. Boxes, pieces, dust and sound stay. */
	bool bDrawn = true;

	/** Longer than deep: falls to the front or the back only */
	bool CarriesWires() const { return bPower && Fall > 0; }
	bool IsFlat() const { return Size.X > 2.5 * Size.Y; }
};

/** Meshes of the maps that become breakable without changing the map */
struct HOAMATDESTRUCTION_API FBreakMesh
{
	/** Beginning of the name of the mesh; the longest one that fits counts */
	FString Name;
	FName Kind;
	/** From the x axis of the mesh to that of the kind */
	float Yaw = 0;
	/** Goes together with the thing that stands at the same place: the glass of a lamp */
	bool bWith = false;
	/** Its origin is at one end and its scale along x is its length: wires between masts */
	bool bAlong = false;
	/** With bAlong: the origin is in the middle */
	bool bMiddle = false;
	/** Metres from the origin up to the foot of the kind */
	float Up = 0;
	/** With bWith: goes with the nearest thing of the kind within so many metres, 0 for the same place */
	float Reach = 0;
};

struct HOAMATDESTRUCTION_API FBreakSafePlace
{
	FName Id;
	FVector At = FVector(0, 0, 0);
	float Radius = 0;
};

struct HOAMATDESTRUCTION_API FBreakLimits
{
	/** Pieces that physics moves at the same time */
	int32 Active = 120;
	/** From one break */
	int32 PerBreak = 24;
	/** Pieces that begin in one frame */
	int32 PerFrame = 30;
	/** Pieces that only lie there */
	int32 Resting = 700;
	/** Small things in the air: chips, leaves, dust, drops */
	int32 Small = 700;
	/** Invisible boxes that give collision to untouched things near the player and the vehicles */
	int32 Solid = 220;
	/** Seconds a piece may move before it is put to rest */
	float ActiveSeconds = 7;
	/** Seconds a piece lies there */
	float RestSeconds = 240;
	/** Metres from the camera beyond which there are no pieces */
	float Far = 110;
};

class HOAMATDESTRUCTION_API FBreakData
{
public:
	/** False if it cannot be used at all; Problems has every single mistake */
	bool Load(const FString& Breakables, const FString& SafePlaces);

	/**
	 * More kinds from the file of another topic, after Load. A kind may be a copy: {"like": "vine_steel", "drawn": false}.
	 * Names that are taken already are a mistake, unless the entry has "_change": then only its looks and tip_force are
	 * new. "mesh_folder" of the file is put before names of meshes without a path; "meshes" is as in the main file.
	 */
	void AddKinds(const FString& Breakables, const FString& File);

	int32 FindKind(FName Id) const;
	/** Null if this mesh does not break */
	const FBreakMesh* FindMesh(const FString& MeshName) const;
	TArray<FBreakKind> Kinds;
	TArray<FBreakMesh> Meshes;
	TArray<FBreakSafePlace> Safe;
	FBreakLimits Limits;
	TArray<FString> Problems;

private:
	void ReadKind(FName Id, const FJsonObject& From);
	void ReadPart(FBreakKind& Kind, const FJsonObject& From);
	void ReadParts(FBreakKind& Kind, const FJsonObject& From);
	void ReadMeshes(const FJsonObject& Root);
	void ReadLooks(FBreakKind& Kind, const FJsonObject& From);
	FString PathOf(const FString& Mesh) const;

	/** Of the file that is read now */
	FString Folder;

	TMap<FName, int32> ByName;
};
