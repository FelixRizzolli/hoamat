#include "HoamatUiMap.h"

#include "Async/ParallelFor.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "HoamatUiLog.h"
#include "HoamatUiText.h"
#include "Misc/FileHelper.h"
#include "TextureResource.h"

namespace
{
	/** Speeds used to estimate the time of a route, by class of the road, in km/h */
	constexpr double RoadSpeed[] = { 110, 85, 60, 50, 45, 32, 24 };
	/** Speed on the way to the next junction, in m/s */
	constexpr double LocalSpeed = 14;
	/** Corners and junctions make a route longer than the speeds alone */
	constexpr double Slowness = 1.15;
	/** A goal farther than this from every road cannot be reached */
	constexpr double FarthestGoal = 400;
	/** Pixels of the relief per cell of the height grid */
	constexpr int32 Detail = 2;

	const FLinearColor& Outline()
	{
		static const FLinearColor Out = HoamatUi::Hex(TEXT("15130F"));
		return Out;
	}

	double LengthOf(const TArray<FMapPoint>& Points)
	{
		double Out = 0;
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			Out += FVector2D::Distance(Points[Index - 1], Points[Index]);
		}
		return Out;
	}

	FString Short(const FString& Name)
	{
		FString Out = Name;
		for (const TCHAR* Addition : { TEXT(" an der Weinstraße"), TEXT(" sulla Strada del Vino"), TEXT(" im Naturpark"), TEXT(" nel Parco Naturale") })
		{
			Out.RemoveFromEnd(Addition);
		}
		return Out;
	}
}

FVector2f FHoamatMapView::ToPicture(const FMapPoint& Point, FVector2f Size) const
{
	const FVector2D Offset = (Point - Centre) / MetresPerUnit;
	return FVector2f(Offset.GetRotated(FMath::RadiansToDegrees(Turn))) + Size * Anchor;
}

FMapPoint FHoamatMapView::ToMap(FVector2f Point, FVector2f Size) const
{
	return Centre + FVector2D(Point - Size * Anchor).GetRotated(-FMath::RadiansToDegrees(Turn)) * MetresPerUnit;
}

FHoamatMap& FHoamatMap::Get()
{
	static FHoamatMap Map;
	return Map;
}

FHoamatMap::FHoamatMap()
{
	const TSharedPtr<FJsonObject> Data = HoamatUi::LoadJson(TEXT("UI/map.json"));
	double X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
	const TArray<TSharedPtr<FJsonValue>>* List;
	if (!Data->TryGetNumberField(TEXT("x0"), X0) || !Data->TryGetNumberField(TEXT("z0"), Y0) || !Data->TryGetNumberField(TEXT("x1"), X1)
		|| !Data->TryGetNumberField(TEXT("z1"), Y1) || !Data->TryGetArrayField(TEXT("roads"), List))
	{
		return;
	}
	Bounds = FBox2D(FVector2D(X0, Y0), FVector2D(X1, Y1));
	Cell = Data->GetNumberField(TEXT("cell"));
	Columns = Data->GetIntegerField(TEXT("columns"));
	Rows = Data->GetIntegerField(TEXT("rows"));

	for (const TSharedPtr<FJsonValue>& Entry : *List)
	{
		const TArray<TSharedPtr<FJsonValue>>& Values = Entry->AsArray();
		const TArray<TSharedPtr<FJsonValue>>& Numbers = Values[7]->AsArray();
		FHoamatRoad& Road = Roads.AddDefaulted_GetRef();
		Road.Class = int32(Values[0]->AsNumber());
		Road.Name = int32(Values[1]->AsNumber());
		Road.Width = Values[2]->AsNumber() / 10;
		Road.From = int32(Values[4]->AsNumber());
		Road.To = int32(Values[5]->AsNumber());
		Road.Length = Values[6]->AsNumber();
		Road.Bounds = FBox2D(ForceInit);
		for (int32 Index = 0; Index + 1 < Numbers.Num(); Index += 2)
		{
			Road.Points.Emplace(X0 + Numbers[Index]->AsNumber() / 10, Y0 + Numbers[Index + 1]->AsNumber() / 10);
			Road.Bounds += Road.Points.Last();
		}
		if (Road.CanDrive() && Road.Points.Num() > 1)
		{
			Nodes.SetNum(FMath::Max3(Nodes.Num(), Road.From + 1, Road.To + 1));
			Nodes[Road.From].At = Road.Points[0];
			Nodes[Road.From].Roads.Emplace(Roads.Num() - 1, true);
			Nodes[Road.To].At = Road.Points.Last();
			Nodes[Road.To].Roads.Emplace(Roads.Num() - 1, false);
		}
	}
	for (const TSharedPtr<FJsonValue>& Entry : Data->GetArrayField(TEXT("names")))
	{
		RoadNameList.Emplace(Entry->AsArray()[0]->AsString(), Entry->AsArray()[1]->AsString());
	}
	for (const TSharedPtr<FJsonValue>& Entry : Data->GetArrayField(TEXT("places")))
	{
		const TSharedPtr<FJsonObject> Place = Entry->AsObject();
		Places.Add({ FName(Place->GetStringField(TEXT("id"))), Place->GetStringField(TEXT("kind")) == TEXT("town"),
			Place->GetStringField(TEXT("de")), Place->GetStringField(TEXT("it")), FMapPoint(Place->GetNumberField(TEXT("x")), Place->GetNumberField(TEXT("z"))) });
	}

	TArray<uint8> Bytes;
	const FString File = HoamatUi::DataFile(TEXT("UI/heights.r16"));
	if (FFileHelper::LoadFileToArray(Bytes, *File) && Bytes.Num() == Columns * Rows * 2)
	{
		Heights.SetNumUninitialized(Columns * Rows);
		FMemory::Memcpy(Heights.GetData(), Bytes.GetData(), Bytes.Num());
	}
	else
	{
		UE_LOG(LogHoamatUi, Error, TEXT("%s does not fit to map.json"), *File);
	}
}

