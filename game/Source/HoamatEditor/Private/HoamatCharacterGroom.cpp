#include "HoamatCharacterGroom.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "GroomAsset.h"
#include "HairAttributes.h"
#include "HairDescription.h"
#include "SkeletalMeshAttributes.h"

using UE::Geometry::FDynamicMesh3;
using UE::Geometry::FDynamicMeshAABBTree3;

namespace
{
	/** Height of the hairline over the eyes, around the head: 0 degrees is the forehead, 180 the neck */
	float Hairline(float Degrees, const TArray<FVector2f>& Curve)
	{
		for (int32 Key = 1; Key < Curve.Num(); ++Key)
		{
			if (Degrees <= Curve[Key].X)
			{
				const float Alpha = (Degrees - Curve[Key - 1].X) / (Curve[Key].X - Curve[Key - 1].X);
				return FMath::Lerp(Curve[Key - 1].Y, Curve[Key].Y, Alpha);
			}
		}
		return Curve.Last().Y;
	}

	struct FScalp
	{
		FDynamicMesh3 Mesh;
		TUniquePtr<FDynamicMeshAABBTree3> Tree;

		explicit FScalp(const FMeshDescription& Face)
		{
			FMeshDescription& Mutable = const_cast<FMeshDescription&>(Face);
			const TPolygonGroupAttributesConstRef<FName> Slots = FSkeletalMeshAttributes(Mutable).GetPolygonGroupMaterialSlotNames();
			for (const FTriangleID Triangle : Face.Triangles().GetElementIDs())
			{
				// only the skin of the head, not eyes, teeth or lashes
				if (!Slots[Face.GetTrianglePolygonGroup(Triangle)].ToString().StartsWith(TEXT("head_")))
				{
					continue;
				}
				int32 Corners[3];
				int32 Corner = 0;
				for (const FVertexID Vertex : Face.GetTriangleVertices(Triangle))
				{
					Corners[Corner++] = Mesh.AppendVertex(FVector3d(Face.GetVertexPositions()[Vertex]));
				}
				Mesh.AppendTriangle(Corners[0], Corners[1], Corners[2]);
			}
			Tree = MakeUnique<FDynamicMeshAABBTree3>(&Mesh);
		}

		/** Nearest point of the skin and the direction pointing out of the head there */
		void Nearest(const FVector3f& Point, const FVector3f& Centre, FVector3f& OnSkin, FVector3f& Out) const
		{
			double Distance = 0;
			const int32 Triangle = Tree->FindNearestTriangle(FVector3d(Point), Distance);
			FVector3d A, B, C;
			Mesh.GetTriVertices(Triangle, A, B, C);
			OnSkin = FVector3f(FMath::ClosestPointOnTriangleToPoint(FVector(Point), FVector(A), FVector(B), FVector(C)));
			Out = FVector3f(FVector3d::CrossProduct(B - A, C - A).GetSafeNormal());
			if (FVector3f::DotProduct(Out, OnSkin - Centre) < 0)
			{
				Out = -Out;
			}
		}

		/** Random points on the triangles that pass, spread by area */
		template <typename TFilter>
		TArray<FVector3f> Scatter(int32 Count, FRandomStream& Random, const TFilter& Keep) const
		{
			TArray<float> Areas;
			TArray<int32> Triangles;
			float Total = 0;
			for (const int32 Triangle : Mesh.TriangleIndicesItr())
			{
				FVector3d A, B, C;
				Mesh.GetTriVertices(Triangle, A, B, C);
				if (Keep(FVector3f((A + B + C) / 3)))
				{
					Total += FVector3d::CrossProduct(B - A, C - A).Size() / 2;
					Areas.Add(Total);
					Triangles.Add(Triangle);
				}
			}
			TArray<FVector3f> Out;
			while (Out.Num() < Count && Triangles.Num())
			{
				const int32 Index = FMath::Min(Algo::LowerBound(Areas, Random.FRand() * Total), Triangles.Num() - 1);
				FVector3d A, B, C;
				Mesh.GetTriVertices(Triangles[Index], A, B, C);
				const float R = FMath::Sqrt(Random.FRand());
				const float S = Random.FRand();
				Out.Add(FVector3f(A * (1 - R) + B * (R * (1 - S)) + C * (R * S)));
			}
			return Out;
		}
	};

