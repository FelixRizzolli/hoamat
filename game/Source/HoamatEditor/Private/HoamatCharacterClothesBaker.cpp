#include "HoamatCharacterClothesBaker.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Async/ParallelFor.h"
#include "BoneWeights.h"
#include "DNAAssetUserData.h"
#include "Engine/SkeletalMesh.h"
#include "HoamatCharacterData.h"
#include "HoamatClothesData.h"
#include "Misc/FileHelper.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SkeletalMeshAttributes.h"

namespace
{
	using FDeltas = TMap<int32, FVector3f>;

	/** The skin of one person: the body, then the skin of the head, welded where the two meet */
	struct FWholeSkin
	{
		struct FPoint
		{
			bool bHead;
			FVertexID Vertex;
		};
		TArray<FPoint> Points;
		TArray<FVector3f> Positions;
		TArray<TArray<TPair<int32, float>>> Weights;
		TArray<int32> Triangles;
	};

	FWholeSkin ReadSkin(const USkeletalMesh* Body, const USkeletalMesh* Face)
	{
		FWholeSkin Out;
		const FReferenceSkeleton& BodyBones = Body->GetRefSkeleton();
		const auto Add = [&](FMeshDescription& Mesh, const FReferenceSkeleton& Skeleton, bool bHead, FVertexID Vertex)
		{
			const int32 Index = Out.Points.Add({ bHead, Vertex });
			Out.Positions.Add(Mesh.GetVertexPositions()[Vertex]);
			TMap<int32, float> Sum;
			for (const UE::AnimationCore::FBoneWeight Weight : FSkeletalMeshAttributes(Mesh).GetVertexSkinWeights().Get(Vertex))
			{
				// joints only the face has count for their nearest parent on the body
				int32 Bone = Weight.GetBoneIndex();
				int32 Other = INDEX_NONE;
				for (; Bone >= 0 && Other == INDEX_NONE; Bone = Skeleton.GetParentIndex(Bone))
				{
					Other = BodyBones.FindBoneIndex(Skeleton.GetBoneName(Bone));
				}
				Sum.FindOrAdd(FMath::Max(Other, 0)) += Weight.GetWeight();
			}
			Out.Weights.Add(Sum.Array());
			return Index;
		};

		FMeshDescription& BodyMesh = *Body->GetMeshDescription(0);
		TMap<FVertexID, int32> FromBody;
		for (const FTriangleID Triangle : BodyMesh.Triangles().GetElementIDs())
		{
			for (const FVertexID Vertex : BodyMesh.GetTriangleVertices(Triangle))
			{
				int32* Index = FromBody.Find(Vertex);
				Out.Triangles.Add(Index ? *Index : FromBody.Add(Vertex, Add(BodyMesh, BodyBones, false, Vertex)));
			}
		}
		const TArray<FVector3f> Seam = Out.Positions;
		TMap<FIntVector, int32> Cells;
		const auto Cell = [](const FVector3f& P) { return FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); };
		TMultiMap<FIntVector, int32> Grid;
		for (int32 Index = 0; Index < Seam.Num(); ++Index)
		{
			Grid.Add(Cell(Seam[Index]), Index);
		}

