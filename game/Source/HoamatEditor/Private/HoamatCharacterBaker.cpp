#include "HoamatCharacterBaker.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "BoneWeights.h"
#include "DNA.h"
#include "DNAAssetUserData.h"
#include "DNAReader.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "AssetCompilingManager.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HoamatCharacterData.h"
#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterBodyIdentity.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "MetaHumanCharacterIdentity.h"
#include "MetaHumanRigEvaluatedState.h"
#include "Misc/FileHelper.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "SkelMeshDNAUtils.h"
#include "SkeletalMeshAttributes.h"
#include "StaticMeshAttributes.h"

using UE::Geometry::FDynamicMesh3;
using UE::Geometry::FDynamicMeshAABBTree3;

struct UHoamatCharacterBaker::FShape
{
	TArray<FMeshDescription> FaceLods;
	TArray<FMeshDescription> BodyLods;
	TArray<FTransform> FaceBones;
	TArray<FTransform> BodyBones;
};

/** A captured slider end, only what differs from the base: per level of detail, by vertex and vertex instance id */
struct FEndShape
{
	struct FLod
	{
		TArray<FVector3f> Points;
		TArray<FVector3f> Normals;
	};
	TArray<FLod> Face;
	TArray<FLod> Body;
	TArray<FTransform> FaceBones;
	TArray<FTransform> BodyBones;
};

struct UHoamatCharacterBaker::FState
{
	TSharedPtr<FMetaHumanCharacterIdentity::FState> FaceState;
	TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> BodyState;
	FShape Base;
	TMap<FName, FEndShape> Variants;
	/** The points of the whole skin at every end, made once for all garments that follow. Empty when an end has changed. */
	TMap<FName, TArray<FVector3f>> SkinPoints;
	/** Set by LoadEnds: the skin of the base. The shapes of head and body are not there then, only SkinPoints and joints. */
	TOptional<FMeshDescription> LoadedSkin;
	/** Further levels of detail get the joints only, their vertices are too far away to matter */
	int32 FaceMorphLods = 3;
	int32 BodyMorphLods = 3;
	/** Sliders whose ends are split into halves */
	TSet<FName> Sided;

	/** The morph targets of one end: the name itself, or one per half with the side it lies on */
	TArray<TPair<FName, int32>> Halves(FName End) const
	{
		FString Slider = End.ToString();
		if (!Slider.RemoveFromEnd(TEXT("_low")))
		{
			Slider.RemoveFromEnd(TEXT("_high"));
		}
		if (!Sided.Contains(FName(*Slider)))
		{
			return { { End, 0 } };
		}
		return { { FName(*(End.ToString() + TEXT("_l"))), 1 }, { FName(*(End.ToString() + TEXT("_r"))), -1 } };
	}
};

namespace
{
	UMetaHumanCharacterEditorSubsystem* Sculptor()
	{
		return GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>();
	}

	void ReadLods(const USkeletalMesh* Mesh, TArray<FMeshDescription>& Lods)
	{
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		Lods.SetNum(Model->LODModels.Num());
		for (int32 Lod = 0; Lod < Lods.Num(); ++Lod)
		{
			Model->LODModels[Lod].GetMeshDescription(Mesh, Lod, Lods[Lod]);
		}
	}

	TArray<FTransform> ComponentPose(const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Local)
	{
		TArray<FTransform> Out = Local;
		for (int32 Bone = 1; Bone < Out.Num(); ++Bone)
		{
			Out[Bone] = Local[Bone] * Out[Skeleton.GetParentIndex(Bone)];
		}
		return Out;
	}

