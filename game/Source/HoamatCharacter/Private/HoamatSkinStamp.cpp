#include "HoamatSkinStamp.h"

#include "Dom/JsonObject.h"
#include "Engine/Canvas.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HoamatSkinData.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void FHoamatSkinAnchors::Read(const USkeletalMesh* Body, const USkeletalMesh* FaceMesh)
{
	Bones.Reset();
	for (const USkeletalMesh* Mesh : { FaceMesh, Body })
	{
		if (!Mesh)
		{
			continue;
		}
		const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
		TArray<FTransform> Pose = Skeleton.GetRefBonePose();
		for (int32 Bone = 0; Bone < Pose.Num(); ++Bone)
		{
			const int32 Parent = Skeleton.GetParentIndex(Bone);
			if (Parent >= 0)
			{
				Pose[Bone] *= Pose[Parent];
			}
			// the body comes last and wins for the bones both have
			Bones.Add(Skeleton.GetBoneName(Bone), Pose[Bone].GetTranslation());
		}
	}
	const FVector Left = Bones.FindRef(TEXT("FACIAL_L_Eye"));
	const FVector Right = Bones.FindRef(TEXT("FACIAL_R_Eye"));
	Face = (Left + Right) / 2;
	EyeDistance = FVector::Dist(Left, Right);
}

FHoamatProjection FHoamatProjection::Flat(const FVector& Origin, const FVector& Front, const FVector2D& Size, float Turn, float Reach)
{
	FHoamatProjection Out;
	Out.Origin = Origin;
	Out.Front = Front.GetSafeNormal();
	Out.Size = Size;
	Out.Turn = Turn;
	Out.Reach = Reach;
	return Out;
}

TArray<FCanvasUVTri> HoamatSkinStamp::Project(const FHoamatSkinSurface& Surface, const FHoamatProjection& P, const FVector2D& Pixels)
{
	const FVector Down = P.Down.GetSafeNormal();
	const FVector Front = (P.Front - Down * FVector::DotProduct(P.Front, Down)).GetSafeNormal();
	// towards the right of a viewer who looks at the skin
	const FVector Side = FVector::CrossProduct(Down, Front);
	const double Cos = FMath::Cos(P.Turn), Sin = FMath::Sin(P.Turn);

	const int32 Count = Surface.Positions.Num();
	TArray<FVector2D> At;
	TArray<double> Angles;
	TArray<uint8> Usable;
	At.SetNumUninitialized(Count);
	Angles.SetNumZeroed(Count);
	Usable.SetNumUninitialized(Count);
	for (int32 Vertex = 0; Vertex < Count; ++Vertex)
	{
		const FVector From = FVector(Surface.Positions[Vertex]) - P.Origin;
		const FVector Normal(Surface.Normals[Vertex]);
		const double Along = FVector::DotProduct(From, Down);
		if (P.bTube)
		{
			const FVector Out = From - Down * Along;
			Angles[Vertex] = FMath::Atan2(FVector::DotProduct(Out, Side), FVector::DotProduct(Out, Front));
			At[Vertex] = FVector2D(0, Along);
			Usable[Vertex] = Out.Size() < P.Reach && FVector::DotProduct(Normal, Out.GetSafeNormal()) > -0.2
				&& FMath::Abs(Along) < P.Size.Size();
		}
		else
		{
			const FVector Right = FVector::CrossProduct(Down, P.Front);
			const FVector Lower = FVector::CrossProduct(P.Front, Right);
			At[Vertex] = FVector2D(FVector::DotProduct(From, Right.GetSafeNormal()), FVector::DotProduct(From, Lower.GetSafeNormal()));
			Usable[Vertex] = FMath::Abs(FVector::DotProduct(From, P.Front)) < P.Reach && FVector::DotProduct(Normal, P.Front) > P.Facing;
		}
	}

	TArray<FCanvasUVTri> Triangles;
	for (int32 First = 0; First + 2 < Surface.Triangles.Num(); First += 3)
	{
		const int32 Corner[3] = { Surface.Triangles[First], Surface.Triangles[First + 1], Surface.Triangles[First + 2] };
		if (!Usable[Corner[0]] || !Usable[Corner[1]] || !Usable[Corner[2]])
		{
			continue;
		}
		FVector2D Picture[3];
		bool bBehind = false;
		for (int32 K = 0; K < 3; ++K)
		{
			FVector2D Point = At[Corner[K]];
			if (P.bTube)
			{
				// the angles of one triangle must not jump at the back of the tube
				const double First_ = FMath::UnwindRadians(Angles[Corner[0]] - P.Angle);
				const double Angle = First_ + FMath::UnwindRadians(Angles[Corner[K]] - Angles[Corner[0]]);
				bBehind |= !P.Repeat && FMath::Abs(Angle) > UE_PI * 0.97;
				Point.X = Angle * P.Radius;
			}
			const FVector2D Turned(Point.X * Cos + Point.Y * Sin, -Point.X * Sin + Point.Y * Cos);
			const double Width = P.bTube && P.Repeat ? UE_TWO_PI * P.Radius / P.Repeat : P.Size.X;
			Picture[K] = FVector2D(Turned.X / Width, Turned.Y / P.Size.Y) + FVector2D(0.5, 0.5);
		}
		const auto Outside = [&Picture](int32 Axis, double Low, double High)
		{
			const double A = Picture[0][Axis], B = Picture[1][Axis], C = Picture[2][Axis];
			return FMath::Max3(A, B, C) < Low || FMath::Min3(A, B, C) > High;
		};
		if (bBehind || Outside(1, 0, 1) || (!(P.bTube && P.Repeat) && Outside(0, 0, 1)))
		{
			continue;
		}
		FCanvasUVTri& Triangle = Triangles.AddDefaulted_GetRef();
		Triangle.V0_Pos = FVector2D(Surface.Uvs[Corner[0]]) * Pixels;
		Triangle.V1_Pos = FVector2D(Surface.Uvs[Corner[1]]) * Pixels;
		Triangle.V2_Pos = FVector2D(Surface.Uvs[Corner[2]]) * Pixels;
		Triangle.V0_UV = Picture[0];
		Triangle.V1_UV = Picture[1];
		Triangle.V2_UV = Picture[2];
		Triangle.V0_Color = Triangle.V1_Color = Triangle.V2_Color = FLinearColor::White;
	}
	return Triangles;
}

void HoamatSkinStamp::Draw(UObject* World, UTextureRenderTarget2D* Target, UMaterialInterface* Material, const TArray<FCanvasUVTri>& Triangles)
{
	UCanvas* Canvas = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Context;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(World, Target, Canvas, Size, Context);
	if (Canvas)
	{
		Canvas->K2_DrawMaterialTriangle(Material, Triangles);
	}
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(World, Context);
}

TSharedPtr<FJsonObject> HoamatSkinStamp::Option(const TCHAR* File, FName Entry, FName Id)
{
	static TMap<FString, TSharedPtr<FJsonObject>> Files;
	TSharedPtr<FJsonObject>& Root = Files.FindOrAdd(File);
	if (!Root)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("Hoamat/Characters/Catalog") / File));
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root);
	}
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!Root || !Root->TryGetArrayField(TEXT("entries"), Entries))
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Entries)
	{
		const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
		if (FName(*Value->AsObject()->GetStringField(TEXT("id"))) != Entry || !Value->AsObject()->TryGetArrayField(TEXT("options"), Options))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& One : *Options)
		{
			if (FName(*One->AsObject()->GetStringField(TEXT("id"))) == Id)
			{
				return One->AsObject();
			}
		}
	}
	return nullptr;
}