		FMeshDescription& FaceMesh = *Face->GetMeshDescription(0);
		const TPolygonGroupAttributesConstRef<FName> Slots = FSkeletalMeshAttributes(FaceMesh).GetPolygonGroupMaterialSlotNames();
		TMap<FVertexID, int32> FromFace;
		for (const FTriangleID Triangle : FaceMesh.Triangles().GetElementIDs())
		{
			if (!Slots[FaceMesh.GetTrianglePolygonGroup(Triangle)].ToString().StartsWith(TEXT("head")))
			{
				continue;
			}
			int32 Corner[3];
			int32 At = 0;
			for (const FVertexID Vertex : FaceMesh.GetTriangleVertices(Triangle))
			{
				if (const int32* Index = FromFace.Find(Vertex))
				{
					Corner[At++] = *Index;
					continue;
				}
				const FVector3f P = FaceMesh.GetVertexPositions()[Vertex];
				int32 Welded = INDEX_NONE;
				TArray<int32> Near;
				for (int32 X = -1; X <= 1; ++X)
				{
					for (int32 Y = -1; Y <= 1; ++Y)
					{
						for (int32 Z = -1; Z <= 1; ++Z)
						{
							Grid.MultiFind(Cell(P) + FIntVector(X, Y, Z), Near);
							for (const int32 Other : Near)
							{
								Welded = FVector3f::DistSquared(P, Seam[Other]) < 0.0004f ? Other : Welded;
							}
							Near.Reset();
						}
					}
				}
				Corner[At++] = FromFace.Add(Vertex, Welded == INDEX_NONE ? Add(FaceMesh, Face->GetRefSkeleton(), true, Vertex) : Welded);
			}
			if (Corner[0] != Corner[1] && Corner[1] != Corner[2] && Corner[2] != Corner[0])
			{
				Out.Triangles.Append(Corner, 3);
			}
		}
		return Out;
	}

	TArray<double> Numbers(const FJsonObject& From, const TCHAR* Field)
	{
		TArray<double> Out;
		for (const TSharedPtr<FJsonValue>& Value : From.GetArrayField(Field))
		{
			Out.Add(Value->AsNumber());
		}
		return Out;
	}

	/** Vertex, x, y, z, ... */
	FDeltas ReadDeltas(const TArray<TSharedPtr<FJsonValue>>& List)
	{
		FDeltas Out;
		for (int32 At = 0; At + 3 < List.Num(); At += 4)
		{
			Out.Add(int32(List[At]->AsNumber()), FVector3f(List[At + 1]->AsNumber(), List[At + 2]->AsNumber(), List[At + 3]->AsNumber()));
		}
		return Out;
	}

	void Commit(USkeletalMesh* Mesh, int32 Lod, const FMeshDescription& Description)
	{
		Mesh->CreateMeshDescription(Lod, FMeshDescription(Description));
		Mesh->CommitMeshDescription(Lod);
	}

	void AddDeltas(FMeshDescription& Mesh, FName Name, const FDeltas& Deltas)
	{
		FSkeletalMeshAttributes Attributes(Mesh);
		Attributes.RegisterMorphTargetAttribute(Name, false);
		TVertexAttributesRef<FVector3f> Out = Attributes.GetVertexMorphPositionDelta(Name);
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			Out[Vertex] = Deltas.FindRef(Vertex.GetValue());
		}
	}

	/** Puts morph targets on every level of detail; a coarse level takes them from the nearest point of the finest */
	void AddToAllLods(USkeletalMesh* Mesh, const TMap<FName, FDeltas>& Morphs)
	{
		if (!Morphs.Num())
		{
			return;
		}
		TArray<FVector3f> Full;
		{
			const FMeshDescription& Finest = *Mesh->GetMeshDescription(0);
			Full.Init(FVector3f(1e9f), Finest.Vertices().GetArraySize());
			for (const FVertexID Vertex : Finest.Vertices().GetElementIDs())
			{
				Full[Vertex.GetValue()] = Finest.GetVertexPositions()[Vertex];
			}
		}
		const int32 Lods = Mesh->GetImportedModel()->LODModels.Num();
		for (int32 Lod = 0; Lod < Lods; ++Lod)
		{
			if (!Mesh->HasMeshDescription(Lod))
			{
				continue;
			}
			FMeshDescription Description = *Mesh->GetMeshDescription(Lod);
			TArray<int32> Nearest;
			if (Lod > 0)
			{
				Nearest.SetNumZeroed(Description.Vertices().GetArraySize());
				for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
				{
					const FVector3f P = Description.GetVertexPositions()[Vertex];
					float Best = MAX_flt;
					for (int32 Other = 0; Other < Full.Num(); ++Other)
					{
						const float Distance = FVector3f::DistSquared(P, Full[Other]);
						if (Distance < Best)
						{
							Best = Distance;
							Nearest[Vertex.GetValue()] = Other;
						}
					}
				}
			}
			for (const TPair<FName, FDeltas>& Morph : Morphs)
			{
				if (Lod == 0)
				{
					AddDeltas(Description, Morph.Key, Morph.Value);
					continue;
				}
				FDeltas Coarse;
				for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
				{
					if (const FVector3f* Delta = Morph.Value.Find(Nearest[Vertex.GetValue()]))
					{
						Coarse.Add(Vertex.GetValue(), *Delta);
					}
				}
				AddDeltas(Description, Morph.Key, Coarse);
			}
			Commit(Mesh, Lod, Description);
		}
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
	}
}