	/** Positions of a mesh description, indexed by vertex id */
	TArray<FVector3f> Positions(const FMeshDescription& Mesh)
	{
		TArray<FVector3f> Out;
		Out.SetNumZeroed(Mesh.Vertices().GetArraySize());
		const TVertexAttributesConstRef<FVector3f> Points = Mesh.GetVertexPositions();
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			Out[Vertex.GetValue()] = Points[Vertex];
		}
		return Out;
	}

	FVector3f VertexNormal(const FMeshDescription& Mesh, FVertexID Vertex)
	{
		const TVertexInstanceAttributesConstRef<FVector3f> Normals =
			Mesh.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		FVector3f Sum = FVector3f::ZeroVector;
		for (const FVertexInstanceID Instance : Mesh.GetVertexVertexInstanceIDs(Vertex))
		{
			Sum += Normals[Instance];
		}
		return Sum.GetSafeNormal();
	}

	/** Normals of a mesh description, indexed by vertex instance id */
	TArray<FVector3f> InstanceNormals(const FMeshDescription& Mesh)
	{
		TArray<FVector3f> Out;
		Out.SetNumZeroed(Mesh.VertexInstances().GetArraySize());
		const TVertexInstanceAttributesConstRef<FVector3f> Normals =
			Mesh.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		for (const FVertexInstanceID Instance : Mesh.VertexInstances().GetElementIDs())
		{
			Out[Instance.GetValue()] = Normals[Instance];
		}
		return Out;
	}

	FEndShape::FLod LodOf(const FMeshDescription& Mesh)
	{
		return { Positions(Mesh), InstanceNormals(Mesh) };
	}

	/** The mesh with the points and normals of a captured shape */
	FMeshDescription Shaped(const FMeshDescription& Base, const FEndShape::FLod& Lod)
	{
		FMeshDescription Out = Base;
		TVertexAttributesRef<FVector3f> Points = Out.GetVertexPositions();
		for (const FVertexID Vertex : Out.Vertices().GetElementIDs())
		{
			Points[Vertex] = Lod.Points[Vertex.GetValue()];
		}
		TVertexInstanceAttributesRef<FVector3f> Normals =
			Out.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		for (const FVertexInstanceID Instance : Out.VertexInstances().GetElementIDs())
		{
			Normals[Instance] = Lod.Normals[Instance.GetValue()];
		}
		return Out;
	}

	/** Share of the left (Side 1) or right (-1) half at a place x cm left of the middle. The two add up to one. */
	float HalfWeight(float X, int32 Side)
	{
		return Side ? FMath::SmoothStep(0.0f, 1.0f, (X * Side + 1.5f) / 3.0f) : 1.0f;
	}

	/**
	 * Morph targets are applied before skinning, and the joints of a slider end also move the skin.
	 * The stored delta is what is left after the joints have done their part. What is too small to see
	 * is left out, and a mesh that the slider does not touch gets no morph target at all.
	 */
	bool AddMorph(FMeshDescription& Mesh, FName Name, const FEndShape::FLod& Target, const TArray<FMatrix44d>& Bones, int32 Side = 0)
	{
		constexpr float LeastMove = 0.012f;
		constexpr float LeastTurn = 0.04f;
		FSkeletalMeshAttributes Attributes(Mesh);
		const FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		const TVertexAttributesConstRef<FVector3f> Base = Mesh.GetVertexPositions();
		const TVertexInstanceAttributesConstRef<FVector3f> BaseNormals =
			Mesh.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);

		TArray<FVector3f> Moves;
		Moves.SetNumZeroed(Mesh.Vertices().GetArraySize());
		bool bAny = false;
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			FMatrix44d Blend(ForceInitToZero);
			double Total = 0;
			for (const UE::AnimationCore::FBoneWeight Influence : Weights.Get(Vertex))
			{
				const double Weight = Influence.GetWeight();
				const FMatrix44d& Bone = Bones[Influence.GetBoneIndex()];
				for (int32 Row = 0; Row < 4; ++Row)
				{
					for (int32 Column = 0; Column < 4; ++Column)
					{
						Blend.M[Row][Column] += Bone.M[Row][Column] * Weight;
					}
				}
				Total += Weight;
			}
			FVector3d Point(Target.Points[Vertex.GetValue()]);
			if (Total > 0.5)
			{
				for (int32 Row = 0; Row < 4; ++Row)
				{
					for (int32 Column = 0; Column < 4; ++Column)
					{
						Blend.M[Row][Column] /= Total;
					}
				}
				Point = Blend.Inverse().TransformPosition(Point);
			}
			const FVector3f Move = (FVector3f(Point) - Base[Vertex]) * HalfWeight(Base[Vertex].X, Side);
			if (Move.SizeSquared() > LeastMove * LeastMove)
			{
				Moves[Vertex.GetValue()] = Move;
				bAny = true;
			}
		}
		if (!bAny)
		{
			return false;
		}
		Attributes.RegisterMorphTargetAttribute(Name, true);
		TVertexAttributesRef<FVector3f> Deltas = Attributes.GetVertexMorphPositionDelta(Name);
		TVertexInstanceAttributesRef<FVector3f> NormalDeltas = Attributes.GetVertexInstanceMorphNormalDelta(Name);
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			Deltas[Vertex] = Moves[Vertex.GetValue()];
		}
		for (const FVertexInstanceID Instance : Mesh.VertexInstances().GetElementIDs())
		{
			const FVector3f Turn = (Target.Normals[Instance.GetValue()] - BaseNormals[Instance])
				* HalfWeight(Base[Mesh.GetVertexInstanceVertex(Instance)].X, Side);
			NormalDeltas[Instance] = Turn.SizeSquared() > LeastTurn * LeastTurn ? Turn : FVector3f::ZeroVector;
		}
		return true;
	}

	/**
	 * Rebuilding a mesh can put its vertices in another order. A point of the surface is then found again
	 * by its material and its place in the texture. The result has the ids of Base and the shape of Other.
	 */
	bool Reorder(const FMeshDescription& Base, const FMeshDescription& Other, FMeshDescription& Out, int32& Unsure)
	{
		using FKey = TTuple<FName, int32, int32>;
		const auto Keys = [](const FMeshDescription& Mesh)
		{
			FMeshDescription& Mutable = const_cast<FMeshDescription&>(Mesh);
			const TPolygonGroupAttributesConstRef<FName> Slots = FSkeletalMeshAttributes(Mutable).GetPolygonGroupMaterialSlotNames();
			const TVertexInstanceAttributesConstRef<FVector2f> Uvs = Mesh.VertexInstanceAttributes().GetAttributesRef<FVector2f>(MeshAttribute::VertexInstance::TextureCoordinate);
			TMap<FVertexInstanceID, FKey> Result;
			for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
			{
				const FName Slot = Slots[Mesh.GetTrianglePolygonGroup(Triangle)];
				for (const FVertexInstanceID Instance : Mesh.GetTriangleVertexInstances(Triangle))
				{
					const FVector2f Uv = Uvs.Get(Instance, 0);
					Result.Add(Instance, FKey(Slot, FMath::RoundToInt32(Uv.X * 100000), FMath::RoundToInt32(Uv.Y * 100000)));
				}
			}
			return Result;
		};
		const TMap<FVertexInstanceID, FKey> BaseKeys = Keys(Base);
		const TMap<FVertexInstanceID, FKey> OtherKeys = Keys(Other);
		TMultiMap<FKey, FVertexInstanceID> Found;
		// the shapes can lie apart as a whole, so positions are compared around the middle of each material
		TMap<FName, TPair<FVector3f, int32>> BaseMiddle;
		TMap<FName, TPair<FVector3f, int32>> OtherMiddle;
		const auto Position = [](const FMeshDescription& Mesh, FVertexInstanceID Instance)
		{
			return Mesh.GetVertexPositions()[Mesh.GetVertexInstanceVertex(Instance)];
		};
		for (const auto& Entry : OtherKeys)
		{
			Found.Add(Entry.Value, Entry.Key);
			TPair<FVector3f, int32>& Middle = OtherMiddle.FindOrAdd(Entry.Value.Get<0>(), { FVector3f::ZeroVector, 0 });
			Middle.Key += Position(Other, Entry.Key);
			++Middle.Value;
		}
		for (const auto& Entry : BaseKeys)
		{
			TPair<FVector3f, int32>& Middle = BaseMiddle.FindOrAdd(Entry.Value.Get<0>(), { FVector3f::ZeroVector, 0 });
			Middle.Key += Position(Base, Entry.Key);
			++Middle.Value;
		}

		Out = Base;
		TVertexAttributesRef<FVector3f> Points = Out.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Out.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		const TVertexInstanceAttributesConstRef<FVector3f> OtherNormals = Other.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		TArray<FVertexInstanceID> Candidates;
		Unsure = 0;
		for (const auto& Entry : BaseKeys)
		{
			Candidates.Reset();
			Found.MultiFind(Entry.Value, Candidates);
			if (!Candidates.Num())
			{
				return false;
			}
			const TPair<FVector3f, int32>& A = BaseMiddle[Entry.Value.Get<0>()];
			const TPair<FVector3f, int32>& B = OtherMiddle[Entry.Value.Get<0>()];
			const FVector3f Wanted = Position(Base, Entry.Key) - A.Key / A.Value + B.Key / B.Value;
			FVertexInstanceID Best = Candidates[0];
			for (const FVertexInstanceID Candidate : Candidates)
			{
				if (FVector3f::DistSquared(Position(Other, Candidate), Wanted) < FVector3f::DistSquared(Position(Other, Best), Wanted))
				{
					Best = Candidate;
				}
			}
			Unsure += Candidates.Num() > 1 && FVector3f::Distance(Position(Other, Best), Position(Other, Candidates[0])) > 0.01f;
			Points[Base.GetVertexInstanceVertex(Entry.Key)] = Position(Other, Best);
			Normals[Entry.Key] = OtherNormals[Best];
		}
		return true;
	}

	/**
	 * The surface clothes are made on. The head mesh reaches down over the upper chest and the
	 * shoulders, so the body alone ends in a low neckline. The body keeps its vertex numbers,
	 * the skin of the head follows them, welded where the two meet, on the body's bones.
	 * Which points are welded is decided on the base shape, so every variant numbers them alike.
	 */
	FMeshDescription Torso(const FMeshDescription& Body, const FReferenceSkeleton& BodySkeleton,
		const FMeshDescription& Face, const FReferenceSkeleton& FaceSkeleton,
		const FMeshDescription& BaseBody, const FMeshDescription& BaseFace)
	{
		FMeshDescription Out = Body;
		FMeshDescription& Source = const_cast<FMeshDescription&>(Face);
		FSkeletalMeshAttributes From(Source);
		FSkeletalMeshAttributes To(Out);
		const FSkinWeightsVertexAttributesRef FromWeights = From.GetVertexSkinWeights();
		FSkinWeightsVertexAttributesRef ToWeights = To.GetVertexSkinWeights();
		const TArray<FVector3f> Seam = Positions(BaseBody);
		// only the points nearby are compared, in cells that are larger than the distance that counts
		const auto Cell = [](const FVector3f& P)
		{
			return FIntVector(FMath::FloorToInt32(P.X * 2), FMath::FloorToInt32(P.Y * 2), FMath::FloorToInt32(P.Z * 2));
		};
		TMap<FIntVector, TArray<int32>> Cells;
		for (int32 Other = 0; Other < Seam.Num(); ++Other)
		{
			Cells.FindOrAdd(Cell(Seam[Other])).Add(Other);
		}

		TMap<FVertexID, FVertexID> Added;
		const auto Vertex = [&](FVertexID Old)
		{
			if (const FVertexID* Found = Added.Find(Old))
			{
				return *Found;
			}
			const FVector3f P = BaseFace.GetVertexPositions()[Old];
			int32 Welded = INDEX_NONE;
			const FIntVector Low = Cell(P - FVector3f(0.02f));
			const FIntVector High = Cell(P + FVector3f(0.02f));
			for (int32 X = Low.X; X <= High.X; ++X)
			{
				for (int32 Y = Low.Y; Y <= High.Y; ++Y)
				{
					for (int32 Z = Low.Z; Z <= High.Z; ++Z)
					{
						if (const TArray<int32>* Near = Cells.Find(FIntVector(X, Y, Z)))
						{
							for (const int32 Other : *Near)
							{
								// the first of several, as every variant has to choose the same
								if (FVector3f::DistSquared(P, Seam[Other]) < 0.0004f && (Welded == INDEX_NONE || Other < Welded))
								{
									Welded = Other;
								}
							}
						}
					}
				}
			}
			const FVertexID New = Welded == INDEX_NONE ? Out.CreateVertex() : FVertexID(Welded);
			if (Welded == INDEX_NONE)
			{
				Out.GetVertexPositions()[New] = Face.GetVertexPositions()[Old];
				TMap<int32, float> Sum;
				for (const UE::AnimationCore::FBoneWeight Weight : FromWeights.Get(Old))
				{
					// joints only the face has count for their nearest parent on the body
					int32 Bone = Weight.GetBoneIndex();
					int32 Other = INDEX_NONE;
					for (; Bone >= 0 && Other == INDEX_NONE; Bone = FaceSkeleton.GetParentIndex(Bone))
					{
						Other = BodySkeleton.FindBoneIndex(FaceSkeleton.GetBoneName(Bone));
					}
					Sum.FindOrAdd(FMath::Max(Other, 0)) += Weight.GetWeight();
				}
				TArray<UE::AnimationCore::FBoneWeight> Weights;
				for (const TPair<int32, float>& Pair : Sum)
				{
					Weights.Emplace(FBoneIndexType(Pair.Key), Pair.Value);
				}
				ToWeights.Set(New, Weights);
			}
			Added.Add(Old, New);
			return New;
		};

		const FPolygonGroupID Group = *Out.PolygonGroups().GetElementIDs().begin();
		for (const FTriangleID Triangle : Face.Triangles().GetElementIDs())
		{
			const FName Slot = From.GetPolygonGroupMaterialSlotNames()[Face.GetTrianglePolygonGroup(Triangle)];
			if (!Slot.ToString().StartsWith(TEXT("head")))
			{
				continue;
			}
			TArray<FVertexInstanceID> Corners;
			for (const FVertexInstanceID Old : Face.GetTriangleVertexInstances(Triangle))
			{
				const FVertexInstanceID New = Out.CreateVertexInstance(Vertex(Face.GetVertexInstanceVertex(Old)));
				To.GetVertexInstanceNormals()[New] = From.GetVertexInstanceNormals()[Old];
				To.GetVertexInstanceUVs().Set(New, 0, From.GetVertexInstanceUVs().Get(Old, 0));
				Corners.Add(New);
			}
			if (Corners[0] != Corners[1] && Out.GetVertexInstanceVertex(Corners[0]) != Out.GetVertexInstanceVertex(Corners[1])
				&& Out.GetVertexInstanceVertex(Corners[1]) != Out.GetVertexInstanceVertex(Corners[2])
				&& Out.GetVertexInstanceVertex(Corners[2]) != Out.GetVertexInstanceVertex(Corners[0]))
			{
				Out.CreateTriangle(Group, Corners);
			}
		}
		return Out;
	}

	TArray<FMatrix44d> BoneMotion(const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Base, const TArray<FTransform>& Target)
	{
		const TArray<FTransform> From = ComponentPose(Skeleton, Base);
		const TArray<FTransform> To = ComponentPose(Skeleton, Target);
		TArray<FMatrix44d> Out;
		for (int32 Bone = 0; Bone < From.Num(); ++Bone)
		{
			Out.Add(From[Bone].ToMatrixWithScale().Inverse() * To[Bone].ToMatrixWithScale());
		}
		return Out;
	}

	FHoamatJoints Offsets(const TArray<FTransform>& Base, const TArray<FTransform>& Target)
	{
		FHoamatJoints Out;
		for (int32 Bone = 0; Bone < Base.Num(); ++Bone)
		{
			const FVector Move = Target[Bone].GetTranslation() - Base[Bone].GetTranslation();
			const FQuat Turn = (Base[Bone].GetRotation().Inverse() * Target[Bone].GetRotation()).GetNormalized();
			const FVector Vector = Turn.ToRotationVector();
			if (Move.Size() > 0.008 || Vector.Size() > 0.003)
			{
				Out.Bones.Add(uint16(Bone));
				Out.Moves.Add(FVector3f(Move));
				Out.Turns.Add(FVector3f(Vector));
			}
		}
		return Out;
	}

	/** Leaves each joint the share of its move that the half of the person has */
	void Halve(FHoamatJoints& Joints, const TArray<FTransform>& Rest, int32 Side)
	{
		for (int32 Index = 0; Side && Index < Joints.Bones.Num(); ++Index)
		{
			const float Weight = HalfWeight(Rest[Joints.Bones[Index]].GetTranslation().X, Side);
			Joints.Moves[Index] *= Weight;
			Joints.Turns[Index] *= Weight;
		}
	}

	/**
	 * The coarse mesh for picking: the named material slots of one level of detail, with what every
	 * morph target does to its points. Sources gives per morph the full shape and the half it covers.
	 */
	FHoamatPickMesh PickOf(const FMeshDescription& Mesh, const TArray<FString>& Slots,
		const TArray<TTuple<FName, const TArray<FVector3f>*, int32>>& Sources)
	{
		FHoamatPickMesh Out;
		FMeshDescription& Mutable = const_cast<FMeshDescription&>(Mesh);
		FSkeletalMeshAttributes Attributes(Mutable);
		const TPolygonGroupAttributesConstRef<FName> Names = Attributes.GetPolygonGroupMaterialSlotNames();
		const FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		TMap<FVertexID, int32> Added;
		TArray<FVertexID> Old;
		for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
		{
			const FString Slot = Names[Mesh.GetTrianglePolygonGroup(Triangle)].ToString();
			if (Slots.Num() && !Slots.ContainsByPredicate([&Slot](const FString& Start) { return Slot.StartsWith(Start); }))
			{
				continue;
			}
			for (const FVertexID Vertex : Mesh.GetTriangleVertices(Triangle))
			{
				const int32* Found = Added.Find(Vertex);
				if (!Found)
				{
					Found = &Added.Add(Vertex, Old.Add(Vertex));
				}
				Out.Triangles.Add(uint16(*Found));
			}
		}
		check(Old.Num() < MAX_uint16);
		for (const FVertexID Vertex : Old)
		{
			Out.Points.Add(Mesh.GetVertexPositions()[Vertex]);
			TArray<UE::AnimationCore::FBoneWeight> Influences;
			for (const UE::AnimationCore::FBoneWeight Weight : Weights.Get(Vertex))
			{
				Influences.Add(Weight);
			}
			Influences.Sort([](const auto& A, const auto& B) { return A.GetWeight() > B.GetWeight(); });
			float Total = 0;
			for (int32 Index = 0; Index < FMath::Min(Influences.Num(), 4); ++Index)
			{
				Total += Influences[Index].GetWeight();
			}
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const bool bUsed = Index < Influences.Num() && Total > 0;
				Out.Bones.Add(bUsed ? uint16(Influences[Index].GetBoneIndex()) : 0);
				Out.Weights.Add(bUsed ? uint8(FMath::RoundToInt32(Influences[Index].GetWeight() / Total * 255)) : 0);
			}
		}
		for (const TTuple<FName, const TArray<FVector3f>*, int32>& Source : Sources)
		{
			const FName Name = Source.Get<0>();
			if (!Attributes.GetMorphTargetNames().Contains(Name))
			{
				continue;
			}
			const TVertexAttributesRef<FVector3f> Deltas = Attributes.GetVertexMorphPositionDelta(Name);
			FHoamatPickMorph Morph;
			Morph.Morph = Name;
			for (int32 Index = 0; Index < Old.Num(); ++Index)
			{
				const FVector3f Base = Mesh.GetVertexPositions()[Old[Index]];
				const FVector3f Full = ((*Source.Get<1>())[Old[Index].GetValue()] - Base) * HalfWeight(Base.X, Source.Get<2>());
				const FVector3f Move = Deltas[Old[Index]];
				if (Full.SizeSquared() > 0.0004f || Move.SizeSquared() > 0.0004f)
				{
					Morph.Points.Add(uint16(Index));
					Morph.Moves.Add(Move);
					Morph.Full.Add(Full);
				}
			}
			if (Morph.Points.Num())
			{
				Out.Morphs.Add(MoveTemp(Morph));
			}
		}
		return Out;
	}

	UPackage* NewAsset(const FString& Folder, const FString& Name)
	{
		UPackage* Package = CreatePackage(*(Folder / Name));
		Package->FullyLoad();
		return Package;
	}

	/** Copies a mesh of the sculptor into its own asset, together with its DNA */
	USkeletalMesh* CopyMesh(const USkeletalMesh* Source, const FString& Folder, const FString& Name)
	{
		USkeletalMesh* Mesh = DuplicateObject(Source, NewAsset(Folder, Name), *Name);
		Mesh->SetFlags(RF_Public | RF_Standalone);
		Mesh->ClearFlags(RF_Transient);
		if (UDNAAssetUserData* UserData = Mesh->GetAssetUserData<UDNAAssetUserData>())
		{
			if (UserData->DNAAsset && !UserData->DNAAsset->IsInOuter(Mesh))
			{
				UserData->DNAAsset = DuplicateObject(UserData->DNAAsset.Get(), Mesh);
			}
			if (UserData->DNAAsset)
			{
				UserData->DNAAsset->ClearFlags(RF_Transient);
			}
		}
		Mesh->SetPostProcessAnimBlueprint(nullptr);
		FAssetRegistryModule::AssetCreated(Mesh);
		Mesh->MarkPackageDirty();
		return Mesh;
	}

	void Commit(USkeletalMesh* Mesh, int32 Lod, const FMeshDescription& Description)
	{
		Mesh->CreateMeshDescription(Lod, FMeshDescription(Description));
		Mesh->CommitMeshDescription(Lod);
		// with all morph targets it is large; it is read back from the packed data when needed again
		Mesh->ClearMeshDescription(Lod);
	}

	FDynamicMesh3 Surface(const FMeshDescription& Mesh)
	{
		FDynamicMesh3 Out;
		for (int32 Vertex = 0; Vertex < Mesh.Vertices().GetArraySize(); ++Vertex)
		{
			Out.AppendVertex(FVector3d(Mesh.Vertices().IsValid(Vertex) ? Mesh.GetVertexPositions()[FVertexID(Vertex)] : FVector3f(1e6f)));
		}
		for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexID> Corners = Mesh.GetTriangleVertices(Triangle);
			Out.AppendTriangle(Corners[0].GetValue(), Corners[1].GetValue(), Corners[2].GetValue());
		}
		return Out;
	}

	struct FAnchor
	{
		UE::Geometry::FIndex3i Corners;
		FVector3d Weights;
		/** position relative to the surface point, in the frame of the triangle */
		FVector3d Local;
	};

	FQuat TriangleFrame(const TArray<FVector3f>& Points, const UE::Geometry::FIndex3i& Corners)
	{
		const FVector A(Points[Corners.A]);
		const FVector Edge = (FVector(Points[Corners.B]) - A).GetSafeNormal();
		const FVector Normal = FVector::CrossProduct(Edge, FVector(Points[Corners.C]) - A).GetSafeNormal();
		return FRotationMatrix::MakeFromXZ(Edge, Normal).ToQuat();
	}

	FVector3d OnTriangle(const TArray<FVector3f>& Points, const UE::Geometry::FIndex3i& Corners, const FVector3d& Weights)
	{
		return FVector3d(Points[Corners.A]) * Weights.X + FVector3d(Points[Corners.B]) * Weights.Y + FVector3d(Points[Corners.C]) * Weights.Z;
	}

	/**
	 * Ties any garment to the body: each of its points to the nearest body triangle.
	 * This is what a new piece of clothing needs to follow the sliders, however it was modelled.
	 */
	TArray<FAnchor> Wrap(const TArray<FVector3f>& Garment, const FMeshDescription& BodyMesh)
	{
		const FDynamicMesh3 Skin = Surface(BodyMesh);
		const FDynamicMeshAABBTree3 Tree(&Skin);
		const TArray<FVector3f> Points = Positions(BodyMesh);
		TArray<FAnchor> Out;
		for (const FVector3f& Point : Garment)
		{
			double Distance = 0;
			const int32 Triangle = Tree.FindNearestTriangle(FVector3d(Point), Distance);
			const UE::Geometry::FIndex3i Corners = Skin.GetTriangle(Triangle);
			const FVector Near = FMath::ClosestPointOnTriangleToPoint(FVector(Point), FVector(Points[Corners.A]), FVector(Points[Corners.B]), FVector(Points[Corners.C]));
			const FVector Weights = FMath::ComputeBaryCentric2D(Near, FVector(Points[Corners.A]), FVector(Points[Corners.B]), FVector(Points[Corners.C]));
			const FVector Local = TriangleFrame(Points, Corners).UnrotateVector(FVector(Point) - Near);
			Out.Add({ Corners, FVector3d(Weights), FVector3d(Local) });
		}
		return Out;
	}

	TArray<FVector3f> Unwrap(const TArray<FAnchor>& Anchors, const TArray<FVector3f>& Points)
	{
		TArray<FVector3f> Out;
		for (const FAnchor& Anchor : Anchors)
		{
			Out.Add(FVector3f(OnTriangle(Points, Anchor.Corners, Anchor.Weights) + FVector3d(TriangleFrame(Points, Anchor.Corners).RotateVector(FVector(Anchor.Local)))));
		}
		return Out;
	}

	/** Smooth normals from the triangles, written to all corners */
	void ComputeNormals(FMeshDescription& Mesh)
	{
		TArray<FVector3f> Sum;
		Sum.SetNumZeroed(Mesh.Vertices().GetArraySize());
		const TVertexAttributesConstRef<FVector3f> Points = Mesh.GetVertexPositions();
		for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexID> C = Mesh.GetTriangleVertices(Triangle);
			const FVector3f Normal = FVector3f::CrossProduct(Points[C[2]] - Points[C[0]], Points[C[1]] - Points[C[0]]);
			for (const FVertexID Vertex : C)
			{
				Sum[Vertex.GetValue()] += Normal;
			}
		}
		TVertexInstanceAttributesRef<FVector3f> Normals =
			Mesh.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		for (const FVertexInstanceID Instance : Mesh.VertexInstances().GetElementIDs())
		{
			Normals[Instance] = Sum[Mesh.GetVertexInstanceVertex(Instance).GetValue()].GetSafeNormal();
		}
	}

	TArray<TArray<int32>> Neighbours(const FMeshDescription& Mesh)
	{
		TArray<TArray<int32>> Out;
		Out.SetNum(Mesh.Vertices().GetArraySize());
		for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexID> C = Mesh.GetTriangleVertices(Triangle);
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				Out[C[Corner].GetValue()].AddUnique(C[(Corner + 1) % 3].GetValue());
				Out[C[Corner].GetValue()].AddUnique(C[(Corner + 2) % 3].GetValue());
			}
		}
		return Out;
	}

	/** Nearest point of a skin surface, with the direction the skin faces there */
	class FSkin
	{
	public:
		explicit FSkin(const FMeshDescription& Mesh)
			: Triangles(Surface(Mesh)), Tree(&Triangles), Points(Positions(Mesh))
		{
			Normals.SetNumZeroed(Points.Num());
			for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
			{
				Normals[Vertex.GetValue()] = VertexNormal(Mesh, Vertex);
			}
		}

		/** Height of a point over the skin, negative inside the body */
		float Height(const FVector3f& Point, FVector3f& Near, FVector3f& Normal, int32* Closest = nullptr) const
		{
			double Distance = 0;
			const UE::Geometry::FIndex3i C = Triangles.GetTriangle(Tree.FindNearestTriangle(FVector3d(Point), Distance));
			const FVector P = FMath::ClosestPointOnTriangleToPoint(FVector(Point), FVector(Points[C.A]), FVector(Points[C.B]), FVector(Points[C.C]));
			const FVector W = FMath::ComputeBaryCentric2D(P, FVector(Points[C.A]), FVector(Points[C.B]), FVector(Points[C.C]));
			Near = FVector3f(P);
			Normal = (Normals[C.A] * float(W.X) + Normals[C.B] * float(W.Y) + Normals[C.C] * float(W.Z)).GetSafeNormal();
			if (Closest)
			{
				*Closest = W.X > W.Y && W.X > W.Z ? C.A : W.Y > W.Z ? C.B : C.C;
			}
			return FVector3f::DotProduct(Point - Near, Normal);
		}

	private:
		FDynamicMesh3 Triangles;
		FDynamicMeshAABBTree3 Tree;
		TArray<FVector3f> Points;
		TArray<FVector3f> Normals;
	};

	/**
	 * Moves the points of a garment from the body it was made on to ours. Each point takes the
	 * weights of the nearest skin there and follows the joints of the same name.
	 */
	TArray<FVector3f> Retarget(const TArray<FVector3f>& Garment, const USkeletalMesh* MadeOn,
		const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Pose)
	{
		FMeshDescription& Source = *MadeOn->GetMeshDescription(0);
		const FReferenceSkeleton& From = MadeOn->GetRefSkeleton();
		const TArray<FTransform> FromPose = ComponentPose(From, From.GetRefBonePose());
		const TArray<FTransform> ToPose = ComponentPose(Skeleton, Pose);
		const FSkinWeightsVertexAttributesRef Weights = FSkeletalMeshAttributes(Source).GetVertexSkinWeights();
		const FSkin Skin(Source);

		TArray<FVector3f> Out;
		for (const FVector3f& Point : Garment)
		{
			FVector3f Near, Normal;
			int32 Closest = 0;
			Skin.Height(Point, Near, Normal, &Closest);
			FVector Sum = FVector::ZeroVector;
			double Total = 0;
			for (const UE::AnimationCore::FBoneWeight Influence : Weights.Get(FVertexID(Closest)))
			{
				for (int32 Bone = Influence.GetBoneIndex(); Bone >= 0; Bone = From.GetParentIndex(Bone))
				{
					const int32 Other = Skeleton.FindBoneIndex(From.GetBoneName(Bone));
					if (Other != INDEX_NONE)
					{
						Sum += ToPose[Other].TransformPosition(FromPose[Bone].InverseTransformPosition(FVector(Point))) * Influence.GetWeight();
						Total += Influence.GetWeight();
						break;
					}
				}
			}
			Out.Add(Total > 0 ? FVector3f(Sum / Total) : Point);
		}
		return Out;
	}

	/**
	 * Moves a garment out of the skin. Points are pushed together with those around them, also those of
	 * other layers, so that seams, collars and hems keep their shape.
	 */
	void Fit(TArray<FVector3f>& Points, const FSkin& Skin, float Gap)
	{
		constexpr float Reach = 2.5f;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			TArray<FVector3f> Push;
			TArray<float> Length;
			for (const FVector3f& Point : Points)
			{
				FVector3f Near, Normal;
				const float Height = Skin.Height(Point, Near, Normal);
				Push.Add(Normal * FMath::Max(Gap - Height, 0.0f));
				Length.Add(Push.Last().Size());
			}
			const TArray<FVector3f> Previous = Points;
			for (int32 Vertex = 0; Vertex < Points.Num(); ++Vertex)
			{
				FVector3f Best = Push[Vertex];
				float Most = Length[Vertex];
				for (int32 Other = 0; Other < Points.Num(); ++Other)
				{
					const float Distance = FVector3f::DistSquared(Previous[Vertex], Previous[Other]);
					if (Distance < Reach * Reach)
					{
						const float Share = Length[Other] * (1 - FMath::Sqrt(Distance) / Reach);
						if (Share > Most)
						{
							Most = Share;
							Best = Push[Other].GetSafeNormal() * Share;
						}
					}
				}
				Points[Vertex] += Best;
			}
		}
	}

	/**
	 * Lets a garment hang: hollows are bridged, as cloth does not follow a navel or a chest into them.
	 * Points only move away from the body and the hems stay where they are.
	 */
	void Drape(TArray<FVector3f>& Points, const FMeshDescription& Garment, const FSkin& Skin, int32 Passes)
	{
		const TArray<TArray<int32>> Near = Neighbours(Garment);
		TArray<bool> Hem;
		Hem.SetNumZeroed(Near.Num());
		for (const FEdgeID Edge : Garment.Edges().GetElementIDs())
		{
			if (Garment.GetNumEdgeConnectedTriangles(Edge) == 1)
			{
				Hem[Garment.GetEdgeVertex(Edge, 0).GetValue()] = true;
				Hem[Garment.GetEdgeVertex(Edge, 1).GetValue()] = true;
			}
		}
		TArray<FVector3f> Out;
		for (const FVector3f& Point : Points)
		{
			FVector3f OnSkin, Normal;
			Skin.Height(Point, OnSkin, Normal);
			Out.Add(Normal);
		}
		for (int32 Pass = 0; Pass < Passes; ++Pass)
		{
			const TArray<FVector3f> Previous = Points;
			for (int32 Vertex = 0; Vertex < Points.Num(); ++Vertex)
			{
				// a hem is only evened out along itself, so that it keeps its line
				FVector3f Sum = FVector3f::ZeroVector;
				int32 Count = 0;
				for (const int32 Other : Near[Vertex])
				{
					if (!Hem[Vertex] || Hem[Other])
					{
						Sum += Previous[Other];
						++Count;
					}
				}
				if (!Count)
				{
					continue;
				}
				const FVector3f Move = Sum / Count - Previous[Vertex];
				if (FVector3f::DotProduct(Move, Out[Vertex]) > 0)
				{
					Points[Vertex] += Move;
				}
			}
		}
	}

	/**
	 * One piece of a garment model as a mesh on our skeleton: the triangles of the material slots
	 * with Part in their name, moved onto our body.
	 */
	FMeshDescription Dress(const UStaticMesh* Model, const FString& Part, const USkeletalMesh* MadeOn,
		const FMeshDescription& Template, const FMeshDescription& Body, const FReferenceSkeleton& Skeleton,
		const TArray<FTransform>& Pose, float Gap, int32 Passes, FName Slot, int32& Material)
	{
		FMeshDescription& Source = *Model->GetMeshDescription(0);
		FStaticMeshAttributes From(Source);

		// the same attributes as the body, without its surface
		FMeshDescription Mesh = Template;
		Mesh.Empty();
		FSkeletalMeshAttributes To(Mesh);
		const int32 Channels = From.GetVertexInstanceUVs().GetNumChannels();
		To.GetVertexInstanceUVs().SetNumChannels(Channels);
		const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
		To.GetPolygonGroupMaterialSlotNames()[Group] = Slot;

		TMap<FIntVector, FVertexID> Added;
		TMap<FVertexInstanceID, FVertexInstanceID> Corners;
		TArray<FVector3f> Points;
		Material = INDEX_NONE;
		for (const FTriangleID Triangle : Source.Triangles().GetElementIDs())
		{
			const FName SourceSlot = From.GetPolygonGroupMaterialSlotNames()[Source.GetTrianglePolygonGroup(Triangle)];
			if (!SourceSlot.ToString().Contains(Part))
			{
				continue;
			}
			Material = Model->GetMaterialIndex(SourceSlot);
			TArray<FVertexInstanceID> Three;
			for (const FVertexInstanceID Old : Source.GetTriangleVertexInstances(Triangle))
			{
				FVertexInstanceID& New = Corners.FindOrAdd(Old, INDEX_NONE);
				if (New == INDEX_NONE)
				{
					const FVertexID OldVertex = Source.GetVertexInstanceVertex(Old);
					const FVector3f Place = From.GetVertexPositions()[OldVertex];
					FVertexID& Vertex = Added.FindOrAdd(FIntVector(FMath::RoundToInt32(Place.X * 25),
						FMath::RoundToInt32(Place.Y * 25), FMath::RoundToInt32(Place.Z * 25)), INDEX_NONE);
					if (Vertex == INDEX_NONE)
					{
						Vertex = Mesh.CreateVertex();
						Points.Add(Place);
					}
					New = Mesh.CreateVertexInstance(Vertex);
					for (int32 Channel = 0; Channel < Channels; ++Channel)
					{
						To.GetVertexInstanceUVs().Set(New, Channel, From.GetVertexInstanceUVs().Get(Old, Channel));
					}
				}
				Three.Add(New);
			}
			const FVertexID A = Mesh.GetVertexInstanceVertex(Three[0]);
			const FVertexID B = Mesh.GetVertexInstanceVertex(Three[1]);
			const FVertexID C = Mesh.GetVertexInstanceVertex(Three[2]);
			if (A != B && B != C && C != A)
			{
				Mesh.CreateTriangle(Group, Three);
			}
		}
		if (!Points.Num())
		{
			return Mesh;
		}

		Points = Retarget(Points, MadeOn, Skeleton, Pose);
		const FSkin Skin(Body);
		Fit(Points, Skin, Gap);
		Drape(Points, Mesh, Skin, Passes);

		const FSkinWeightsVertexAttributesRef BodyWeights = FSkeletalMeshAttributes(const_cast<FMeshDescription&>(Body)).GetVertexSkinWeights();
		FSkinWeightsVertexAttributesRef Weights = To.GetVertexSkinWeights();
		for (int32 Vertex = 0; Vertex < Points.Num(); ++Vertex)
		{
			Mesh.GetVertexPositions()[FVertexID(Vertex)] = Points[Vertex];
			FVector3f Near, Normal;
			int32 Closest = 0;
			Skin.Height(Points[Vertex], Near, Normal, &Closest);
			TArray<UE::AnimationCore::FBoneWeight> Copy;
			for (const UE::AnimationCore::FBoneWeight Weight : BodyWeights.Get(FVertexID(Closest)))
			{
				Copy.Add(Weight);
			}
			Weights.Set(FVertexID(Vertex), Copy);
		}
		ComputeNormals(Mesh);
		return Mesh;
	}

	/** Body vertices with the garment straight above them, without the outermost rings */
	TArray<bool> Under(const FMeshDescription& Body, const FMeshDescription& Garment, int32 Rings)
	{
		const FDynamicMesh3 Cloth = Surface(Garment);
		const FDynamicMeshAABBTree3 Tree(&Cloth);
		TArray<bool> Out;
		Out.SetNumZeroed(Body.Vertices().GetArraySize());
		UE::Geometry::IMeshSpatial::FQueryOptions Options;
		Options.MaxDistance = 8;
		for (const FVertexID Vertex : Body.Vertices().GetElementIDs())
		{
			const FVector3d Normal(VertexNormal(Body, Vertex));
			const FVector3d Point(Body.GetVertexPositions()[Vertex]);
			Out[Vertex.GetValue()] = Tree.FindNearestHitTriangle(FRay3d(Point - Normal * 0.3, Normal), Options) >= 0;
		}
		const TArray<TArray<int32>> Near = Neighbours(Body);
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			const TArray<bool> Previous = Out;
			for (int32 Vertex = 0; Vertex < Out.Num(); ++Vertex)
			{
				for (const int32 Other : Near[Vertex])
				{
					Out[Vertex] &= Previous[Other];
				}
			}
		}
		return Out;
	}

	/** Skin well inside a garment goes into its own section, which the game hides */
	int32 SplitCovered(FMeshDescription& Mesh, const TArray<bool>& Covered, FName Slot)
	{
		FSkeletalMeshAttributes Attributes(Mesh);
		TArray<FPolygonID> Inside;
		for (const FPolygonID Polygon : Mesh.Polygons().GetElementIDs())
		{
			bool bAll = true;
			for (const FVertexID Vertex : Mesh.GetPolygonPerimeterVertices(Polygon))
			{
				bAll &= Covered[Vertex.GetValue()];
			}
			if (bAll)
			{
				Inside.Add(Polygon);
			}
		}
		if (Inside.Num())
		{
			const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
			for (const FPolygonID Polygon : Inside)
			{
				Mesh.SetPolygonPolygonGroup(Polygon, Group);
			}
		}
		return Inside.Num();
	}
}