const FHoamatMapPlace* FHoamatMap::FindPlace(FName Id) const
{
	return Places.FindByPredicate([Id](const FHoamatMapPlace& Place) { return Place.Id == Id; });
}

double FHoamatMap::HeightAt(const FMapPoint& Point) const
{
	if (Heights.IsEmpty())
	{
		return 0;
	}
	const double U = FMath::Clamp((Point.X - Bounds.Min.X) / Cell, 0., Columns - 1.001);
	const double V = FMath::Clamp((Point.Y - Bounds.Min.Y) / Cell, 0., Rows - 1.001);
	const int32 I = int32(U);
	const int32 J = int32(V);
	const uint16* At = &Heights[J * Columns + I];
	return FMath::BiLerp<double>(At[0], At[1], At[Columns], At[Columns + 1], U - I, V - J) / 10;
}

void FHoamatMap::Pair(const FString& German, const FString& Italian, FText& First, FText& Second) const
{
	const bool bItalianFirst = Names == TEXT("it") || (Names != TEXT("de") && HoamatUi::Language() == TEXT("it"));
	const FString& One = bItalianFirst ? (Italian.IsEmpty() ? German : Italian) : (German.IsEmpty() ? Italian : German);
	const FString& Two = bItalianFirst ? German : Italian;
	First = FText::AsCultureInvariant(One);
	Second = Names == TEXT("both") && Two != One ? FText::AsCultureInvariant(Two) : FText::GetEmpty();
}

void FHoamatMap::PlaceNames(const FHoamatMapPlace& Place, bool bShort, FText& First, FText& Second) const
{
	Pair(bShort ? Short(Place.German) : Place.German, bShort ? Short(Place.Italian) : Place.Italian, First, Second);
}

FText FHoamatMap::PlaceName(FName Id) const
{
	FText First, Second;
	if (const FHoamatMapPlace* Place = FindPlace(Id))
	{
		PlaceNames(*Place, true, First, Second);
	}
	return First;
}

void FHoamatMap::RoadNames(int32 Road, FText& First, FText& Second) const
{
	First = Second = FText::GetEmpty();
	if (Roads.IsValidIndex(Road) && RoadNameList.IsValidIndex(Roads[Road].Name))
	{
		Pair(RoadNameList[Roads[Road].Name].Key, RoadNameList[Roads[Road].Name].Value, First, Second);
	}
}