namespace
{
	TArray<FName> SliderMorphs(const FMeshDescription& Mesh)
	{
		TArray<FName> Out = FSkeletalMeshConstAttributes(Mesh).GetMorphTargetNames();
		Out.RemoveAll([](FName Name) { return Name.ToString().StartsWith(TEXT("hide_")); });
		return Out;
	}

	/** For each point of a level of detail the nearest point of the finest */
	TArray<int32> NearestFine(const FMeshDescription& Lod, const TArray<FVector3f>& Fine)
	{
		TArray<int32> Out;
		Out.SetNumZeroed(Lod.Vertices().GetArraySize());
		for (const FVertexID Vertex : Lod.Vertices().GetElementIDs())
		{
			const FVector3f P = Lod.GetVertexPositions()[Vertex];
			float Best = MAX_flt;
			for (int32 Other = 0; Other < Fine.Num(); ++Other)
			{
				const float Distance = FVector3f::DistSquared(P, Fine[Other]);
				if (Distance < Best)
				{
					Best = Distance;
					Out[Vertex.GetValue()] = Other;
				}
			}
		}
		return Out;
	}

	TArray<FVector3f> VertexList(const FMeshDescription& Mesh)
	{
		TArray<FVector3f> Out;
		Out.Init(FVector3f(1e9f), Mesh.Vertices().GetArraySize());
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			Out[Vertex.GetValue()] = Mesh.GetVertexPositions()[Vertex];
		}
		return Out;
	}

	/** Changes the offsets of one morph target and lets its normals change by Keep (per point) of what they did */
	void SetOffsets(FMeshDescription& Mesh, FName Name, const TArray<FVector3f>& Offsets, const TArray<float>& Keep)
	{
		FSkeletalMeshAttributes Attributes(Mesh);
		// a coarser level can have lost a morph that moved none of its points
		if (!Attributes.GetMorphTargetNames().Contains(Name))
		{
			Attributes.RegisterMorphTargetAttribute(Name, false);
		}
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexMorphPositionDelta(Name);
		const bool bNormals = Attributes.HasMorphTargetNormalsAttribute(Name);
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			Positions[Vertex] = Offsets[Vertex.GetValue()];
			if (bNormals)
			{
				TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceMorphNormalDelta(Name);
				for (const FVertexInstanceID Instance : Mesh.GetVertexVertexInstanceIDs(Vertex))
				{
					Normals[Instance] = Normals[Instance] * Keep[Vertex.GetValue()];
				}
			}
		}
	}

	TArray<FVector3f> Offsets(const FMeshDescription& Mesh, FName Name)
	{
		TArray<FVector3f> Out;
		Out.SetNumZeroed(Mesh.Vertices().GetArraySize());
		const FSkeletalMeshConstAttributes Attributes(Mesh);
		if (Attributes.GetMorphTargetNames().Contains(Name))
		{
			const TVertexAttributesConstRef<FVector3f> Delta = Attributes.GetVertexMorphPositionDelta(Name);
			for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
			{
				Out[Vertex.GetValue()] = Delta[Vertex];
			}
		}
		return Out;
	}

	void Finish(USkeletalMesh* Mesh)
	{
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
	}
}