bool UHoamatCharacterBaker::Read(FShape& Shape)
{
	UMetaHumanCharacterEditorSubsystem* Subsystem = Sculptor();

	// the joints of the face follow its shape only after the DNA was rebuilt from the state
	USkeletalMesh* FaceEdit = const_cast<USkeletalMesh*>(&*Subsystem->GetFaceEditMesh(Character));
	const TSharedPtr<IDNAReader> Reader = USkelMeshDNAUtils::GetDNAReader(FaceEdit);
	if (!Reader)
	{
		Log.Add(TEXT("error: the face has no DNA"));
		return false;
	}
	const TSharedRef<IDNAReader> Dna = Subsystem->GetFaceState(Character)->StateToDna(Reader->Unwrap());
	if (!Subsystem->ApplyFaceDNA(Character, Dna))
	{
		Log.Add(TEXT("error: the face DNA of the shape could not be applied"));
		return false;
	}
	const USkeletalMesh* BodyEdit = &*Subsystem->GetBodyEditMesh(Character);
	ReadLods(FaceEdit, Shape.FaceLods);
	ReadLods(BodyEdit, Shape.BodyLods);
	Shape.FaceBones = FaceEdit->GetRefSkeleton().GetRefBonePose();
	Shape.BodyBones = BodyEdit->GetRefSkeleton().GetRefBonePose();
	return true;
}

