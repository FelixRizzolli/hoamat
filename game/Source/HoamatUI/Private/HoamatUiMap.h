#pragma once

#include "CoreMinimal.h"
#include "HoamatUiPaint.h"
#include "UObject/StrongObjectPtr.h"

class UTexture2D;

/** Positions on the map are in metres, x to the east and y to the south, as in the world */
using FMapPoint = FVector2D;

struct FHoamatMapPlace
{
	FName Id;
	bool bTown = false;
	FString German;
	FString Italian;
	FMapPoint At;
};

struct FHoamatRoad
{
	/** 0 motorway to 6 track, 7 railway, 8 river */
	int32 Class = 0;
	int32 Name = 0;
	float Width = 0;
	int32 From = 0;
	int32 To = 0;
	float Length = 0;
	TArray<FMapPoint> Points;
	FBox2D Bounds;

	static constexpr int32 Railway = 7;
	static constexpr int32 River = 8;
	bool CanDrive() const { return Class < Railway; }
};

struct FHoamatRoute
{
	TArray<FMapPoint> Points;
	/** Distance from the start and height, in metres */
	TArray<FVector2D> Profile;
	double Length = 0;
	double Climb = 0;
	double Descent = 0;
	double Seconds = 0;
	FMapPoint Goal;
};

/** What a map picture shows */
struct FHoamatMapView
{
	FMapPoint Centre;
	double MetresPerUnit = 4;
	/** Turns the map, in radians */
	float Turn = 0;
	/** Where the centre lies in the picture, from 0 to 1 */
	FVector2f Anchor = FVector2f(0.5f, 0.5f);
	bool bTowns = true;
	bool bHamlets = true;
	bool bStreets = false;
	bool bRailway = true;
	bool bContours = true;
	bool bLabels = false;
	bool bNorth = false;
	TOptional<FMapPoint> Player;
	/** Direction of the player, in radians clockwise from north */
	float PlayerYaw = 0;
	TOptional<FMapPoint> Marker;
	const FHoamatRoute* Route = nullptr;
	/** Where the player should go */
	TArray<FMapPoint> Targets;
	/** Targets outside of the picture stand at its edge */
	bool bKeepTargets = false;
	/** Parts of the picture where no names go, in its units */
	TArray<FBox2f> Covered;

	FVector2f ToPicture(const FMapPoint& Point, FVector2f Size) const;
	FMapPoint ToMap(FVector2f Point, FVector2f Size) const;
};

/** Roads, places and heights from Content/Hoamat/UI, made by pipeline/build_ui_map.py */
class FHoamatMap
{
public:
	static FHoamatMap& Get();
	static FMapPoint FromWorld(const FVector& Location) { return FMapPoint(Location.X / 100, Location.Y / 100); }

	const TArray<FHoamatMapPlace>& GetPlaces() const { return Places; }
	const FHoamatMapPlace* FindPlace(FName Id) const;
	double HeightAt(const FMapPoint& Point) const;
	FBox2D GetBounds() const { return Bounds; }

	/** Shows places and roads with both names or one of them: both, de or it */
	void SetNames(const FString& Which) { Names = Which; }
	/** First name, and the second one or an empty text. Short leaves out additions such as "an der Weinstraße". */
	void PlaceNames(const FHoamatMapPlace& Place, bool bShort, FText& First, FText& Second) const;
	FText PlaceName(FName Id) const;

	struct FNearest
	{
		int32 Road = INDEX_NONE;
		/** Index of the point after the nearest one */
		int32 Segment = 0;
		FMapPoint At;
		double Distance = 0;
	};
	FNearest Nearest(const FMapPoint& Point) const;
	void RoadNames(int32 Road, FText& First, FText& Second) const;
	TOptional<FHoamatRoute> FindRoute(const FMapPoint& From, const FMapPoint& To) const;

	void Draw(FHoamatPainter& P, const FHoamatMapView& View);
	static void DrawPin(FHoamatPainter& P, FVector2f At);
	static void DrawTarget(FHoamatPainter& P, FVector2f At, float Radius);
	/** The heights along a route */
	static void DrawProfile(FHoamatPainter& P, const FHoamatRoute& Route);

private:
	struct FNode
	{
		FMapPoint At;
		/** Roads, and whether they begin here */
		TArray<TPair<int32, bool>> Roads;
	};
	FBox2D Bounds;
	double Cell = 20;
	int32 Columns = 0;
	int32 Rows = 0;
	TArray<uint16> Heights;
	TArray<FHoamatMapPlace> Places;
	TArray<TPair<FString, FString>> RoadNameList;
	TArray<FHoamatRoad> Roads;
	TArray<FNode> Nodes;
	FString Names = TEXT("both");
	/** With and without contour lines */
	TStrongObjectPtr<UTexture2D> Relief[2];
	FSlateBrush ReliefBrush[2];

	FHoamatMap();
	const FSlateBrush* GetRelief(bool bContours);
	void Pair(const FString& German, const FString& Italian, FText& First, FText& Second) const;
};