bool UHoamatCharacterClothesBaker::Calm(USkeletalMesh* Mesh, USkeletalMesh* Source, const TArray<float>& Loose, float Sigma)
{
	if (!Mesh || !Source || Sigma <= 0 || Loose.Num() != Mesh->GetMeshDescription(0)->Vertices().Num())
	{
		return false;
	}
	// copies, because the source may be the mesh that is being changed
	const FMeshDescription From = *Source->GetMeshDescription(0);
	const FMeshDescription Fine = *Mesh->GetMeshDescription(0);
	const TArray<FVector3f> FromPoints = VertexList(From);
	const TArray<FVector3f> FinePoints = VertexList(Fine);
	const TArray<FName> Names = SliderMorphs(Fine);
	// all morphs of a point side by side, they are read together
	const int32 Count = Names.Num();
	TArray<FVector3f> FromOffsets;
	FromOffsets.SetNumZeroed(FromPoints.Num() * Count);
	for (int32 Morph = 0; Morph < Count; ++Morph)
	{
		const TArray<FVector3f> Of = Offsets(From, Names[Morph]);
		for (int32 At = 0; At < FromPoints.Num(); ++At)
		{
			FromOffsets[At * Count + Morph] = Of[At];
		}
	}

	// the smooth field at every point of the finest level
	const float Reach = 2 * Sigma;
	const auto Cell = [Reach](const FVector3f& P)
	{
		return FIntVector(FMath::FloorToInt32(P.X / Reach), FMath::FloorToInt32(P.Y / Reach), FMath::FloorToInt32(P.Z / Reach));
	};
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 At = 0; At < FromPoints.Num(); ++At)
	{
		Grid.FindOrAdd(Cell(FromPoints[At])).Add(At);
	}
	TArray<TArray<FVector3f>> Smooth;
	Smooth.SetNum(Names.Num());
	for (TArray<FVector3f>& List : Smooth)
	{
		List.SetNumZeroed(FinePoints.Num());
	}
	ParallelFor(FinePoints.Num(), [&](int32 Point)
	{
		if (Loose[Point] <= 0)
		{
			return;
		}
		float Total = 0;
		TArray<FVector3f> Sum;
		Sum.SetNumZeroed(Count);
		const FIntVector Home = Cell(FinePoints[Point]);
		for (int32 X = -1; X <= 1; ++X)
		{
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				for (int32 Z = -1; Z <= 1; ++Z)
				{
					if (const TArray<int32>* Near = Grid.Find(Home + FIntVector(X, Y, Z)))
					{
						for (const int32 Other : *Near)
						{
							const float Square = FVector3f::DistSquared(FinePoints[Point], FromPoints[Other]);
							if (Square < Reach * Reach)
							{
								const float Weight = FMath::Exp(-Square / (Sigma * Sigma));
								Total += Weight;
								const FVector3f* Of = FromOffsets.GetData() + Other * Count;
								for (int32 Morph = 0; Morph < Count; ++Morph)
								{
									Sum[Morph] += Of[Morph] * Weight;
								}
							}
						}
					}
				}
			}
		}
		for (int32 Morph = 0; Morph < Count; ++Morph)
		{
			Smooth[Morph][Point] = Sum[Morph] / FMath::Max(Total, 1e-6f);
		}
	});

	const int32 Lods = Mesh->GetImportedModel()->LODModels.Num();
	for (int32 Lod = 0; Lod < Lods; ++Lod)
	{
		if (!Mesh->HasMeshDescription(Lod))
		{
			continue;
		}
		FMeshDescription Description = *Mesh->GetMeshDescription(Lod);
		const TArray<int32> Nearest = NearestFine(Description, FinePoints);
		TArray<float> Keep;
		Keep.SetNumZeroed(Description.Vertices().GetArraySize());
		for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
		{
			Keep[Vertex.GetValue()] = 1 - FMath::Clamp(Loose[Nearest[Vertex.GetValue()]], 0.f, 1.f);
		}
		for (int32 Morph = 0; Morph < Names.Num(); ++Morph)
		{
			TArray<FVector3f> Out = Offsets(Description, Names[Morph]);
			for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
			{
				const int32 At = Vertex.GetValue();
				const float Share = 1 - Keep[At];
				if (Share > 0)
				{
					Out[At] = FMath::Lerp(Out[At], Smooth[Morph][Nearest[At]], Share);
				}
			}
			SetOffsets(Description, Names[Morph], Out, Keep);
		}
		Commit(Mesh, Lod, Description);
	}
	Finish(Mesh);
	return true;
}