FHoamatMap::FNearest FHoamatMap::Nearest(const FMapPoint& Point) const
{
	FNearest Best;
	Best.Distance = UE_BIG_NUMBER;
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		const FHoamatRoad& Road = Roads[Index];
		if (!Road.CanDrive() || Road.Bounds.ComputeSquaredDistanceToPoint(Point) >= FMath::Square(Best.Distance))
		{
			continue;
		}
		for (int32 Segment = 1; Segment < Road.Points.Num(); ++Segment)
		{
			const FMapPoint& A = Road.Points[Segment - 1];
			const FVector2D Along = Road.Points[Segment] - A;
			const double Part = Along.SizeSquared() > 0 ? FMath::Clamp(FVector2D::DotProduct(Point - A, Along) / Along.SizeSquared(), 0., 1.) : 0;
			const FMapPoint At = A + Along * Part;
			const double Distance = FVector2D::Distance(Point, At);
			if (Distance < Best.Distance)
			{
				Best = { Index, Segment, At, Distance };
			}
		}
	}
	return Best;
}

TOptional<FHoamatRoute> FHoamatMap::FindRoute(const FMapPoint& From, const FMapPoint& To) const
{
	const FNearest Start = Nearest(From);
	const FNearest Goal = Nearest(To);
	if (Start.Road == INDEX_NONE || Goal.Road == INDEX_NONE || Goal.Distance > FarthestGoal)
	{
		return {};
	}
	// from a point on a road to its end or its beginning
	const auto Rest = [this](const FNearest& At, bool bToEnd)
	{
		const TArray<FMapPoint>& Points = Roads[At.Road].Points;
		TArray<FMapPoint> Out = { At.At };
		for (int32 Index = bToEnd ? At.Segment : At.Segment - 1; Points.IsValidIndex(Index); Index += bToEnd ? 1 : -1)
		{
			Out.Add(Points[Index]);
		}
		return Out;
	};

	struct FVisit
	{
		double Cost = UE_BIG_NUMBER;
		int32 Before = INDEX_NONE;
		int32 Road = INDEX_NONE;
		bool bForward = true;
	};
	TArray<FVisit> Visits;
	Visits.SetNum(Nodes.Num());
	using FOpen = TPair<double, int32>;
	TArray<FOpen> Open;
	const auto Sooner = [](const FOpen& A, const FOpen& B) { return A.Key < B.Key; };
	const auto Guess = [this, &Goal](int32 Node) { return FVector2D::Distance(Nodes[Node].At, Goal.At) / (RoadSpeed[0] / 3.6); };
	const auto Reach = [&](int32 Node, double Cost, int32 Before, int32 Road, bool bForward)
	{
		if (Cost < Visits[Node].Cost)
		{
			Visits[Node] = { Cost, Before, Road, bForward };
			Open.HeapPush(FOpen(Cost + Guess(Node), Node), Sooner);
		}
	};
	double Best = UE_BIG_NUMBER;
	int32 End = INDEX_NONE;
	TArray<FMapPoint> Direct;
	if (Start.Road == Goal.Road)
	{
		// along the same road
		const bool bForward = Start.Segment < Goal.Segment || (Start.Segment == Goal.Segment
			&& FVector2D::Distance(Roads[Start.Road].Points[Start.Segment - 1], Start.At) <= FVector2D::Distance(Roads[Start.Road].Points[Start.Segment - 1], Goal.At));
		Direct.Add(Start.At);
		for (int32 Index = bForward ? Start.Segment : Start.Segment - 1; bForward ? Index < Goal.Segment : Index >= Goal.Segment; Index += bForward ? 1 : -1)
		{
			Direct.Add(Roads[Start.Road].Points[Index]);
		}
		Direct.Add(Goal.At);
		Best = LengthOf(Direct) / LocalSpeed;
	}
	Reach(Roads[Start.Road].From, LengthOf(Rest(Start, false)) / LocalSpeed, INDEX_NONE, INDEX_NONE, false);
	Reach(Roads[Start.Road].To, LengthOf(Rest(Start, true)) / LocalSpeed, INDEX_NONE, INDEX_NONE, true);
	const double GoalCost[2] = { LengthOf(Rest(Goal, false)) / LocalSpeed, LengthOf(Rest(Goal, true)) / LocalSpeed };
	while (Open.Num())
	{
		FOpen Now;
		Open.HeapPop(Now, Sooner);
		if (Now.Key >= Best)
		{
			break;
		}
		const int32 Node = Now.Value;
		for (const bool bEnd : { false, true })
		{
			if (Node == (bEnd ? Roads[Goal.Road].To : Roads[Goal.Road].From) && Visits[Node].Cost + GoalCost[bEnd] < Best)
			{
				Best = Visits[Node].Cost + GoalCost[bEnd];
				End = Node;
				Direct.Reset();
			}
		}
		for (const TPair<int32, bool>& Way : Nodes[Node].Roads)
		{
			const FHoamatRoad& Road = Roads[Way.Key];
			Reach(Way.Value ? Road.To : Road.From, Visits[Node].Cost + Road.Length / (RoadSpeed[Road.Class] / 3.6), Node, Way.Key, Way.Value);
		}
	}
	if (End == INDEX_NONE && Direct.IsEmpty())
	{
		return {};
	}

	FHoamatRoute Out;
	Out.Goal = Goal.At;
	Out.Seconds = Best * Slowness;
	Out.Points = MoveTemp(Direct);
	if (End != INDEX_NONE)
	{
		TArray<TArray<FMapPoint>> Parts;
		const bool bViaEnd = End == Roads[Goal.Road].To && (End != Roads[Goal.Road].From || GoalCost[1] < GoalCost[0]);
		TArray<FMapPoint> Last = Rest(Goal, bViaEnd);
		Algo::Reverse(Last);
		Parts.Add(MoveTemp(Last));
		int32 Node = End;
		for (; Visits[Node].Road != INDEX_NONE; Node = Visits[Node].Before)
		{
			TArray<FMapPoint> Points = Roads[Visits[Node].Road].Points;
			if (!Visits[Node].bForward)
			{
				Algo::Reverse(Points);
			}
			Parts.Add(MoveTemp(Points));
		}
		Parts.Add(Rest(Start, Visits[Node].bForward));
		for (int32 Index = Parts.Num() - 1; Index >= 0; --Index)
		{
			Out.Points.Append(Parts[Index]);
		}
	}

	// heights along the way, without the steps of the grid
	double Height = HeightAt(Out.Points[0]);
	double Turned = Height;
	Out.Profile.Emplace(0, Height);
	for (int32 Index = 1; Index < Out.Points.Num(); ++Index)
	{
		const double Step = FVector2D::Distance(Out.Points[Index - 1], Out.Points[Index]);
		Out.Length += Step;
		Height += (HeightAt(Out.Points[Index]) - Height) * FMath::Min(1., Step / 60);
		Out.Profile.Emplace(Out.Length, Height);
		if (FMath::Abs(Height - Turned) > 4)
		{
			(Height > Turned ? Out.Climb : Out.Descent) += FMath::Abs(Height - Turned);
			Turned = Height;
		}
	}
	return Out;
}