bool UHoamatCharacterBaker::Start(UMetaHumanCharacter* InCharacter, const FString& Folder)
{
	Log.Reset();
	Character = InCharacter;
	OutFolder = Folder;
	State = MakeShared<FState>();
	State->FaceState = Sculptor()->CopyFaceState(Character);
	State->BodyState = Sculptor()->CopyBodyState(Character);
	if (!Read(State->Base))
	{
		return false;
	}
	Face = CopyMesh(&*Sculptor()->GetFaceEditMesh(Character), Folder, TEXT("SK_PersonFace"));
	Body = CopyMesh(&*Sculptor()->GetBodyEditMesh(Character), Folder, TEXT("SK_PersonBody"));

	// RigLogic places the corrective joints from the DNA, so that must be the DNA of this shape
	if (const TSharedPtr<IDNAReader> Reader = USkelMeshDNAUtils::GetDNAReader(Body))
	{
		const TSharedRef<IDNAReader> Dna = State->BodyState->StateToDna(Reader->Unwrap());
		USkelMeshDNAUtils::SetDNAReader(Body, Dna);
		if (UDNA* Asset = USkelMeshDNAUtils::GetMeshDNAAsset(Body))
		{
			Asset->RestoreLegacyUEMHCCompatibility();
		}
	}
	Log.Add(FString::Printf(TEXT("base: face %d LODs %d vertices %d bones, body %d LODs %d vertices %d bones"),
		State->Base.FaceLods.Num(), State->Base.FaceLods[0].Vertices().Num(), State->Base.FaceBones.Num(),
		State->Base.BodyLods.Num(), State->Base.BodyLods[0].Vertices().Num(), State->Base.BodyBones.Num()));
	return true;
}