bool UHoamatCharacterClothesBaker::Stiffen(USkeletalMesh* Mesh, const TArray<int32>& Groups, const TArray<float>& Weights)
{
	if (!Mesh || Groups.Num() != Mesh->GetMeshDescription(0)->Vertices().Num() || Weights.Num() != Groups.Num())
	{
		return false;
	}
	const TArray<FVector3f> FinePoints = VertexList(*Mesh->GetMeshDescription(0));
	const int32 Lods = Mesh->GetImportedModel()->LODModels.Num();
	struct FFit
	{
		FVector3f Move = FVector3f::ZeroVector;
		FVector3f Turn = FVector3f::ZeroVector;
		float Grow = 0;
	};
	TMap<FName, TMap<int32, FFit>> Fits;
	TMap<int32, FVector3f> Centres;
	{
		TMap<int32, float> Sums;
		for (int32 At = 0; At < FinePoints.Num(); ++At)
		{
			Centres.FindOrAdd(Groups[At]) += FinePoints[At] * Weights[At];
			Sums.FindOrAdd(Groups[At]) += Weights[At];
		}
		for (TPair<int32, FVector3f>& Centre : Centres)
		{
			Centre.Value /= FMath::Max(Sums[Centre.Key], 1e-6f);
		}
		// the common move, growth and turn of each group, per slider: glasses tilt when one ear sits higher
		const FMeshDescription& Fine = *Mesh->GetMeshDescription(0);
		for (const FName Name : SliderMorphs(Fine))
		{
			const TArray<FVector3f> Delta = Offsets(Fine, Name);
			TMap<int32, FFit>& Fit = Fits.Add(Name);
			for (int32 At = 0; At < FinePoints.Num(); ++At)
			{
				Fit.FindOrAdd(Groups[At]).Move += Delta[At] * (Weights[At] / FMath::Max(Sums[Groups[At]], 1e-6f));
			}
			TMap<int32, float> Spread;
			TMap<int32, FMatrix44d> Inertia;
			TMap<int32, FVector3d> Torque;
			for (int32 At = 0; At < FinePoints.Num(); ++At)
			{
				const FVector3f Arm = FinePoints[At] - Centres[Groups[At]];
				const FVector3f Rest = Delta[At] - Fit[Groups[At]].Move;
				Fit[Groups[At]].Grow += Weights[At] * FVector3f::DotProduct(Arm, Rest);
				Spread.FindOrAdd(Groups[At]) += Weights[At] * Arm.SizeSquared();
				FMatrix44d& Mass = Inertia.FindOrAdd(Groups[At], FMatrix44d(FVector3d::ZeroVector, FVector3d::ZeroVector, FVector3d::ZeroVector, FVector3d::ZeroVector));
				for (int32 Row = 0; Row < 3; ++Row)
				{
					for (int32 Column = 0; Column < 3; ++Column)
					{
						Mass.M[Row][Column] += Weights[At] * ((Row == Column ? Arm.SizeSquared() : 0.0f) - Arm[Row] * Arm[Column]);
					}
				}
				Torque.FindOrAdd(Groups[At], FVector3d::ZeroVector) += FVector3d(FVector3f::CrossProduct(Arm, Rest) * Weights[At]);
			}
			for (TPair<int32, FFit>& One : Fit)
			{
				const float Size = FMath::Max(Spread[One.Key], 1e-6f);
				One.Value.Grow = FMath::Clamp(One.Value.Grow / Size, -0.3f, 0.3f);
				// a little weight on the diagonal: points on one line cannot say how they turn around it
				FMatrix44d Mass = Inertia[One.Key];
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					Mass.M[Axis][Axis] += 0.02 * Size;
				}
				Mass.M[3][3] = 1;
				// the matrix is symmetric, so rows and columns do not have to be told apart
				const FVector3d Turn = Mass.Inverse().TransformVector(Torque[One.Key]);
				One.Value.Turn = FVector3f(Turn.GetClampedToMaxSize(0.3));
			}
		}
	}
	for (int32 Lod = 0; Lod < Lods; ++Lod)
	{
		if (!Mesh->HasMeshDescription(Lod))
		{
			continue;
		}
		FMeshDescription Description = *Mesh->GetMeshDescription(Lod);
		const TArray<int32> Nearest = NearestFine(Description, FinePoints);
		TArray<float> Keep;
		Keep.Init(1, Description.Vertices().GetArraySize());
		for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
		{
			Keep[Vertex.GetValue()] = Groups[Nearest[Vertex.GetValue()]] < 0 ? 1.0f : 0.0f;
		}
		for (const TPair<FName, TMap<int32, FFit>>& Fit : Fits)
		{
			TArray<FVector3f> Out = Offsets(Description, Fit.Key);
			for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
			{
				const int32 Group = Groups[Nearest[Vertex.GetValue()]];
				if (Group >= 0)
				{
					const FFit& One = Fit.Value[Group];
					const FVector3f Arm = Description.GetVertexPositions()[Vertex] - Centres[Group];
					Out[Vertex.GetValue()] = One.Move + Arm * One.Grow + FVector3f::CrossProduct(One.Turn, Arm);
				}
			}
			SetOffsets(Description, Fit.Key, Out, Keep);
		}
		Commit(Mesh, Lod, Description);
	}
	Finish(Mesh);
	return true;
}

