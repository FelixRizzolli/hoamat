#include "HoamatCharacterBaker.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "BoneWeights.h"
#include "DNA.h"
#include "DNAAssetUserData.h"
#include "DNAReader.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "GroomAsset.h"
#include "Materials/MaterialInterface.h"
#include "HoamatCharacterData.h"
#include "HoamatCharacterGroom.h"
#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterBodyIdentity.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "MetaHumanCharacterIdentity.h"
#include "Misc/FileHelper.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SkelMeshDNAUtils.h"
#include "SkeletalMeshAttributes.h"

using UE::Geometry::FDynamicMesh3;
using UE::Geometry::FDynamicMeshAABBTree3;

struct UHoamatCharacterBaker::FShape
{
	TArray<FMeshDescription> FaceLods;
	TArray<FMeshDescription> BodyLods;
	TArray<FTransform> FaceBones;
	TArray<FTransform> BodyBones;
};

struct UHoamatCharacterBaker::FState
{
	TSharedPtr<FMetaHumanCharacterIdentity::FState> FaceState;
	TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> BodyState;
	FShape Base;
	TMap<FName, FShape> Variants;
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

	/**
	 * Morph targets are applied before skinning, and the joints of a slider end also move the skin.
	 * The stored delta is what is left after the joints have done their part.
	 */
	void AddMorph(FMeshDescription& Mesh, FName Name, const FMeshDescription& Target, const TArray<FMatrix44d>& Bones)
	{
		FSkeletalMeshAttributes Attributes(Mesh);
		Attributes.RegisterMorphTargetAttribute(Name, true);
		TVertexAttributesRef<FVector3f> Deltas = Attributes.GetVertexMorphPositionDelta(Name);
		TVertexInstanceAttributesRef<FVector3f> NormalDeltas = Attributes.GetVertexInstanceMorphNormalDelta(Name);
		const FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		const TVertexAttributesConstRef<FVector3f> Base = Mesh.GetVertexPositions();
		const TVertexAttributesConstRef<FVector3f> Wanted = Target.GetVertexPositions();
		const TVertexInstanceAttributesConstRef<FVector3f> BaseNormals =
			Mesh.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		const TVertexInstanceAttributesConstRef<FVector3f> WantedNormals =
			Target.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);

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
			FVector3d Point(Wanted[Vertex]);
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
			Deltas[Vertex] = FVector3f(Point) - Base[Vertex];
		}
		for (const FVertexInstanceID Instance : Mesh.VertexInstances().GetElementIDs())
		{
			NormalDeltas[Instance] = WantedNormals[Instance] - BaseNormals[Instance];
		}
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
	 * Continues the highest opening of a garment upwards and a little outwards.
	 * The new points take over the skin weights of the edge they stand on.
	 */
	int32 AddCollar(FMeshDescription& Mesh, float Height)
	{
		TArray<FEdgeID> Open;
		float Top = -MAX_flt;
		for (const FEdgeID Edge : Mesh.Edges().GetElementIDs())
		{
			if (Mesh.GetNumEdgeConnectedTriangles(Edge) == 1)
			{
				Open.Add(Edge);
				Top = FMath::Max(Top, Mesh.GetVertexPositions()[Mesh.GetEdgeVertex(Edge, 0)].Z);
			}
		}
		// the neck opening is the one around the middle of the body, high up
		FVector3f Middle = FVector3f::ZeroVector;
		int32 Count = 0;
		TArray<FEdgeID> Ring;
		for (const FEdgeID Edge : Open)
		{
			const FVector3f P = Mesh.GetVertexPositions()[Mesh.GetEdgeVertex(Edge, 0)];
			if (P.Z > Top - 14 && FMath::Abs(P.X) < 14)
			{
				Ring.Add(Edge);
				Middle += P;
				++Count;
			}
		}
		if (!Count)
		{
			return 0;
		}
		Middle /= Count;

		FSkeletalMeshAttributes Attributes(Mesh);
		TVertexInstanceAttributesRef<FVector2f> Uvs = Attributes.GetVertexInstanceUVs();
		TMap<FVertexID, FVertexID> Upper;
		const auto Raise = [&](FVertexID Vertex)
		{
			if (const FVertexID* Found = Upper.Find(Vertex))
			{
				return *Found;
			}
			const FVertexID New = Mesh.CreateVertex();
			const FVector3f P = Mesh.GetVertexPositions()[Vertex];
			const FVector3f Away = FVector3f(P.X - Middle.X, P.Y - Middle.Y, 0).GetSafeNormal();
			Mesh.GetVertexPositions()[New] = P + FVector3f(0, 0, Height) - Away * (Height * 0.3f);
			FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
			TArray<UE::AnimationCore::FBoneWeight> Copy;
			for (const UE::AnimationCore::FBoneWeight Weight : Weights.Get(Vertex))
			{
				Copy.Add(Weight);
			}
			Weights.Set(New, Copy);
			Upper.Add(Vertex, New);
			return New;
		};

		const FPolygonGroupID Group = *Mesh.PolygonGroups().GetElementIDs().begin();
		for (const FEdgeID Edge : Ring)
		{
			const FTriangleID Triangle = Mesh.GetEdgeConnectedTriangleIDs(Edge)[0];
			FVertexID A = Mesh.GetEdgeVertex(Edge, 0);
			FVertexID B = Mesh.GetEdgeVertex(Edge, 1);
			// walk the edge the other way round than its triangle does, so both face the same side
			const TArrayView<const FVertexID> Corners = Mesh.GetTriangleVertices(Triangle);
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				if (Corners[Corner] == A && Corners[(Corner + 1) % 3] == B)
				{
					Swap(A, B);
					break;
				}
			}
			const FVertexID C = Raise(B);
			const FVertexID D = Raise(A);
			const auto Instance = [&](FVertexID Vertex, FVertexID Source)
			{
				const FVertexInstanceID New = Mesh.CreateVertexInstance(Vertex);
				const FVertexInstanceID Old = Mesh.GetVertexVertexInstanceIDs(Source)[0];
				Uvs.Set(New, 0, Uvs.Get(Old, 0));
				return New;
			};
			Mesh.CreateTriangle(Group, { Instance(A, A), Instance(B, B), Instance(C, B) });
			Mesh.CreateTriangle(Group, { Instance(A, A), Instance(C, B), Instance(D, A) });
		}
		return Upper.Num();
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

		TMap<FVertexID, FVertexID> Added;
		const auto Vertex = [&](FVertexID Old)
		{
			if (const FVertexID* Found = Added.Find(Old))
			{
				return *Found;
			}
			const FVector3f P = BaseFace.GetVertexPositions()[Old];
			int32 Welded = INDEX_NONE;
			for (int32 Other = 0; Other < Seam.Num() && Welded == INDEX_NONE; ++Other)
			{
				if (FVector3f::DistSquared(P, Seam[Other]) < 0.0004f)
				{
					Welded = Other;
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

	TArray<FHoamatBoneOffset> Offsets(const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Base, const TArray<FTransform>& Target)
	{
		TArray<FHoamatBoneOffset> Out;
		for (int32 Bone = 0; Bone < Base.Num(); ++Bone)
		{
			const FVector Translation = Target[Bone].GetTranslation() - Base[Bone].GetTranslation();
			const FQuat Rotation = (Base[Bone].GetRotation().Inverse() * Target[Bone].GetRotation()).GetNormalized();
			if (Translation.Size() > 0.001 || Rotation.GetAngle() > 0.0002)
			{
				Out.Add({ Skeleton.GetBoneName(Bone), Translation, Rotation });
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

	TArray<FVector3f> Unwrap(const TArray<FAnchor>& Anchors, const FMeshDescription& BodyMesh)
	{
		const TArray<FVector3f> Points = Positions(BodyMesh);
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

	/** Which vertices of the body a garment covers, from the bones they follow and two heights */
	TArray<bool> Region(const FMeshDescription& Body, const FReferenceSkeleton& Skeleton, const TArray<FTransform>& Pose, const FJsonObject& Settings)
	{
		const TArray<FTransform> Component = ComponentPose(Skeleton, Pose);
		const auto Height = [&](const TCHAR* Field)
		{
			const TSharedPtr<FJsonObject> Limit = Settings.GetObjectField(Field);
			const int32 Bone = Skeleton.FindBoneIndex(FName(*Limit->GetStringField(TEXT("bone"))));
			return Component[Bone].GetTranslation().Z + Limit->GetNumberField(TEXT("offset"));
		};
		const double Top = Height(TEXT("top"));
		const double Bottom = Height(TEXT("bottom"));
		TArray<FString> Prefixes;
		Settings.TryGetStringArrayField(TEXT("bones"), Prefixes);

		FMeshDescription& Mutable = const_cast<FMeshDescription&>(Body);
		const FSkinWeightsVertexAttributesRef Weights = FSkeletalMeshAttributes(Mutable).GetVertexSkinWeights();
		TArray<bool> Out;
		Out.SetNumZeroed(Body.Vertices().GetArraySize());
		for (const FVertexID Vertex : Body.Vertices().GetElementIDs())
		{
			double Covered = 0;
			for (const UE::AnimationCore::FBoneWeight Influence : Weights.Get(Vertex))
			{
				// corrective and twist joints count for the bone they hang on
				int32 Bone = Influence.GetBoneIndex();
				bool bMatch = false;
				for (; Bone >= 0 && !bMatch; Bone = Skeleton.GetParentIndex(Bone))
				{
					const FString Name = Skeleton.GetBoneName(Bone).ToString();
					if (Name.StartsWith(TEXT("hand_")) || Name.StartsWith(TEXT("head")) || Name.StartsWith(TEXT("foot_")))
					{
						break;
					}
					bMatch = Prefixes.ContainsByPredicate([&Name](const FString& Prefix) { return Name.StartsWith(Prefix); });
				}
				Covered += bMatch ? Influence.GetWeight() : 0;
			}
			const float Z = Body.GetVertexPositions()[Vertex].Z;
			Out[Vertex.GetValue()] = Covered > 0.5 && Z < Top && Z > Bottom;
		}
		return Out;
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
	const auto Match = [&](const TArray<FMeshDescription>& Base, TArray<FMeshDescription>& Other, const TCHAR* Part)
	{
		for (int32 Lod = 0; Lod < Base.Num(); ++Lod)
		{
			FMeshDescription Ordered;
			int32 Unsure = 0;
			if (!Reorder(Base[Lod], Other[Lod], Ordered, Unsure))
			{
				Log.Add(FString::Printf(TEXT("error: %s %s LOD%d does not have the surface of the base"), *Name.ToString(), Part, Lod));
				return false;
			}
			if (Unsure)
			{
				Log.Add(FString::Printf(TEXT("%s %s LOD%d: %d points told apart by position"), *Name.ToString(), Part, Lod, Unsure));
			}
			Other[Lod] = MoveTemp(Ordered);
		}
		return true;
	};
	if (!Match(State->Base.FaceLods, Shape.FaceLods, TEXT("face")) || !Match(State->Base.BodyLods, Shape.BodyLods, TEXT("body")))
	{
		return false;
	}
	const auto Largest = [](const FMeshDescription& A, const FMeshDescription& B)
	{
		const TArray<FVector3f> From = Positions(A);
		const TArray<FVector3f> To = Positions(B);
		float Out = 0;
		for (int32 Vertex = 0; Vertex < From.Num(); ++Vertex)
		{
			Out = FMath::Max(Out, FVector3f::Distance(From[Vertex], To[Vertex]));
		}
		return Out;
	};
	Log.Add(FString::Printf(TEXT("%s: face moves %.2f cm, body %.2f cm"), *Name.ToString(),
		Largest(State->Base.FaceLods[0], Shape.FaceLods[0]), Largest(State->Base.BodyLods[0], Shape.BodyLods[0])));
	State->Variants.Add(Name, MoveTemp(Shape));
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
	for (const TPair<FName, FShape>& Variant : State->Variants)
	{
		const TArray<FMatrix44d> FaceMotion = BoneMotion(FaceSkeleton, Base.FaceBones, Variant.Value.FaceBones);
		const TArray<FMatrix44d> BodyMotion = BoneMotion(BodySkeleton, Base.BodyBones, Variant.Value.BodyBones);
		for (int32 Lod = 0; Lod < FaceLods.Num(); ++Lod)
		{
			AddMorph(FaceLods[Lod], Variant.Key, Variant.Value.FaceLods[Lod], FaceMotion);
		}
		for (int32 Lod = 0; Lod < BodyLods.Num(); ++Lod)
		{
			AddMorph(BodyLods[Lod], Variant.Key, Variant.Value.BodyLods[Lod], BodyMotion);
		}
	}

	UPackage* Package = NewAsset(OutFolder, TEXT("DA_TestPerson"));
	UHoamatCharacterData* Data = NewObject<UHoamatCharacterData>(Package, TEXT("DA_TestPerson"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Data);

	// garments are cut from the skin, then tied to it like any other garment would be
	const FMeshDescription Whole = Torso(Base.BodyLods[0], BodySkeleton, Base.FaceLods[0], FaceSkeleton, Base.BodyLods[0], Base.FaceLods[0]);
	TMap<FName, FMeshDescription> WholeVariants;
	for (const TPair<FName, FShape>& Variant : State->Variants)
	{
		WholeVariants.Add(Variant.Key, Torso(Variant.Value.BodyLods[0], BodySkeleton, Variant.Value.FaceLods[0], FaceSkeleton,
			Base.BodyLods[0], Base.FaceLods[0]));
	}
	TArray<FSkeletalMaterial> BodySlots = Body->GetMaterials();
	for (const TSharedPtr<FJsonValue>& Value : Settings->GetArrayField(TEXT("garments")))
	{
		const FJsonObject& Garment = *Value->AsObject();
		const FString Name = Garment.GetStringField(TEXT("name"));
		const TArray<bool> Covered = Region(Whole, BodySkeleton, Base.BodyBones, Garment);

		FMeshDescription Mesh = Whole;
		TArray<FTriangleID> Outside;
		for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexID> C = Mesh.GetTriangleVertices(Triangle);
			if (!Covered[C[0].GetValue()] || !Covered[C[1].GetValue()] || !Covered[C[2].GetValue()])
			{
				Outside.Add(Triangle);
			}
		}
		Mesh.DeleteTriangles(Outside);
		{
			// points without a triangle would shift the numbering of the built mesh
			TArray<FVertexID> Unused;
			for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
			{
				if (Mesh.GetVertexVertexInstanceIDs(Vertex).Num() == 0)
				{
					Unused.Add(Vertex);
				}
			}
			for (const FVertexID Vertex : Unused)
			{
				Mesh.DeleteVertex(Vertex);
			}
			FElementIDRemappings Remap;
			Mesh.Compact(Remap);
		}
		FSkeletalMeshAttributes Attributes(Mesh);
		for (const FPolygonGroupID Group : Mesh.PolygonGroups().GetElementIDs())
		{
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = FName(*Name);
		}

		// shape: smooth the anatomy away, keep a distance to the skin, add folds
		const TArray<TArray<int32>> Near = Neighbours(Mesh);
		TVertexAttributesRef<FVector3f> Points = Mesh.GetVertexPositions();
		TArray<FVector3f> Skin = Positions(Mesh);
		TArray<FVector3f> Out;
		for (const FVertexID Vertex : Mesh.Vertices().GetElementIDs())
		{
			Out.Add(VertexNormal(Mesh, Vertex));
		}
		TArray<bool> Edge;
		Edge.SetNumZeroed(Near.Num());
		for (const FEdgeID EdgeId : Mesh.Edges().GetElementIDs())
		{
			if (Mesh.GetNumEdgeConnectedTriangles(EdgeId) == 1)
			{
				Edge[Mesh.GetEdgeVertex(EdgeId, 0).GetValue()] = true;
				Edge[Mesh.GetEdgeVertex(EdgeId, 1).GetValue()] = true;
			}
		}
		const float Offset = Garment.GetNumberField(TEXT("thickness"));
		const float Fold = Garment.GetNumberField(TEXT("folds"));
		TArray<FVector3f> Shape = Skin;
		for (int32 Vertex = 0; Vertex < Shape.Num(); ++Vertex)
		{
			Shape[Vertex] += Out[Vertex] * Offset;
		}
		const int32 Iterations = Garment.GetIntegerField(TEXT("smooth"));
		for (int32 Iteration = 0; Iteration < Iterations; ++Iteration)
		{
			const TArray<FVector3f> Previous = Shape;
			for (int32 Vertex = 0; Vertex < Shape.Num(); ++Vertex)
			{
				FVector3f Sum = FVector3f::ZeroVector;
				int32 Count = 0;
				for (const int32 Other : Near[Vertex])
				{
					// an edge is only smoothed along itself, so that it becomes a clean hem
					if (!Edge[Vertex] || Edge[Other])
					{
						Sum += Previous[Other];
						++Count;
					}
				}
				if (Count)
				{
					Shape[Vertex] = FMath::Lerp(Previous[Vertex], Sum / Count, 0.6f);
				}
				const float Distance = FVector3f::DotProduct(Shape[Vertex] - Skin[Vertex], Out[Vertex]);
				if (Distance < Offset)
				{
					Shape[Vertex] += Out[Vertex] * (Offset - Distance);
				}
			}
		}
		for (int32 Vertex = 0; Vertex < Shape.Num(); ++Vertex)
		{
			const FVector P(Skin[Vertex]);
			const float Wave = FMath::PerlinNoise3D(FVector(P.X * 0.09, P.Y * 0.09, P.Z * 0.28));
			Shape[Vertex] += Out[Vertex] * (FMath::Max(Wave, 0.0f) * Fold * (Edge[Vertex] ? 0 : 1));
			// a raised strip down the front, where the zip is
			double Placket = 0;
			if (Garment.TryGetNumberField(TEXT("placket"), Placket) && Out[Vertex].Y > 0.5f && FMath::Abs(P.X) < 1.6)
			{
				Shape[Vertex] += Out[Vertex] * float(Placket * FMath::Clamp(1.6 - FMath::Abs(P.X), 0.0, 1.0));
			}
			Points[FVertexID(Vertex)] = Shape[Vertex];
		}
		double CollarHeight = 0;
		if (Garment.TryGetNumberField(TEXT("collar"), CollarHeight))
		{
			const int32 Added = AddCollar(Mesh, float(CollarHeight));
			Log.Add(FString::Printf(TEXT("%s: collar of %d points"), *Name, Added));
			Shape = Positions(Mesh);
		}
		ComputeNormals(Mesh);

		const TArray<FAnchor> Anchors = Wrap(Shape, Whole);
		const TArray<FMeshDescription> Plain = { Mesh };
		for (const TPair<FName, FShape>& Variant : State->Variants)
		{
			FMeshDescription Target = Plain[0];
			const TArray<FVector3f> Moved = Unwrap(Anchors, WholeVariants[Variant.Key]);
			TVertexAttributesRef<FVector3f> Changed = Target.GetVertexPositions();
			for (int32 Vertex = 0; Vertex < Moved.Num(); ++Vertex)
			{
				Changed[FVertexID(Vertex)] = Moved[Vertex];
			}
			ComputeNormals(Target);
			AddMorph(Mesh, Variant.Key, Target, BoneMotion(BodySkeleton, Base.BodyBones, Variant.Value.BodyBones));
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
		Clothing->SetMaterials({ FSkeletalMaterial(nullptr, FName(*Name), FName(*Name)) });
		Commit(Clothing, 0, Mesh);
		Clothing->SetImportedBounds(Body->GetImportedBounds());
		Clothing->CalculateInvRefMatrices();
		Clothing->PostEditChange();
		Log.Add(FString::Printf(TEXT("%s: %d morph targets"), *AssetName, Clothing->GetMorphTargets().Num()));
		Clothing->MarkPackageDirty();
		(Name == TEXT("jacket") ? Data->Jacket : Data->Trousers) = Clothing;

		// hide the skin that is two rings or more inside the garment, on every LOD of the body
		TArray<bool> Inside = Covered;
		Inside.SetNum(Base.BodyLods[0].Vertices().GetArraySize());
		const TArray<TArray<int32>> BodyNear = Neighbours(Base.BodyLods[0]);
		for (int32 Ring = 0; Ring < 3; ++Ring)
		{
			const TArray<bool> Previous = Inside;
			for (int32 Vertex = 0; Vertex < Inside.Num(); ++Vertex)
			{
				for (const int32 Other : BodyNear[Vertex])
				{
					Inside[Vertex] &= Previous[Other];
				}
			}
		}
		const FName Slot(*(TEXT("under_") + Name));
		const TArray<FVector3f> Full = Positions(Base.BodyLods[0]);
		int32 Hidden = SplitCovered(BodyLods[0], Inside, Slot);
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
		FSkeletalMaterial Material = Body->GetMaterials()[0];
		Material.MaterialSlotName = Slot;
		Material.ImportedMaterialSlotName = Slot;
		BodySlots.Add(Material);
		Log.Add(FString::Printf(TEXT("%s: %d vertices, hides %d body polygons"), *Name, Mesh.Vertices().Num(), Hidden));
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
		const auto Fill = [&](FHoamatSliderEnd& End, const TCHAR* Side)
		{
			End.Morph = FName(*(Slider.Id.ToString() + Side));
			if (const FShape* Shape = State->Variants.Find(End.Morph))
			{
				End.FaceOffsets = Offsets(FaceSkeleton, Base.FaceBones, Shape->FaceBones);
				End.BodyOffsets = Offsets(BodySkeleton, Base.BodyBones, Shape->BodyBones);
				Log.Add(FString::Printf(TEXT("%s: %d face and %d body joints move"), *End.Morph.ToString(), End.FaceOffsets.Num(), End.BodyOffsets.Num()));
			}
		};
		Fill(Slider.Low, TEXT("_low"));
		Fill(Slider.High, TEXT("_high"));
		Data->Sliders.Add(MoveTemp(Slider));
	}

	const TSharedPtr<FJsonObject> Hair = Settings->GetObjectField(TEXT("hair"));
	const TSharedPtr<FJsonObject> Brows = Settings->GetObjectField(TEXT("brows"));
	const TArray<FTransform> Rest = ComponentPose(FaceSkeleton, Base.FaceBones);
	const int32 LeftEye = FaceSkeleton.FindBoneIndex(TEXT("FACIAL_L_Eye"));
	const int32 RightEye = FaceSkeleton.FindBoneIndex(TEXT("FACIAL_R_Eye"));
	if (LeftEye == INDEX_NONE || RightEye == INDEX_NONE)
	{
		Log.Add(TEXT("error: eye joints not found, no hair built"));
	}
	else
	{
		const FVector Eyes = (Rest[LeftEye].GetTranslation() + Rest[RightEye].GetTranslation()) / 2;
		Data->Hair = HoamatGroom::Scalp(Base.FaceLods[0], FVector3f(Eyes), *Hair, NewAsset(OutFolder, TEXT("GR_PersonHair")), TEXT("GR_PersonHair"), Log);
		Data->Brows = HoamatGroom::Brows(Base.FaceLods[0], FVector3f(Eyes), *Brows, NewAsset(OutFolder, TEXT("GR_PersonBrows")), TEXT("GR_PersonBrows"), Log);
	}

	Data->Face = Face;
	Data->Body = Body;
	Data->MarkPackageDirty();
	return Data;
}

bool UHoamatCharacterBaker::ExportUvs(const FString& File)
{
	if (!State)
	{
		return false;
	}
	TArray<FString> Lines;
	const TArray<FTransform> Rest = ComponentPose(Face->GetRefSkeleton(), State->Base.FaceBones);
	const int32 LeftEye = Face->GetRefSkeleton().FindBoneIndex(TEXT("FACIAL_L_Eye"));
	const int32 RightEye = Face->GetRefSkeleton().FindBoneIndex(TEXT("FACIAL_R_Eye"));
	if (LeftEye != INDEX_NONE && RightEye != INDEX_NONE)
	{
		const FVector Eyes = (Rest[LeftEye].GetTranslation() + Rest[RightEye].GetTranslation()) / 2;
		Lines.Add(FString::Printf(TEXT("eyes %.3f %.3f %.3f"), Eyes.X, Eyes.Y, Eyes.Z));
	}
	const auto Write = [&Lines](const FMeshDescription& Mesh, const TCHAR* Part)
	{
		FMeshDescription& Mutable = const_cast<FMeshDescription&>(Mesh);
		const TPolygonGroupAttributesConstRef<FName> Slots = FSkeletalMeshAttributes(Mutable).GetPolygonGroupMaterialSlotNames();
		const TVertexInstanceAttributesConstRef<FVector2f> Uvs = Mesh.VertexInstanceAttributes().GetAttributesRef<FVector2f>(MeshAttribute::VertexInstance::TextureCoordinate);
		const TVertexInstanceAttributesConstRef<FVector3f> Normals = Mesh.VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
		for (const FTriangleID Triangle : Mesh.Triangles().GetElementIDs())
		{
			FString Line = FString::Printf(TEXT("%s %s"), Part, *Slots[Mesh.GetTrianglePolygonGroup(Triangle)].ToString());
			for (const FVertexInstanceID Instance : Mesh.GetTriangleVertexInstances(Triangle))
			{
				const FVector3f P = Mesh.GetVertexPositions()[Mesh.GetVertexInstanceVertex(Instance)];
				const FVector2f Uv = Uvs.Get(Instance, 0);
				const FVector3f N = Normals[Instance];
				Line += FString::Printf(TEXT(" %.5f %.5f %.3f %.3f %.3f %.3f %.3f %.3f"), Uv.X, Uv.Y, P.X, P.Y, P.Z, N.X, N.Y, N.Z);
			}
			Lines.Add(MoveTemp(Line));
		}
	};
	Write(State->Base.FaceLods[0], TEXT("face"));
	Write(State->Base.BodyLods[0], TEXT("body"));
	return FFileHelper::SaveStringArrayToFile(Lines, *File);
}

void UHoamatCharacterBaker::SetGroomMaterial(UGroomAsset* Groom, UMaterialInterface* Material)
{
	const FName Slot(TEXT("Hair"));
	FHairGroupsMaterial Entry;
	Entry.Material = Material;
	Entry.SlotName = Slot;
	Groom->GetHairGroupsMaterials() = { Entry };
	for (FHairGroupsRendering& Group : Groom->GetHairGroupsRendering())
	{
		Group.MaterialSlotName = Slot;
	}
	Groom->MarkPackageDirty();
}