	UGroomAsset* Save(const TArray<TArray<FVector3f>>& Strands, float Width, UPackage* Package, const TCHAR* Name, TArray<FString>& Log)
	{
		FHairDescription Description;
		int32 Vertices = 0;
		for (const TArray<FVector3f>& Strand : Strands)
		{
			const FStrandID Id = Description.AddStrand();
			SetHairStrandAttribute(Description, Id, HairAttribute::Strand::VertexCount, Strand.Num());
			SetHairStrandAttribute(Description, Id, HairAttribute::Strand::GroupID, 0);
			for (int32 Point = 0; Point < Strand.Num(); ++Point)
			{
				const FVertexID Vertex = Description.AddVertex();
				SetHairVertexAttribute(Description, Vertex, HairAttribute::Vertex::Position, Strand[Point]);
				// thinner towards the tip
				SetHairVertexAttribute(Description, Vertex, HairAttribute::Vertex::Width, Width * (1 - 0.7f * Point / (Strand.Num() - 1)));
				++Vertices;
			}
		}

		UGroomAsset* Groom = NewObject<UGroomAsset>(Package, Name, RF_Public | RF_Standalone);
		Groom->SetNumGroup(1);
		Groom->CommitHairDescription(MoveTemp(Description), EHairDescriptionType::Source);
		if (!Groom->CacheDerivedDatas())
		{
			Log.Add(FString::Printf(TEXT("error: groom %s could not be built"), Name));
			return nullptr;
		}
		FAssetRegistryModule::AssetCreated(Groom);
		Groom->MarkPackageDirty();
		Log.Add(FString::Printf(TEXT("%s: %d strands, %d points"), Name, Strands.Num(), Vertices));
		return Groom;
	}
}

UGroomAsset* HoamatGroom::Scalp(const FMeshDescription& Face, const FVector3f& Eyes, const FJsonObject& Settings, UPackage* Package, const TCHAR* Name, TArray<FString>& Log)
{
	TArray<FVector2f> Line;
	for (const TSharedPtr<FJsonValue>& Key : Settings.GetArrayField(TEXT("hairline")))
	{
		Line.Add(FVector2f(Key->AsArray()[0]->AsNumber(), Key->AsArray()[1]->AsNumber()));
	}
	const int32 Count = Settings.GetIntegerField(TEXT("strands"));
	const float TopLength = Settings.GetNumberField(TEXT("lengthTop"));
	const float SideLength = Settings.GetNumberField(TEXT("lengthSides"));
	const float Lift = Settings.GetNumberField(TEXT("lift"));
	constexpr int32 Points = 8;

	const FScalp Skin(Face);
	// middle of the skull: behind the eyes, a bit higher
	const FVector3f Centre = Eyes + FVector3f(0, -9, 2);
	FRandomStream Random(7);
	const auto Grows = [&](const FVector3f& Point)
	{
		const float Around = FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(Point.X), Point.Y - Centre.Y));
		return Point.Z - Eyes.Z > Hairline(Around, Line) + 0.45f * FMath::PerlinNoise3D(FVector(Point) * 1.3);
	};
	// a little noise gives the hairline a broken edge instead of a cut line
	const TArray<FVector3f> Roots = Skin.Scatter(Count, Random, Grows);

	TArray<TArray<FVector3f>> Strands;
	for (const FVector3f& Root : Roots)
	{
		FVector3f OnSkin, Out;
		Skin.Nearest(Root, Centre, OnSkin, Out);
		const float Height = Root.Z - Eyes.Z;
		const float Top = FMath::SmoothStep(6.0f, 11.0f, Height);
		// combed forward and to one side on top, down and back at the sides
		const FVector3f Comb = FMath::Lerp(FVector3f(0, -0.35f, -1), FVector3f(0.75f, 0.65f, -0.15f), Top).GetSafeNormal();
		FVector3f Along = (Comb - Out * FVector3f::DotProduct(Comb, Out)).GetSafeNormal();
		const float Edge = FMath::Clamp((Height - Hairline(FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(Root.X), Root.Y - Centre.Y)), Line)) / 1.5f, 0.25f, 1.0f);
		const float Length = FMath::Lerp(SideLength, TopLength, Top) * Edge * Random.FRandRange(0.8f, 1.15f);
		const float Step = Length / (Points - 1);
		FVector3f Direction = (Along + Out * (Lift + Random.FRandRange(-0.1f, 0.25f)) + FVector3f(Random.VRand()) * 0.18f).GetSafeNormal();

		TArray<FVector3f>& Strand = Strands.AddDefaulted_GetRef();
		FVector3f Point = Root - Out * 0.05f;
		Strand.Add(Point);
		for (int32 Index = 1; Index < Points; ++Index)
		{
			Point += Direction * Step;
			FVector3f Under, Away;
			Skin.Nearest(Point, Centre, Under, Away);
			const float Wanted = FMath::Min(0.12f * Index, Lift * 1.5f);
			const float Above = FVector3f::DotProduct(Point - Under, Away);
			if (Above < Wanted)
			{
				Point += Away * (Wanted - Above);
			}
			Strand.Add(Point);
			Along = (Comb - Away * FVector3f::DotProduct(Comb, Away)).GetSafeNormal();
			Direction = FMath::Lerp(Direction, Along, 0.45f).GetSafeNormal();
		}
	}

	// strands gather into locks, more at the tips
	const int32 Locks = Settings.GetIntegerField(TEXT("locks"));
	for (int32 Index = Locks; Index < Strands.Num(); ++Index)
	{
		int32 Best = 0;
		float Distance = MAX_flt;
		for (int32 Lock = 0; Lock < FMath::Min(Locks, Strands.Num()); ++Lock)
		{
			const float D = FVector3f::DistSquared(Strands[Index][0], Strands[Lock][0]);
			if (D < Distance)
			{
				Distance = D;
				Best = Lock;
			}
		}
		if (Distance < 2.0f)
		{
			const FVector3f Offset = Strands[Index][0] - Strands[Best][0];
			for (int32 Point = 1; Point < Points; ++Point)
			{
				const float T = float(Point) / (Points - 1);
				Strands[Index][Point] = FMath::Lerp(Strands[Index][Point], Strands[Best][Point] + Offset * 0.3f, 0.6f * T);
			}
		}
	}
	return Save(Strands, Settings.GetNumberField(TEXT("width")), Package, Name, Log);
}