const FSlateBrush* FHoamatMap::GetRelief(bool bContours)
{
	if (Relief[bContours] || Heights.IsEmpty())
	{
		return Relief[bContours] ? &ReliefBrush[bContours] : nullptr;
	}
	const int32 Width = (Columns - 1) * Detail;
	const int32 Height = (Rows - 1) * Detail;
	const double Step = Cell / Detail;
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(Width * Height);
	ParallelFor(Height, [&](int32 Y)
	{
		static const FVector Low(38, 41, 34), Middle(54, 51, 44), High(92, 85, 74);
		for (int32 X = 0; X < Width; ++X)
		{
			const FMapPoint At = Bounds.Min + FVector2D(X + 0.5, Y + 0.5) * Step;
			const double H = HeightAt(At);
			const double Dx = (HeightAt(At + FVector2D(Step, 0)) - HeightAt(At - FVector2D(Step, 0))) / (2 * Step);
			const double Dy = (HeightAt(At + FVector2D(0, Step)) - HeightAt(At - FVector2D(0, Step))) / (2 * Step);
			// light from the north west
			const double Light = (Dx * 0.55 + Dy * 0.55 + 0.63) / FMath::Sqrt(Dx * Dx + Dy * Dy + 1);
			const double T = (H - 210) / 1500;
			FVector Colour = (T < 0.35 ? FMath::Lerp(Low, Middle, T / 0.35) : FMath::Lerp(Middle, High, (T - 0.35) / 0.65)) * (0.45 + 0.85 * FMath::Max(0., Light));
			if (bContours)
			{
				double Line = 0;
				const double Slope = FMath::Sqrt(Dx * Dx + Dy * Dy) * Step + 0.001;
				for (const TPair<double, double>& Every : { TPair<double, double>(100, 0.15), TPair<double, double>(500, 0.2) })
				{
					const double Away = FMath::Abs(H / Every.Key - FMath::RoundToDouble(H / Every.Key)) * Every.Key / Slope;
					Line += Every.Value * FMath::Max(0., 1 - Away / 1.1);
				}
				Colour = FMath::Lerp(Colour, FVector(235), FMath::Min(Line, 0.4));
			}
			const double Edge = FMath::Clamp(FMath::Min(FMath::Min(X, Width - 1 - X), FMath::Min(Y, Height - 1 - Y)) / 26., 0., 1.);
			Pixels[Y * Width + X] = FColor(uint8(FMath::Min(Colour.X, 255.)), uint8(FMath::Min(Colour.Y, 255.)), uint8(FMath::Min(Colour.Z, 255.)),
				uint8(255 * Edge * Edge * (3 - 2 * Edge)));
		}
	});
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = Texture->AddressY = TA_Clamp;
	void* Data = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
	Texture->UpdateResource();
	Relief[bContours].Reset(Texture);
	ReliefBrush[bContours].SetResourceObject(Texture);
	ReliefBrush[bContours].ImageSize = FVector2D(Width, Height);
	ReliefBrush[bContours].DrawAs = ESlateBrushDrawType::Image;
	return &ReliefBrush[bContours];
}