void UHoamatCharacterBaker::Reset()
{
	Sculptor()->ApplyBodyState(Character, State->BodyState.ToSharedRef(), UMetaHumanCharacterEditorSubsystem::EBodyMeshUpdateMode::Full);
	Sculptor()->ApplyFaceState(Character, State->FaceState.ToSharedRef());
}

bool UHoamatCharacterBaker::Capture(FName Name)
{
	FShape Shape;
	if (!Read(Shape))
	{
		return false;
	}
	FEndShape Variant;
	Variant.FaceBones = Shape.FaceBones;
	Variant.BodyBones = Shape.BodyBones;
	int32 Told = 0;
	const auto Match = [&](const TArray<FMeshDescription>& Base, TArray<FMeshDescription>& Other, int32 Lods,
		TArray<FEndShape::FLod>& Kept, const TCHAR* Part)
	{
		for (int32 Lod = 0; Lod < FMath::Min(Base.Num(), Lods); ++Lod)
		{
			FMeshDescription Ordered;
			int32 Unsure = 0;
			if (!Reorder(Base[Lod], Other[Lod], Ordered, Unsure))
			{
				Log.Add(FString::Printf(TEXT("error: %s %s LOD%d does not have the surface of the base"), *Name.ToString(), Part, Lod));
				return false;
			}
			Told += Unsure;
			Kept.Add(LodOf(Ordered));
		}
		return true;
	};
	if (!Match(State->Base.FaceLods, Shape.FaceLods, State->FaceMorphLods, Variant.Face, TEXT("face"))
		|| !Match(State->Base.BodyLods, Shape.BodyLods, State->BodyMorphLods, Variant.Body, TEXT("body")))
	{
		return false;
	}
	const auto Largest = [](const FMeshDescription& A, const TArray<FVector3f>& To)
	{
		const TArray<FVector3f> From = Positions(A);
		float Out = 0;
		for (int32 Vertex = 0; Vertex < From.Num(); ++Vertex)
		{
			Out = FMath::Max(Out, FVector3f::Distance(From[Vertex], To[Vertex]));
		}
		return Out;
	};
	Log.Add(FString::Printf(TEXT("%s: face moves %.2f cm, body %.2f cm, %d points told apart by position"), *Name.ToString(),
		Largest(State->Base.FaceLods[0], Variant.Face[0].Points), Largest(State->Base.BodyLods[0], Variant.Body[0].Points), Told));
	State->SkinPoints.Reset();
	State->Variants.Add(Name, MoveTemp(Variant));
	return true;
}

bool UHoamatCharacterBaker::Grow(FName Name, const TArray<FName>& Bones, float Factor)
{
	if (!State || !Face || !Body)
	{
		return false;
	}
	const FShape& Base = State->Base;
	const FReferenceSkeleton& Skeleton = Body->GetRefSkeleton();
	const TArray<FTransform> Rest = ComponentPose(Skeleton, Base.BodyBones);

	FEndShape Shape;
	Shape.FaceBones = Base.FaceBones;
	Shape.BodyBones = Base.BodyBones;
	// the bone each one grows around, none for the rest of the body
	TArray<int32> Around;
	Around.Init(INDEX_NONE, Skeleton.GetNum());
	for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
	{
		const int32 Parent = Skeleton.GetParentIndex(Bone);
		if (Bones.Contains(Skeleton.GetBoneName(Bone)))
		{
			Around[Bone] = Bone;
		}
		else if (Parent != INDEX_NONE && Around[Parent] != INDEX_NONE)
		{
			Around[Bone] = Around[Parent];
			Shape.BodyBones[Bone].ScaleTranslation(Factor);
		}
	}
	for (int32 Lod = 0; Lod < FMath::Min(Base.FaceLods.Num(), State->FaceMorphLods); ++Lod)
	{
		Shape.Face.Add(LodOf(Base.FaceLods[Lod]));
	}
	for (int32 Lod = 0; Lod < FMath::Min(Base.BodyLods.Num(), State->BodyMorphLods); ++Lod)
	{
		Shape.Body.Add(LodOf(Base.BodyLods[Lod]));
		FMeshDescription& Mesh = const_cast<FMeshDescription&>(Base.BodyLods[Lod]);
		const FSkinWeightsVertexAttributesRef Weights = FSkeletalMeshAttributes(Mesh).GetVertexSkinWeights();
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			const FVector3f Point = Mesh.GetVertexPositions()[Vertex];
			FVector3f Move = FVector3f::ZeroVector;
			for (const UE::AnimationCore::FBoneWeight Weight : Weights.Get(Vertex))
			{
				const int32 Pivot = Around[Weight.GetBoneIndex()];
				if (Pivot != INDEX_NONE)
				{
					Move += (Point - FVector3f(Rest[Pivot].GetTranslation())) * (Factor - 1) * Weight.GetWeight();
				}
			}
			Shape.Body.Last().Points[Vertex.GetValue()] += Move;
		}
	}
	State->SkinPoints.Reset();
	State->Variants.Add(Name, MoveTemp(Shape));
	return true;
}

bool UHoamatCharacterBaker::Crease(FName Name, const TArray<FVector>& Line, float Depth, float Width)
{
	if (State)
	{
		State->SkinPoints.Reset();
	}
	FEndShape* Shape = State ? State->Variants.Find(Name) : nullptr;
	if (!Shape || Line.Num() < 2 || Width <= 0)
	{
		return false;
	}
	for (int32 Lod = 0; Lod < Shape->Face.Num(); ++Lod)
	{
		const FMeshDescription Before = Shaped(State->Base.FaceLods[Lod], Shape->Face[Lod]);
		FMeshDescription After = Before;
		FMeshDescription& Mesh = const_cast<FMeshDescription&>(Before);
		const TPolygonGroupAttributesConstRef<FName> Slots = FSkeletalMeshAttributes(Mesh).GetPolygonGroupMaterialSlotNames();
		TSet<FVertexID> Skin;
		for (const FTriangleID Triangle : Before.Triangles().GetElementIDs())
		{
			if (Slots[Before.GetTrianglePolygonGroup(Triangle)].ToString().StartsWith(TEXT("head")))
			{
				for (const FVertexID Vertex : Before.GetTriangleVertices(Triangle))
				{
					Skin.Add(Vertex);
				}
			}
		}
		TVertexAttributesRef<FVector3f> Points = After.GetVertexPositions();
		for (const FVertexID Vertex : Skin)
		{
			const FVector3f Point = Before.GetVertexPositions()[Vertex];
			const FVector3f Normal = VertexNormal(Before, Vertex);
			// only what looks to the front, so that nothing inside the mouth or behind the head moves
			if (Normal.Y < 0.25f)
			{
				continue;
			}
			const FVector2D At(FMath::Abs(Point.X), Point.Z);
			double Distance = MAX_dbl;
			for (int32 Index = 1; Index < Line.Num(); ++Index)
			{
				const FVector2D From(FMath::Abs(Line[Index - 1].X), Line[Index - 1].Z);
				const FVector2D To(FMath::Abs(Line[Index].X), Line[Index].Z);
				Distance = FMath::Min(Distance, FVector2D::Distance(At, FMath::ClosestPointOnSegment2D(At, From, To)));
			}
			if (Distance < Width * 2.5f)
			{
				Points[Vertex] = Point - Normal * (Depth * float(FMath::Exp(-FMath::Square(Distance / Width))));
			}
		}
		// the normals of the head are made by the face model, so only their change is taken over
		FMeshDescription Smooth = Before;
		ComputeNormals(Smooth);
		FMeshDescription Creased = After;
		ComputeNormals(Creased);
		const TArray<FVector3f> Old = InstanceNormals(Smooth);
		const TArray<FVector3f> New = InstanceNormals(Creased);
		for (const FVertexInstanceID Instance : Before.VertexInstances().GetElementIDs())
		{
			const int32 Index = Instance.GetValue();
			Shape->Face[Lod].Normals[Index] = (Shape->Face[Lod].Normals[Index] + New[Index] - Old[Index]).GetSafeNormal();
		}
		Shape->Face[Lod].Points = Positions(After);
	}
	return true;
}