bool UHoamatCharacterClothesBaker::ExportBody(UHoamatCharacterData* Data, const FString& File)
{
	const FWholeSkin Skin = ReadSkin(Data->Body, Data->Face);
	TStringBuilder<65536> Out;
	const FReferenceSkeleton& Skeleton = Data->Body->GetRefSkeleton();
	TArray<FTransform> Pose = Skeleton.GetRefBonePose();
	Out << TEXT("{\"bones\":[");
	for (int32 Bone = 0; Bone < Pose.Num(); ++Bone)
	{
		if (Bone)
		{
			Pose[Bone] = Pose[Bone] * Pose[Skeleton.GetParentIndex(Bone)];
		}
		const FVector P = Pose[Bone].GetTranslation();
		Out.Appendf(TEXT("%s[\"%s\",%d,%.4f,%.4f,%.4f]"), Bone ? TEXT(",") : TEXT(""), *Skeleton.GetBoneName(Bone).ToString(),
			Skeleton.GetParentIndex(Bone), P.X, P.Y, P.Z);
	}
	Out << TEXT("],\"verts\":[");
	for (int32 Index = 0; Index < Skin.Positions.Num(); ++Index)
	{
		const FVector3f& P = Skin.Positions[Index];
		Out.Appendf(TEXT("%s%.4f,%.4f,%.4f"), Index ? TEXT(",") : TEXT(""), P.X, P.Y, P.Z);
	}
	Out << TEXT("],\"head\":[");
	for (int32 Index = 0; Index < Skin.Points.Num(); ++Index)
	{
		Out.Appendf(TEXT("%s%d"), Index ? TEXT(",") : TEXT(""), int32(Skin.Points[Index].bHead));
	}
	Out << TEXT("],\"weights\":[");
	for (int32 Index = 0; Index < Skin.Weights.Num(); ++Index)
	{
		Out << (Index ? TEXT(",[") : TEXT("["));
		for (int32 At = 0; At < Skin.Weights[Index].Num(); ++At)
		{
			Out.Appendf(TEXT("%s%d,%.4f"), At ? TEXT(",") : TEXT(""), Skin.Weights[Index][At].Key, Skin.Weights[Index][At].Value);
		}
		Out << TEXT("]");
	}
	Out << TEXT("],\"tris\":[");
	for (int32 Index = 0; Index < Skin.Triangles.Num(); ++Index)
	{
		Out.Appendf(TEXT("%s%d"), Index ? TEXT(",") : TEXT(""), Skin.Triangles[Index]);
	}
	Out << TEXT("]}");
	return FFileHelper::SaveStringToFile(Out.ToView(), *File);
}