void FHoamatMap::DrawPin(FHoamatPainter& P, FVector2f At)
{
	const auto Drop = [At](float Grow)
	{
		TArray<FVector2f> Out = { At + FVector2f(0, Grow * 1.4f) };
		for (int32 Index = 0; Index <= 16; ++Index)
		{
			const float Angle = 2.8f + (0.34f + 2 * UE_PI - 2.8f) * Index / 16;
			Out.Add(At + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * (14 + Grow) + FVector2f(0, -26));
		}
		return Out;
	};
	P.Shape(Drop(2.5f), At + FVector2f(0, -26), Outline());
	P.Shape(Drop(0), At + FVector2f(0, -26), HoamatUi::Colours().Gold);
	P.Dot(At + FVector2f(0, -26), 5, Outline());
}

void FHoamatMap::DrawTarget(FHoamatPainter& P, FVector2f At, float Radius)
{
	const auto Diamond = [&P, At](float Half, const FLinearColor& Colour)
	{
		P.Shape(TArray<FVector2f>{ At + FVector2f(0, -Half), At + FVector2f(Half, 0), At + FVector2f(0, Half), At + FVector2f(-Half, 0) }, At, Colour);
	};
	Diamond(Radius + 3, Outline());
	Diamond(Radius, HoamatUi::Colours().Accent);
	Diamond(Radius * 0.36f, FLinearColor::White);
}