void UHoamatCharacterBaker::Tidy(const FString& Stage)
{
	FAssetCompilingManager::Get().FinishAllCompilation();
	if (GEditor)
	{
		GEditor->ResetTransaction(FText::FromString(TEXT("bake")));
	}
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
	UE_LOG(LogTemp, Display, TEXT("CHARACTER memory after %s: %.1f GB private, peak %.1f GB"), *Stage,
		Memory.UsedVirtual / 1073741824.0, Memory.PeakUsedVirtual / 1073741824.0);
}

void UHoamatCharacterBaker::Split(const TArray<FName>& Sliders)
{
	if (State)
	{
		State->Sided = TSet<FName>(Sliders);
		State->SkinPoints.Reset();
	}
}

bool UHoamatCharacterBaker::Swell(FName Name, FName Bone, FVector Offset, float RadiusX, float RadiusZ, float Depth)
{
	FEndShape* Shape = State ? State->Variants.Find(Name) : nullptr;
	const int32 Index = Body ? Body->GetRefSkeleton().FindBoneIndex(Bone) : INDEX_NONE;
	if (!Shape || Index == INDEX_NONE || RadiusX <= 0 || RadiusZ <= 0)
	{
		return false;
	}
	State->SkinPoints.Reset();
	// the bone where it is at this end
	const FVector3f Center(ComponentPose(Body->GetRefSkeleton(), Shape->BodyBones)[Index].GetTranslation() + Offset);
	for (int32 Lod = 0; Lod < Shape->Body.Num(); ++Lod)
	{
		const FMeshDescription Before = Shaped(State->Base.BodyLods[Lod], Shape->Body[Lod]);
		FMeshDescription Smooth = Before;
		ComputeNormals(Smooth);
		FMeshDescription After = Before;
		TVertexAttributesRef<FVector3f> Points = After.GetVertexPositions();
		for (const FVertexID Vertex : Before.Vertices().GetElementIDs())
		{
			const FVector3f Point = Before.GetVertexPositions()[Vertex];
			const FVector3f Normal = VertexNormal(Smooth, Vertex);
			const float Front = FMath::SmoothStep(-0.1f, 0.6f, Normal.Y);
			const float Near = FMath::Exp(-FMath::Square((Point.X - Center.X) / RadiusX) - FMath::Square((Point.Z - Center.Z) / RadiusZ));
			Points[Vertex] = Point + FVector3f(Normal.X * 0.3f, 1, 0).GetSafeNormal() * (Depth * Near * Front);
		}
		FMeshDescription Pushed = After;
		ComputeNormals(Pushed);
		const TArray<FVector3f> Old = InstanceNormals(Smooth);
		const TArray<FVector3f> New = InstanceNormals(Pushed);
		for (const FVertexInstanceID Instance : Before.VertexInstances().GetElementIDs())
		{
			const int32 At = Instance.GetValue();
			Shape->Body[Lod].Normals[At] = (Shape->Body[Lod].Normals[At] + New[At] - Old[At]).GetSafeNormal();
		}
		Shape->Body[Lod].Points = Positions(After);
	}
	return true;
}

TArray<FName> UHoamatCharacterBaker::GetEnds() const
{
	TArray<FName> Out;
	if (State)
	{
		State->Variants.GenerateKeyArray(Out);
	}
	return Out;
}

bool UHoamatCharacterBaker::GetSkin(FName End, FMeshDescription& Out) const
{
	if (!State || !Face || !Body)
	{
		return false;
	}
	const FShape& Base = State->Base;
	const FEndShape* Variant = End.IsNone() ? nullptr : State->Variants.Find(End);
	if (!End.IsNone() && !Variant)
	{
		return false;
	}
	if (State->LoadedSkin)
	{
		Out = *State->LoadedSkin;
		if (Variant)
		{
			const TArray<FVector3f>& Points = State->SkinPoints[End];
			TVertexAttributesRef<FVector3f> Changed = Out.GetVertexPositions();
			for (const FVertexID Vertex : Out.Vertices().GetElementIDs())
			{
				Changed[Vertex] = Points[Vertex.GetValue()];
			}
		}
		return true;
	}
	Out = Torso(Variant ? Shaped(Base.BodyLods[0], Variant->Body[0]) : Base.BodyLods[0], Body->GetRefSkeleton(),
		Variant ? Shaped(Base.FaceLods[0], Variant->Face[0]) : Base.FaceLods[0], Face->GetRefSkeleton(),
		Base.BodyLods[0], Base.FaceLods[0]);
	return true;
}

namespace
{
	constexpr int32 EndsVersion = 2;

	/** The same for writing and reading: base skin, joints and two-sided sliders, then name, points and joints of every end */
	void SerializeEnds(FArchive& Ar, FMeshDescription& Skin, TArray<FTransform>& Bones, TMap<FName, TArray<FVector3f>>& Points,
		TMap<FName, FEndShape>& Ends, TSet<FName>& Sided)
	{
		// this engine reads what this engine wrote, a file of another one is refused by its number
		int32 Version = EndsVersion;
		FString Engine = FEngineVersion::Current().ToString();
		const FString Mine = Engine;
		Ar << Version << Engine;
		if (Version != EndsVersion || Engine != Mine)
		{
			Ar.SetError();
			return;
		}
		Ar << Skin << Bones << Sided;
		TArray<FName> Names;
		Ends.GenerateKeyArray(Names);
		int32 Count = Names.Num();
		Ar << Count;
		for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
		{
			FName Name = Ar.IsLoading() ? NAME_None : Names[Index];
			Ar << Name;
			Ar << Points.FindOrAdd(Name) << Ends.FindOrAdd(Name).BodyBones;
		}
	}
}

bool UHoamatCharacterBaker::SaveEnds(const FString& File)
{
	FMeshDescription Whole;
	if (!GetSkin(NAME_None, Whole))
	{
		Log.Add(TEXT("error: there are no ends to save, they come after Start and Capture"));
		return false;
	}
	for (const TPair<FName, FEndShape>& Variant : State->Variants)
	{
		if (!State->SkinPoints.Contains(Variant.Key))
		{
			FMeshDescription Target;
			GetSkin(Variant.Key, Target);
			State->SkinPoints.Add(Variant.Key, Positions(Target));
		}
	}
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, true);
	SerializeEnds(Writer, Whole, State->Base.BodyBones, State->SkinPoints, State->Variants, State->Sided);
	return !Writer.IsError() && FFileHelper::SaveArrayToFile(Bytes, *File);
}

bool UHoamatCharacterBaker::LoadEnds(UHoamatCharacterData* Data, const FString& File)
{
	Log.Reset();
	TArray<uint8> Bytes;
	if (!Data || !Data->Face || !Data->Body || !FFileHelper::LoadFileToArray(Bytes, *File))
	{
		Log.Add(FString::Printf(TEXT("error: no person or no file %s"), *File));
		return false;
	}
	Face = Data->Face;
	Body = Data->Body;
	State = MakeShared<FState>();
	FMemoryReader Reader(Bytes, true);
	Reader.SetCustomVersions(FCurrentCustomVersions::GetAll());
	State->LoadedSkin.Emplace();
	SerializeEnds(Reader, *State->LoadedSkin, State->Base.BodyBones, State->SkinPoints, State->Variants, State->Sided);
	bool bWhole = !Reader.IsError() && State->Base.BodyBones.Num() == Body->GetRefSkeleton().GetRawBoneNum();
	for (const TPair<FName, TArray<FVector3f>>& Points : State->SkinPoints)
	{
		bWhole &= Points.Value.Num() == State->LoadedSkin->Vertices().GetArraySize()
			&& State->Variants[Points.Key].BodyBones.Num() == State->Base.BodyBones.Num();
	}
	if (!bWhole)
	{
		State.Reset();
		Log.Add(FString::Printf(TEXT("error: %s does not belong to this person or engine, bake the person again"), *File));
	}
	return bWhole;
}