UGroomAsset* HoamatGroom::Brows(const FMeshDescription& Face, const FVector3f& Eyes, const FJsonObject& Settings, UPackage* Package, const TCHAR* Name, TArray<FString>& Log)
{
	// x from the middle of the face and z over the eyes, from the inner to the outer end
	TArray<FVector2f> Curve;
	for (const TSharedPtr<FJsonValue>& Key : Settings.GetArrayField(TEXT("curve")))
	{
		Curve.Add(FVector2f(Key->AsArray()[0]->AsNumber(), Key->AsArray()[1]->AsNumber()));
	}
	const float Half = Settings.GetNumberField(TEXT("halfWidth"));
	const float Length = Settings.GetNumberField(TEXT("length"));
	const FScalp Skin(Face);
	const FVector3f Centre = Eyes + FVector3f(0, -9, 2);
	FRandomStream Random(11);

	int32 Segment = 0;
	const auto Distance = [&](const FVector3f& Point)
	{
		const FVector P(FMath::Abs(Point.X), 0, Point.Z - Eyes.Z);
		float Best = MAX_flt;
		for (int32 Key = 1; Key < Curve.Num(); ++Key)
		{
			const float D = FMath::PointDistToSegment(P, FVector(Curve[Key - 1].X, 0, Curve[Key - 1].Y), FVector(Curve[Key].X, 0, Curve[Key].Y));
			if (D < Best)
			{
				Best = D;
				Segment = Key;
			}
		}
		return Best;
	};
	const TArray<FVector3f> Candidates = Skin.Scatter(Settings.GetIntegerField(TEXT("strands")) * 4, Random,
		[&](const FVector3f& Point) { return Point.Y > Centre.Y + 5 && Distance(Point) < Half * 2.5f; });

	TArray<TArray<FVector3f>> Strands;
	for (const FVector3f& Root : Candidates)
	{
		const float D = Distance(Root);
		// thinner towards the outer end and soft at the borders
		const float Outer = FMath::GetRangePct(Curve[0].X, Curve.Last().X, FMath::Abs(Root.X));
		if (D > Half * (1 - 0.55f * FMath::Clamp(Outer, 0.0f, 1.0f)) * FMath::Sqrt(Random.FRand() + 0.2f) || Strands.Num() >= Settings.GetIntegerField(TEXT("strands")))
		{
			continue;
		}
		const FVector2f Way = (Curve[Segment] - Curve[Segment - 1]).GetSafeNormal();
		const float Up = 0.9f * (1 - FMath::Clamp(Outer * 2.0f, 0.0f, 1.0f));
		const FVector3f Comb = FVector3f(Way.X * FMath::Sign(Root.X), 0, Way.Y + Up).GetSafeNormal();
		FVector3f OnSkin, Out;
		Skin.Nearest(Root, Centre, OnSkin, Out);
		const FVector3f Along = (Comb - Out * FVector3f::DotProduct(Comb, Out)).GetSafeNormal();
		TArray<FVector3f>& Strand = Strands.AddDefaulted_GetRef();
		const float Long = Length * Random.FRandRange(0.7f, 1.2f);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const float T = Index / 3.0f;
			Strand.Add(Root + Along * (Long * T) + Out * (0.12f * T) + FVector3f(Random.VRand()) * (0.04f * T));
		}
	}
	return Save(Strands, Settings.GetNumberField(TEXT("width")), Package, Name, Log);
}