void FHoamatMap::Draw(FHoamatPainter& P, const FHoamatMapView& View)
{
	using namespace HoamatUi;
	const FVector2f Size = P.Size;
	const double Scale = View.MetresPerUnit;
	P.Box(FVector2f::ZeroVector, Size, Hex(TEXT("1C1B18")), false);
	if (const FSlateBrush* Ground = GetRelief(View.bContours))
	{
		const FVector2f Extent(Bounds.GetSize() / Scale);
		const FVector2f Anchor = Size * View.Anchor;
		const FVector2f Pivot((View.Centre - Bounds.Min) / Scale);
		P.Brush(Ground, Anchor - Pivot, Extent, View.Turn, Pivot, FLinearColor::White);
	}

	// everything that can be seen
	const double Radius = Size.Size() * Scale;
	const FBox2D Seen(View.Centre - FVector2D(Radius), View.Centre + FVector2D(Radius));
	TArray<const FHoamatRoad*> Visible;
	for (const FHoamatRoad& Road : Roads)
	{
		const bool bTooSmall = (Scale > 14 && Road.Class > 4 && Road.CanDrive()) || (Scale > 24 && Road.Class == 4);
		if (Road.Bounds.Intersect(Seen) && !bTooSmall)
		{
			Visible.Add(&Road);
		}
	}
	const auto Path = [&](const TArray<FMapPoint>& Points)
	{
		TArray<FVector2f> Out;
		Out.Reserve(Points.Num());
		for (const FMapPoint& Point : Points)
		{
			Out.Add(View.ToPicture(Point, Size));
		}
		return Out;
	};
	// a little longer at both ends, or a dark seam shows where one piece of road ends and the next begins
	const auto Joined = [&](const TArray<FMapPoint>& Points)
	{
		TArray<FVector2f> Out = Path(Points);
		if (Out.Num() > 1)
		{
			Out[0] += (Out[0] - Out[1]).GetSafeNormal() * 1.5f;
			Out.Last() += (Out.Last() - Out.Last(1)).GetSafeNormal() * 1.5f;
		}
		return Out;
	};
	const auto WidthOf = [Scale](const FHoamatRoad& Road)
	{
		static constexpr float Least[] = { 4, 3.6f, 3.4f, 3, 2.4f, 1.7f, 1.5f, 1.5f };
		return Road.Class == FHoamatRoad::River ? FMath::Max<float>(3, Road.Width / Scale)
			: FMath::Max<float>(Least[Road.Class] * (Scale < 4 ? 1.5f : 1), Road.Width / Scale);
	};
	for (const FHoamatRoad* Road : Visible)
	{
		if (Road->Class == FHoamatRoad::River)
		{
			P.Lines(Joined(Road->Points), Hex(TEXT("6F9FB0")), WidthOf(*Road));
		}
	}
	for (const FHoamatRoad* Road : Visible)
	{
		if (View.bRailway && Road->Class == FHoamatRoad::Railway)
		{
			const TArray<FVector2f> Line = Path(Road->Points);
			P.Lines(Line, Outline(), 4);
			// dashes
			float Along = 0;
			for (int32 Index = 1; Index < Line.Num(); ++Index)
			{
				const float Length = FVector2f::Distance(Line[Index - 1], Line[Index]);
				for (float At = 0; At < Length;)
				{
					const float Phase = FMath::Fmod(Along + At, 16.f);
					const float Next = FMath::Min(Length, At + (Phase < 9 ? 9 - Phase : 16 - Phase) + 0.01f);
					if (Phase < 9)
					{
						P.Lines({ FMath::Lerp(Line[Index - 1], Line[Index], At / Length), FMath::Lerp(Line[Index - 1], Line[Index], Next / Length) }, Hex(TEXT("B7B0A4")), 2.2f);
					}
					At = Next;
				}
				Along += Length;
			}
		}
	}
	for (const FHoamatRoad* Road : Visible)
	{
		if (Road->CanDrive())
		{
			P.Lines(Path(Road->Points), Hex(TEXT("12100E"), 0.85f), WidthOf(*Road) + 2.4f);
		}
	}
	static const TCHAR* RoadColours[] = { TEXT("F3E6CF"), TEXT("EFE4D2"), TEXT("E9E0D2"), TEXT("D9D1C4"), TEXT("C4BDB1"), TEXT("A9A297"), TEXT("A9A297") };
	for (int32 Class = FHoamatRoad::Railway - 1; Class >= 0; --Class)
	{
		const FLinearColor Colour = Hex(RoadColours[Class]);
		for (const FHoamatRoad* Road : Visible)
		{
			if (Road->Class == Class)
			{
				P.Lines(Joined(Road->Points), Colour, WidthOf(*Road));
			}
		}
	}
	if (View.Route)
	{
		const TArray<FVector2f> Line = Path(View.Route->Points);
		P.Lines(Line, Outline(), 11);
		P.Lines(Line, Colours().Route, 6.5f);
	}

	TArray<FBox2f> Taken = View.Covered;
	const auto Free = [&Taken](const FBox2f& Box)
	{
		if (Taken.ContainsByPredicate([&Box](const FBox2f& Other) { return Other.Intersect(Box); }))
		{
			return false;
		}
		Taken.Add(Box);
		return true;
	};
	const auto Outlined = [](FSlateFontInfo Font)
	{
		Font.OutlineSettings = FFontOutlineSettings(2, Hex(TEXT("12100E"), 0.92f));
		return Font;
	};
	if (View.Marker)
	{
		const FVector2f At = View.ToPicture(*View.Marker, Size);
		DrawPin(P, At);
		Taken.Add(FBox2f(At - FVector2f(16, 42), At + FVector2f(16, 4)));
	}
	for (const FMapPoint& Target : View.Targets)
	{
		FVector2f At = View.ToPicture(Target, Size);
		float Half = 13;
		if (View.bKeepTargets)
		{
			// on the line from the player to it, so that the direction stays right
			const FVector2f From = Size * View.Anchor;
			const FVector2f Way = At - From;
			constexpr float Rim = 16;
			float Part = 1;
			for (int32 Axis = 0; Axis < 2; ++Axis)
			{
				const float Room = Way[Axis] > 0 ? Size[Axis] - Rim - From[Axis] : From[Axis] - Rim;
				Part = FMath::Abs(Way[Axis]) > Room ? FMath::Min(Part, Room / FMath::Abs(Way[Axis])) : Part;
			}
			At = From + Way * Part;
			Half = Part < 1 ? 9 : 11;
		}
		else if (At.X < -20 || At.X > Size.X + 20 || At.Y < -20 || At.Y > Size.Y + 20)
		{
			continue;
		}
		DrawTarget(P, At, Half);
		Taken.Add(FBox2f(At - FVector2f(18), At + FVector2f(18)));
	}
	if (View.bLabels)
	{
		for (const FHoamatMapPlace& Place : Places)
		{
			const FVector2f At = View.ToPicture(Place.At, Size);
			if (!(Place.bTown ? View.bTowns : View.bHamlets && Scale < 20) || At.X < -40 || At.X > Size.X + 40 || At.Y < -20 || At.Y > Size.Y + 20)
			{
				continue;
			}
			FText First, Second;
			PlaceNames(Place, true, First, Second);
			const FSlateFontInfo Big = Outlined(Font(Place.bTown ? 18 : 16, Place.bTown ? "Bold" : "Medium"));
			const FSlateFontInfo Small = Outlined(Font(15));
			const FVector2f A = FHoamatPainter::Measure(First, Big);
			const FVector2f B = Second.IsEmpty() ? FVector2f::ZeroVector : FHoamatPainter::Measure(Second, Small);
			const float Half = FMath::Max(A.X, B.X) / 2 + 6;
			const float Tall = A.Y + (B.Y > 0 ? B.Y - 6 : 0);
			// above its point, or below when the pin stands there
			const bool bPin = View.Marker && View.Marker->Equals(Place.At, 1);
			const float Top = bPin ? At.Y + 6 : At.Y - 10 - Tall;
			if (!Free(FBox2f(FVector2f(At.X - Half, Top), FVector2f(At.X + Half, Top + Tall + (bPin ? 0 : 18)))))
			{
				continue;
			}
			if (!bPin)
			{
				P.Dot(At, Place.bTown ? 8.5f : 6.5f, Outline());
				P.Dot(At, Place.bTown ? 7 : 5, Hex(TEXT("EDE9E1")));
			}
			P.Text(First, FVector2f(At.X, Top), Big, FLinearColor::White, 0.5f);
			if (B.Y > 0)
			{
				P.Text(Second, FVector2f(At.X, Top + A.Y - 6), Small, Hex(TEXT("CFC8BC")), 0.5f);
			}
		}
		if (View.bStreets && Scale < 5.5)
		{
			TMap<int32, int32> Written;
			const FSlateFontInfo Street = Outlined(Font(15, "Medium"));
			for (const FHoamatRoad* Road : Visible)
			{
				FText First, Second;
				RoadNames(int32(Road - Roads.GetData()), First, Second);
				if (Road->Class < 1 || !Road->CanDrive() || First.IsEmpty() || Road->Length < 160 || Written.FindRef(Road->Name) > 1)
				{
					continue;
				}
				const int32 Middle = FMath::Max(1, Road->Points.Num() / 2);
				const FVector2f A = View.ToPicture(Road->Points[Middle], Size);
				const FVector2f B = View.ToPicture(Road->Points[Middle - 1], Size);
				if (A.X < 60 || A.X > Size.X - 60 || A.Y < 20 || A.Y > Size.Y - 20)
				{
					continue;
				}
				float Angle = FMath::Atan2(A.Y - B.Y, A.X - B.X);
				Angle += Angle > UE_HALF_PI ? -UE_PI : Angle < -UE_HALF_PI ? UE_PI : 0;
				const FVector2f Extent = FHoamatPainter::Measure(First, Street);
				const FVector2f Half(FMath::Abs(FMath::Cos(Angle)) * Extent.X / 2 + 12, FMath::Abs(FMath::Sin(Angle)) * Extent.X / 2 + 12);
				if (!Free(FBox2f(A - Half, A + Half)))
				{
					continue;
				}
				++Written.FindOrAdd(Road->Name);
				const FVector2f Beside(FMath::Sin(Angle) * 15, -FMath::Cos(Angle) * 15);
				P.Text(First, A + Beside - FVector2f(0, Extent.Y / 2), Street, Hex(TEXT("E6DFD3")), 0.5f, 0, Angle);
			}
		}
	}
	const auto Turned = [](TArray<FVector2f> Points, FVector2f At, float Angle)
	{
		for (FVector2f& Point : Points)
		{
			Point = At + Point.GetRotated(FMath::RadiansToDegrees(Angle));
		}
		return Points;
	};
	if (View.Player)
	{
		const FVector2f At = View.ToPicture(*View.Player, Size);
		const float Angle = View.PlayerYaw + View.Turn;
		P.Shape(Turned({ { 0, -23 }, { 17, 18 }, { 0, 10 }, { -17, 18 } }, At, Angle), At, Outline());
		P.Shape(Turned({ { 0, -18 }, { 13, 14 }, { 0, 7 }, { -13, 14 } }, At, Angle), At, FLinearColor::White);
	}
	if (View.bNorth)
	{
		const FVector2f At(Size.X - 26, 26);
		P.Shape(Turned({ { 0, -18 }, { 11, 9 }, { -11, 9 } }, At, View.Turn), At, Outline());
		P.Shape(Turned({ { 0, -15 }, { 8, 7 }, { -8, 7 } }, At, View.Turn), At, Hex(TEXT("EDE9E1")));
	}
}