bool UHoamatCharacterBaker::Follow(USkeletalMesh* Mesh)
{
	FMeshDescription Whole;
	if (!Mesh || !GetSkin(NAME_None, Whole))
	{
		Log.Add(TEXT("error: follow needs a mesh, after Start"));
		return false;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const FReferenceSkeleton& BodySkeleton = Body->GetRefSkeleton();
	// joints the body has too move like the body's, the others stay where they are
	const auto PoseOf = [&](const TArray<FTransform>& BodyPose)
	{
		TArray<FTransform> Out = Skeleton.GetRefBonePose();
		for (int32 Bone = 0; Bone < Out.Num(); ++Bone)
		{
			const int32 Other = BodySkeleton.FindBoneIndex(Skeleton.GetBoneName(Bone));
			if (Other != INDEX_NONE)
			{
				Out[Bone] = BodyPose[Other];
			}
		}
		return Out;
	};
	const TArray<FTransform> Rest = PoseOf(State->Base.BodyBones);

	const int32 Lods = Mesh->GetImportedModel()->LODModels.Num();
	TArray<FMeshDescription> Descriptions;
	ReadLods(Mesh, Descriptions);
	TArray<TArray<FAnchor>> Anchors;
	TArray<FEndShape::FLod> Smooth;
	// the meshes as they come, without the morph targets added below: they are copied for every end
	const TArray<FMeshDescription> Plains = Descriptions;
	for (int32 Lod = 0; Lod < Lods; ++Lod)
	{
		Anchors.Add(Wrap(Positions(Descriptions[Lod]), Whole));
		FMeshDescription Plain = Descriptions[Lod];
		ComputeNormals(Plain);
		Smooth.Add(LodOf(Plain));
	}
	int32 Added = 0;
	for (const TPair<FName, FEndShape>& Variant : State->Variants)
	{
		if (!State->SkinPoints.Contains(Variant.Key))
		{
			FMeshDescription Target;
			GetSkin(Variant.Key, Target);
			State->SkinPoints.Add(Variant.Key, Positions(Target));
		}
		const TArray<FVector3f>& Skin = State->SkinPoints[Variant.Key];
		const TArray<FMatrix44d> Motion = BoneMotion(Skeleton, Rest, PoseOf(Variant.Value.BodyBones));
		for (int32 Lod = 0; Lod < Lods; ++Lod)
		{
			FMeshDescription Moved = Plains[Lod];
			const TArray<FVector3f> Points = Unwrap(Anchors[Lod], Skin);
			TVertexAttributesRef<FVector3f> Changed = Moved.GetVertexPositions();
			for (const FVertexID Vertex : Moved.Vertices().GetElementIDs())
			{
				Changed[Vertex] = Points[Vertex.GetValue()];
			}
			ComputeNormals(Moved);
			// the normals of the mesh may be made by hand, so only their change is taken over
			FEndShape::FLod Wanted = LodOf(Moved);
			const TArray<FVector3f> Own = InstanceNormals(Descriptions[Lod]);
			for (int32 Instance = 0; Instance < Own.Num(); ++Instance)
			{
				Wanted.Normals[Instance] = (Own[Instance] + Wanted.Normals[Instance] - Smooth[Lod].Normals[Instance]).GetSafeNormal();
			}
			for (const TPair<FName, int32>& Half : State->Halves(Variant.Key))
			{
				Added += AddMorph(Descriptions[Lod], Half.Key, Wanted, Motion, Half.Value);
			}
		}
	}
	for (int32 Lod = 0; Lod < Lods; ++Lod)
	{
		Mesh->GetLODInfo(Lod)->BuildSettings.bRecomputeNormals = false;
		Commit(Mesh, Lod, Descriptions[Lod]);
	}
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	Log.Add(FString::Printf(TEXT("%s follows: %d morph targets on %d LODs"), *Mesh->GetName(), Added, Lods));
	return true;
}

FString UHoamatCharacterBaker::DescribeFace(UMetaHumanCharacter* InCharacter)
{
	const TSharedRef<FMetaHumanCharacterIdentity::FState> Face = Sculptor()->CopyFaceState(InCharacter);
	const TArray<FVector3f> Gizmos = Sculptor()->GetFaceGizmos(InCharacter);
	FString Out;
	for (int32 Gizmo = 0; Gizmo < Gizmos.Num(); ++Gizmo)
	{
		FVector3f Position, Low, High, Turn, TurnLow, TurnHigh;
		float Scale = 0, ScaleLow = 0, ScaleHigh = 0;
		Face->GetGizmoPosition(Gizmo, Position);
		Face->GetGizmoPositionBounds(Gizmo, Low, High, 0, false);
		Face->GetGizmoRotation(Gizmo, Turn);
		Face->GetGizmoRotationBounds(Gizmo, TurnLow, TurnHigh, false);
		Face->GetGizmoScale(Gizmo, Scale);
		Face->GetGizmoScaleBounds(Gizmo, ScaleLow, ScaleHigh, false);
		Out += FString::Printf(TEXT("gizmo %d at %s | position %s (%s .. %s) | turn %s (%s .. %s) | scale %.2f (%.2f .. %.2f)\n"),
			Gizmo, *Gizmos[Gizmo].ToString(), *Position.ToString(), *Low.ToString(), *High.ToString(),
			*Turn.ToString(), *TurnLow.ToString(), *TurnHigh.ToString(), Scale, ScaleLow, ScaleHigh);
	}
	const TArray<FVector3f> Landmarks = Sculptor()->GetFaceLandmarks(InCharacter);
	for (int32 Landmark = 0; Landmark < Landmarks.Num(); ++Landmark)
	{
		Out += FString::Printf(TEXT("landmark %d at %s\n"), Landmark, *Landmarks[Landmark].ToString());
	}
	return Out;
}

bool UHoamatCharacterBaker::SculptFace(UMetaHumanCharacter* InCharacter, const FString& OperationsJson)
{
	TArray<TSharedPtr<FJsonValue>> Operations;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(OperationsJson), Operations))
	{
		return false;
	}
	const TSharedRef<FMetaHumanCharacterIdentity::FState> Face = Sculptor()->CopyFaceState(InCharacter);
	const auto Vector = [](const FJsonObject& From, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
		return From.TryGetArrayField(Field, Parts) && Parts->Num() == 3
			? FVector3f((*Parts)[0]->AsNumber(), (*Parts)[1]->AsNumber(), (*Parts)[2]->AsNumber()) : FVector3f::ZeroVector;
	};
	for (const TSharedPtr<FJsonValue>& Value : Operations)
	{
		const FJsonObject& Operation = *Value->AsObject();
		bool bSymmetric = false;
		const bool bSaid = Operation.TryGetBoolField(TEXT("symmetric"), bSymmetric);
		const FVector3f Move = Vector(Operation, TEXT("move"));
		int32 Gizmo = 0;
		if (Operation.TryGetNumberField(TEXT("gizmo"), Gizmo))
		{
			bSymmetric |= !bSaid;
			if (!Move.IsZero())
			{
				FVector3f Position;
				Face->GetGizmoPosition(Gizmo, Position);
				Face->SetGizmoPosition(Gizmo, Position + Move, bSymmetric, false);
			}
			const FVector3f Turn = Vector(Operation, TEXT("turn"));
			if (!Turn.IsZero())
			{
				FVector3f Rotation;
				Face->GetGizmoRotation(Gizmo, Rotation);
				Face->SetGizmoRotation(Gizmo, Rotation + Turn, bSymmetric, false);
			}
			double Grow = 0;
			if (Operation.TryGetNumberField(TEXT("scale"), Grow))
			{
				float Scale = 1;
				Face->GetGizmoScale(Gizmo, Scale);
				Face->SetGizmoScale(Gizmo, Scale + float(Grow), bSymmetric, false);
			}
			continue;
		}
		double Widen = 0;
		Operation.TryGetNumberField(TEXT("widen"), Widen);
		for (const TSharedPtr<FJsonValue>& Index : Operation.GetArrayField(TEXT("landmarks")))
		{
			const int32 Landmark = int32(Index->AsNumber());
			const TArray<FVector3f> Landmarks = Face->EvaluateLandmarks(Face->Evaluate().Vertices);
			if (!Landmarks.IsValidIndex(Landmark))
			{
				return false;
			}
			FVector3f Delta = Move;
			if (FMath::Abs(Landmarks[Landmark].X) > 0.1f)
			{
				Delta.X += float(Widen) * (Landmarks[Landmark].X > 0 ? 1 : -1);
			}
			Face->TranslateLandmark(Landmark, Delta, bSymmetric);
		}
	}
	Sculptor()->CommitFaceState(InCharacter, Face);
	return true;
}