UHoamatClothesData* UHoamatCharacterClothesBaker::Import(UHoamatCharacterData* Data, const FString& File, const FString& Folder,
	TMap<FName, USkeletalMesh*>& Meshes)
{
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		UE_LOG(LogTemp, Error, TEXT("Cannot read the clothes %s"), *File);
		return nullptr;
	}
	USkeletalMesh* Body = Data->Body;
	USkeletalMesh* Face = Data->Face;
	const FWholeSkin Skin = ReadSkin(Body, Face);

	const TSharedPtr<FJsonObject> Hide = Root->GetObjectField(TEXT("hide"));
	for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("garments")))
	{
		const FJsonObject& Garment = *Value->AsObject();
		const FName Key(*Garment.GetStringField(TEXT("key")));
		const TArray<double> Points = Numbers(Garment, TEXT("verts"));
		const TArray<double> Corners = Numbers(Garment, TEXT("corners"));
		const TArray<double> Triangles = Numbers(Garment, TEXT("tris"));
		TArray<FString> Materials;
		Garment.TryGetStringArrayField(TEXT("materials"), Materials);

		// the same attributes as the body, without its surface
		FMeshDescription Mesh = *Body->GetMeshDescription(0);
		Mesh.Empty();
		FSkeletalMeshAttributes Attributes(Mesh);
		for (const FName Name : TArray<FName>(Attributes.GetMorphTargetNames()))
		{
			Attributes.UnregisterMorphTargetAttribute(Name);
		}
		Attributes.GetVertexInstanceUVs().SetNumChannels(2);
		TArray<FPolygonGroupID> Groups;
		TArray<FSkeletalMaterial> Slots;
		for (const FString& Material : Materials)
		{
			Groups.Add(Mesh.CreatePolygonGroup());
			Attributes.GetPolygonGroupMaterialSlotNames()[Groups.Last()] = *Material;
			Slots.Add(FSkeletalMaterial(nullptr, FName(*Material), FName(*Material)));
		}

		const TArray<TSharedPtr<FJsonValue>>& Anchors = Garment.GetArrayField(TEXT("anchors"));
		const int32 Count = Points.Num() / 3;
		FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		for (int32 Vertex = 0; Vertex < Count; ++Vertex)
		{
			const FVertexID Id = Mesh.CreateVertex();
			Mesh.GetVertexPositions()[Id] = FVector3f(Points[Vertex * 3], Points[Vertex * 3 + 1], Points[Vertex * 3 + 2]);
			const TArray<TSharedPtr<FJsonValue>>& List = Anchors[Vertex]->AsArray();
			TMap<int32, float> Bones;
			for (int32 At = 0; At + 1 < List.Num(); At += 2)
			{
				const int32 Point = int32(List[At]->AsNumber());
				const float Share = List[At + 1]->AsNumber();
				for (const TPair<int32, float>& Bone : Skin.Weights[Point])
				{
					Bones.FindOrAdd(Bone.Key) += Bone.Value * Share;
				}
			}
			TArray<UE::AnimationCore::FBoneWeight> Influences;
			for (const TPair<int32, float>& Bone : Bones)
			{
				Influences.Emplace(FBoneIndexType(Bone.Key), Bone.Value);
			}
			Weights.Set(Id, Influences);
		}

		// vertex, normal, uv of the fabric in cm, uv of the garment, colour
		constexpr int32 Stride = 12;
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> Uvs = Attributes.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colours = Attributes.GetVertexInstanceColors();
		TArray<FVertexInstanceID> Instances;
		for (int32 At = 0; At + Stride <= Corners.Num(); At += Stride)
		{
			const double* C = &Corners[At];
			const FVertexInstanceID Id = Mesh.CreateVertexInstance(FVertexID(int32(C[0])));
			Normals[Id] = FVector3f(C[1], C[2], C[3]);
			Uvs.Set(Id, 0, FVector2f(C[4], C[5]));
			Uvs.Set(Id, 1, FVector2f(C[6], C[7]));
			Colours[Id] = FVector4f(C[8], C[9], C[10], C[11]);
			Instances.Add(Id);
		}
		for (int32 At = 0; At + 4 <= Triangles.Num(); At += 4)
		{
			const TArray<FVertexInstanceID> Three = { Instances[int32(Triangles[At])], Instances[int32(Triangles[At + 1])], Instances[int32(Triangles[At + 2])] };
			Mesh.CreateTriangle(Groups[int32(Triangles[At + 3])], Three);
		}

		// what is worn over this one
		for (const auto& Over : Hide->Values)
		{
			const TSharedPtr<FJsonObject> Under = Over.Value->AsObject();
			const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
			if (Under->TryGetArrayField(Key.ToString(), List))
			{
				AddDeltas(Mesh, FName(FString(TEXT("hide_")) + FString(*Over.Key)), ReadDeltas(*List));
			}
		}

		const FString Name = TEXT("SK_") + Key.ToString();
		UPackage* Package = CreatePackage(*(Folder / Name));
		Package->FullyLoad();
		// a copy of the body mesh, emptied: a mesh made from nothing loses its morph targets when saved
		USkeletalMesh* Clothing = DuplicateObject(Body, Package, *Name);
		Clothing->SetFlags(RF_Public | RF_Standalone);
		Clothing->RemoveUserDataOfClass(UDNAAssetUserData::StaticClass());
		Clothing->RemoveUserDataOfClass(UHoamatClothesData::StaticClass());
		Clothing->SetPostProcessAnimBlueprint(nullptr);
		Clothing->UnregisterAllMorphTarget();
		Clothing->SetNumSourceModels(1);
		while (Clothing->GetImportedModel()->LODModels.Num() > 1)
		{
			Clothing->GetImportedModel()->LODModels.RemoveAt(Clothing->GetImportedModel()->LODModels.Num() - 1);
		}
		FSkeletalMeshLODInfo& Info = *Clothing->GetLODInfo(0);
		Info.BuildSettings.bRecomputeNormals = false;
		Info.BuildSettings.bRecomputeTangents = true;
		Info.LODMaterialMap.Reset();
		Clothing->SetMaterials(Slots);
		Clothing->SetHasVertexColors(true);
		Clothing->SetVertexColorGuid(FGuid::NewGuid());
		Commit(Clothing, 0, Mesh);
		Clothing->SetImportedBounds(Body->GetImportedBounds());
		Clothing->CalculateInvRefMatrices();
		Clothing->PostEditChange();
		Clothing->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Clothing);
		Meshes.Add(Key, Clothing);
		UE_LOG(LogTemp, Display, TEXT("CHARACTER %s: %d vertices, %d triangles"), *Name, Count, Triangles.Num() / 4);
	}

	// draw in the skin under each garment, on body and head
	TMap<FName, FDeltas> OnBody;
	TMap<FName, FDeltas> OnFace;
	for (const auto& Over : Hide->Values)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!Over.Value->AsObject()->TryGetArrayField(TEXT("skin"), List))
		{
			continue;
		}
		const FName Name(FString(TEXT("hide_")) + FString(*Over.Key));
		for (const TPair<int32, FVector3f>& Delta : ReadDeltas(*List))
		{
			const FWholeSkin::FPoint& Point = Skin.Points[Delta.Key];
			(Point.bHead ? OnFace : OnBody).FindOrAdd(Name).Add(Point.Vertex.GetValue(), Delta.Value);
		}
	}
	AddToAllLods(Body, OnBody);
	AddToAllLods(Face, OnFace);

	Body->RemoveUserDataOfClass(UHoamatClothesData::StaticClass());
	UHoamatClothesData* Clothes = NewObject<UHoamatClothesData>(Body);
	Body->AddAssetUserData(Clothes);
	Body->MarkPackageDirty();
	return Clothes;
}