void FHoamatMap::DrawProfile(FHoamatPainter& P, const FHoamatRoute& Route)
{
	double Low = UE_BIG_NUMBER, High = -UE_BIG_NUMBER;
	for (const FVector2D& Point : Route.Profile)
	{
		Low = FMath::Min(Low, Point.Y);
		High = FMath::Max(High, Point.Y);
	}
	// a flat road stays flat
	High = FMath::Max(High, Low + 60);
	const float Bottom = P.Size.Y - 30;
	TArray<FVector2f> Line;
	for (const FVector2D& Point : Route.Profile)
	{
		Line.Emplace(Point.X / FMath::Max(Route.Length, 1.) * P.Size.X, Bottom - (Point.Y - Low) / (High - Low) * (Bottom - 6));
	}
	const HoamatUi::FColours& C = HoamatUi::Colours();
	P.Below(Line, Bottom + 3, C.Accent.CopyWithNewOpacity(0.28f), C.Accent.CopyWithNewOpacity(0.28f), 0, 0);
	P.Lines(Line, C.Route, 3);
	P.Text(HoamatUi::Height(Route.Profile[0].Y), FVector2f(0, Bottom + 5), HoamatUi::Font(HoamatUi::Size::Small), C.Soft);
	P.Text(HoamatUi::Height(Route.Profile.Last().Y), FVector2f(P.Size.X, Bottom + 5), HoamatUi::Font(HoamatUi::Size::Small), C.Soft, 1);
}