UHoamatCharacterData* UHoamatCharacterBaker::Build(const FString& SettingsJson)
{
	TSharedPtr<FJsonObject> Settings;
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(SettingsJson), Settings);
	if (!Settings || !State)
	{
		return nullptr;
	}
	const FShape& Base = State->Base;
	const FReferenceSkeleton& FaceSkeleton = Face->GetRefSkeleton();
	const FReferenceSkeleton& BodySkeleton = Body->GetRefSkeleton();

	// the face takes spine, neck and head from the body while running
	const TArray<FTransform> FaceRest = ComponentPose(FaceSkeleton, Base.FaceBones);
	const TArray<FTransform> BodyRest = ComponentPose(BodySkeleton, Base.BodyBones);
	double Seam = 0;
	for (int32 Bone = 0; Bone < FaceRest.Num(); ++Bone)
	{
		const int32 Other = BodySkeleton.FindBoneIndex(FaceSkeleton.GetBoneName(Bone));
		if (Other != INDEX_NONE)
		{
			Seam = FMath::Max(Seam, FVector::Distance(FaceRest[Bone].GetTranslation(), BodyRest[Other].GetTranslation()));
		}
	}
	Log.Add(FString::Printf(TEXT("bones shared by face and body differ by at most %.3f cm"), Seam));

	TArray<FMeshDescription> FaceLods = Base.FaceLods;
	TArray<FMeshDescription> BodyLods = Base.BodyLods;
	for (const TPair<FName, FEndShape>& Variant : State->Variants)
	{
		const TArray<FMatrix44d> FaceMotion = BoneMotion(FaceSkeleton, Base.FaceBones, Variant.Value.FaceBones);
		const TArray<FMatrix44d> BodyMotion = BoneMotion(BodySkeleton, Base.BodyBones, Variant.Value.BodyBones);
		for (const TPair<FName, int32>& Half : State->Halves(Variant.Key))
		{
			for (int32 Lod = 0; Lod < Variant.Value.Face.Num(); ++Lod)
			{
				AddMorph(FaceLods[Lod], Half.Key, Variant.Value.Face[Lod], FaceMotion, Half.Value);
			}
			for (int32 Lod = 0; Lod < Variant.Value.Body.Num(); ++Lod)
			{
				AddMorph(BodyLods[Lod], Half.Key, Variant.Value.Body[Lod], BodyMotion, Half.Value);
			}
		}
	}

	UPackage* Package = NewAsset(OutFolder, TEXT("DA_Person"));
	UHoamatCharacterData* Data = NewObject<UHoamatCharacterData>(Package, TEXT("DA_Person"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Data);

	// for picking, the coarsest level of detail that has morph targets is enough
	const int32 FacePick = FMath::Min(State->FaceMorphLods, FaceLods.Num()) - 1;
	const int32 BodyPick = FMath::Min(State->BodyMorphLods, BodyLods.Num()) - 1;
	TArray<TTuple<FName, const TArray<FVector3f>*, int32>> FaceSources;
	TArray<TTuple<FName, const TArray<FVector3f>*, int32>> BodySources;
	for (const TPair<FName, FEndShape>& Variant : State->Variants)
	{
		for (const TPair<FName, int32>& Half : State->Halves(Variant.Key))
		{
			FaceSources.Emplace(Half.Key, &Variant.Value.Face[FacePick].Points, Half.Value);
			BodySources.Emplace(Half.Key, &Variant.Value.Body[BodyPick].Points, Half.Value);
		}
	}
	Data->PickFace = PickOf(FaceLods[FacePick], { TEXT("head"), TEXT("eyeLeft"), TEXT("eyeRight") }, FaceSources);
	Data->PickBody = PickOf(BodyLods[BodyPick], {}, BodySources);
	for (const FHoamatPickMesh* Pick : { &Data->PickFace, &Data->PickBody })
	{
		int32 Moved = 0;
		for (const FHoamatPickMorph& Morph : Pick->Morphs)
		{
			Moved += Morph.Points.Num();
		}
		Log.Add(FString::Printf(TEXT("pick mesh: %d points, %d triangles, %d morphs, %.1f MB"), Pick->Points.Num(), Pick->Triangles.Num() / 3,
			Pick->Morphs.Num(), (Pick->Points.Num() * 24 + Pick->Triangles.Num() * 2 + Moved * 26) / 1048576.0));
	}

	// garments are moved onto this body, then tied to it like any other garment would be
	FMeshDescription Whole;
	GetSkin(NAME_None, Whole);
	TArray<FSkeletalMaterial> BodySlots = Body->GetMaterials();
	for (const TSharedPtr<FJsonValue>& Value : Settings->GetArrayField(TEXT("garments")))
	{
		const FJsonObject& Garment = *Value->AsObject();
		const FString Name = Garment.GetStringField(TEXT("name"));
		const UStaticMesh* Model = LoadObject<UStaticMesh>(nullptr, *Garment.GetStringField(TEXT("model")));
		const USkeletalMesh* MadeOn = LoadObject<USkeletalMesh>(nullptr, *Garment.GetStringField(TEXT("madeOn")));
		if (!Model || !MadeOn)
		{
			Log.Add(FString::Printf(TEXT("error: garment %s not found"), *Name));
			return nullptr;
		}
		const float Gap = Garment.GetNumberField(TEXT("gap"));
		const int32 Passes = Garment.GetIntegerField(TEXT("drape"));
		int32 Material = INDEX_NONE;
		FMeshDescription Mesh = Dress(Model, Garment.GetStringField(TEXT("part")), MadeOn, Base.BodyLods[0], Whole,
			BodySkeleton, Base.BodyBones, Gap, Passes, FName(*Name), Material);
		if (Material == INDEX_NONE)
		{
			Log.Add(FString::Printf(TEXT("error: garment %s has no such part"), *Name));
			return nullptr;
		}

		const TArray<FAnchor> Anchors = Wrap(Positions(Mesh), Whole);
		const FMeshDescription Plain = Mesh;
		for (const TPair<FName, FEndShape>& Variant : State->Variants)
		{
			FMeshDescription Target = Plain;
			FMeshDescription Shape;
			GetSkin(Variant.Key, Shape);
			TArray<FVector3f> Moved = Unwrap(Anchors, Positions(Shape));
			const FSkin Skin(Shape);
			Fit(Moved, Skin, Gap * 0.8f);
			Drape(Moved, Plain, Skin, Passes);
			TVertexAttributesRef<FVector3f> Changed = Target.GetVertexPositions();
			for (int32 Vertex = 0; Vertex < Moved.Num(); ++Vertex)
			{
				Changed[FVertexID(Vertex)] = Moved[Vertex];
			}
			ComputeNormals(Target);
			const TArray<FMatrix44d> Motion = BoneMotion(BodySkeleton, Base.BodyBones, Variant.Value.BodyBones);
			for (const TPair<FName, int32>& Half : State->Halves(Variant.Key))
			{
				AddMorph(Mesh, Half.Key, LodOf(Target), Motion, Half.Value);
			}
		}

		const FString AssetName = TEXT("SK_Person") + Name.Left(1).ToUpper() + Name.RightChop(1);
		// a copy of the body mesh, emptied: a mesh made from nothing loses its morph targets when saved
		USkeletalMesh* Clothing = CopyMesh(Body, OutFolder, AssetName);
		Clothing->RemoveUserDataOfClass(UDNAAssetUserData::StaticClass());
		Clothing->SetNumSourceModels(1);
		while (Clothing->GetImportedModel()->LODModels.Num() > 1)
		{
			Clothing->GetImportedModel()->LODModels.RemoveAt(Clothing->GetImportedModel()->LODModels.Num() - 1);
		}
		FSkeletalMeshLODInfo& Info = *Clothing->GetLODInfo(0);
		Info.BuildSettings.bRecomputeNormals = false;
		Info.BuildSettings.bRecomputeTangents = true;
		Info.LODMaterialMap.Reset();
		Clothing->SetMaterials({ FSkeletalMaterial(Model->GetMaterial(Material), FName(*Name), FName(*Name)) });
		Commit(Clothing, 0, Mesh);
		Clothing->SetImportedBounds(Body->GetImportedBounds());
		Clothing->CalculateInvRefMatrices();
		Clothing->PostEditChange();
		Clothing->MarkPackageDirty();
		(Name == TEXT("top") ? Data->Top : Data->Bottom) = Clothing;

		// hide the skin under the garment, on every LOD of the body
		const TArray<bool> Inside = Under(Base.BodyLods[0], Mesh, Garment.GetIntegerField(TEXT("rings")));
		const FName Slot(*(TEXT("under_") + Name));
		const TArray<FVector3f> Full = Positions(Base.BodyLods[0]);
		const int32 Hidden = SplitCovered(BodyLods[0], Inside, Slot);
		for (int32 Lod = 1; Lod < BodyLods.Num(); ++Lod)
		{
			const TArray<FVector3f> Coarse = Positions(BodyLods[Lod]);
			TArray<bool> CoarseInside;
			for (const FVector3f& Point : Coarse)
			{
				int32 Best = 0;
				float Distance = MAX_flt;
				for (int32 Vertex = 0; Vertex < Full.Num(); ++Vertex)
				{
					const float D = FVector3f::DistSquared(Point, Full[Vertex]);
					if (D < Distance)
					{
						Distance = D;
						Best = Vertex;
					}
				}
				CoarseInside.Add(Inside[Best]);
			}
			SplitCovered(BodyLods[Lod], CoarseInside, Slot);
		}
		FSkeletalMaterial SkinSlot = Body->GetMaterials()[0];
		SkinSlot.MaterialSlotName = Slot;
		SkinSlot.ImportedMaterialSlotName = Slot;
		BodySlots.Add(SkinSlot);
		Log.Add(FString::Printf(TEXT("%s: %d vertices, %d morph targets, hides %d body polygons"),
			*Name, Mesh.Vertices().Num(), Clothing->GetMorphTargets().Num(), Hidden));
	}

	Body->SetMaterials(BodySlots);
	for (int32 Lod = 0; Lod < FaceLods.Num(); ++Lod)
	{
		Commit(Face, Lod, FaceLods[Lod]);
	}
	for (int32 Lod = 0; Lod < BodyLods.Num(); ++Lod)
	{
		Commit(Body, Lod, BodyLods[Lod]);
	}
	Face->PostEditChange();
	Body->PostEditChange();
	Log.Add(FString::Printf(TEXT("morph targets: face %d, body %d"), Face->GetMorphTargets().Num(), Body->GetMorphTargets().Num()));

	for (const TSharedPtr<FJsonValue>& Value : Settings->GetArrayField(TEXT("sliders")))
	{
		const FJsonObject& Wanted = *Value->AsObject();
		FHoamatSlider Slider;
		Slider.Id = FName(*Wanted.GetStringField(TEXT("id")));
		Slider.Label = Wanted.GetStringField(TEXT("label"));
		Slider.Min = Wanted.GetNumberField(TEXT("min"));
		Slider.Max = Wanted.GetNumberField(TEXT("max"));
		Slider.Default = Wanted.GetNumberField(TEXT("default"));
		FString Shared;
		if (Wanted.TryGetStringField(TEXT("shared"), Shared))
		{
			Slider.Shared = *Shared;
			Slider.SharedLimit = Wanted.GetNumberField(TEXT("sharedLimit"));
		}
		// joints turned by hand, for what no body shape gives, such as posture
		const auto Turns = [&](FHoamatSliderEnd& End, const TCHAR* Side)
		{
			const TSharedPtr<FJsonObject>* Joints = nullptr;
			const TSharedPtr<FJsonObject>* Spec = nullptr;
			if (!Wanted.TryGetObjectField(Side, Spec) || !(*Spec)->TryGetObjectField(TEXT("joints"), Joints))
			{
				return;
			}
			for (const auto& Joint : (*Joints)->Values)
			{
				const FName Bone(*FString(*Joint.Key));
				const TArray<TSharedPtr<FJsonValue>>& Degrees = Joint.Value->AsArray();
				// given about the axes of the character (x to its left, y forward, z up)
				const FVector About(Degrees[0]->AsNumber(), Degrees[1]->AsNumber(), Degrees[2]->AsNumber());
				const auto Add = [&](const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Rest, FHoamatJoints& Into)
				{
					const int32 Index = Skeleton.FindBoneIndex(Bone);
					if (Index != INDEX_NONE)
					{
						const FQuat World = ComponentPose(Skeleton, Rest)[Index].GetRotation();
						const FVector Own = World.UnrotateVector(About * (UE_PI / 180));
						Into.Bones.Add(uint16(Index));
						Into.Moves.Add(FVector3f::ZeroVector);
						Into.Turns.Add(FVector3f(Own));
					}
				};
				Add(BodySkeleton, Base.BodyBones, End.Body);
				Add(FaceSkeleton, Base.FaceBones, End.Face);
			}
		};
		const auto Fill = [&](FHoamatSliderEnd& End, FHoamatSliderEnd& Right, const TCHAR* Side, const TCHAR* Spec)
		{
			const FName Name(*(Slider.Id.ToString() + Side));
			if (const FEndShape* Variant = State->Variants.Find(Name))
			{
				for (const TPair<FName, int32>& Half : State->Halves(Name))
				{
					FHoamatSliderEnd& Into = Half.Value < 0 ? Right : End;
					Into.Morph = Half.Key;
					Into.Face = Offsets(Base.FaceBones, Variant->FaceBones);
					Into.Body = Offsets(Base.BodyBones, Variant->BodyBones);
					Halve(Into.Face, FaceRest, Half.Value);
					Halve(Into.Body, BodyRest, Half.Value);
				}
				Log.Add(FString::Printf(TEXT("%s: %d face and %d body joints move"), *Name.ToString(), End.Face.Bones.Num(), End.Body.Bones.Num()));
			}
			Turns(End, Spec);
			if (End.Face.Bones.Num() || End.Body.Bones.Num())
			{
				End.Morph = End.Morph.IsNone() ? Name : End.Morph;
			}
		};
		Fill(Slider.Low, Slider.LowRight, TEXT("_low"), TEXT("low"));
		Fill(Slider.High, Slider.HighRight, TEXT("_high"), TEXT("high"));
		Data->Sliders.Add(MoveTemp(Slider));
	}

	Data->Face = Face;
	Data->Body = Body;
	Data->MarkPackageDirty();
	return Data;
}
