#include "HoamatFieldsCards.h"

#include "DynamicMeshBuilder.h"
#include "LocalVertexFactory.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "StaticMeshResources.h"

struct FFieldsCardBuffers::FSection
{
	int32 Material = 0;
	FStaticMeshVertexBuffers Points;
	FDynamicMeshIndexBuffer32 Triangles;
	TUniquePtr<FLocalVertexFactory> Factory;
};

FFieldsCardBuffers::FFieldsCardBuffers() : Box(ForceInit)
{
}

FFieldsCardBuffers::~FFieldsCardBuffers()
{
	if (bReady)
	{
		check(IsInParallelRenderingThread() || IsInRenderingThread());
		for (const TUniquePtr<FSection>& One : Sections)
		{
			One->Points.PositionVertexBuffer.ReleaseResource();
			One->Points.StaticMeshVertexBuffer.ReleaseResource();
			One->Points.ColorVertexBuffer.ReleaseResource();
			One->Triangles.ReleaseResource();
			One->Factory->ReleaseResource();
		}
	}
}

void FFieldsCardBuffers::InitResources(FRHICommandListBase& RHICmdList, ERHIFeatureLevel::Type FeatureLevel)
{
	if (bReady)
	{
		return;
	}
	bReady = true;
	for (const TUniquePtr<FSection>& One : Sections)
	{
		One->Points.PositionVertexBuffer.InitResource(RHICmdList);
		One->Points.StaticMeshVertexBuffer.InitResource(RHICmdList);
		One->Points.ColorVertexBuffer.InitResource(RHICmdList);
		One->Triangles.InitResource(RHICmdList);
		One->Factory = MakeUnique<FLocalVertexFactory>(FeatureLevel, "FHoamatFieldsCards");
		FLocalVertexFactory::FDataType Data;
		One->Points.PositionVertexBuffer.BindPositionVertexBuffer(One->Factory.Get(), Data);
		One->Points.StaticMeshVertexBuffer.BindTangentVertexBuffer(One->Factory.Get(), Data);
		One->Points.StaticMeshVertexBuffer.BindPackedTexCoordVertexBuffer(One->Factory.Get(), Data);
		One->Points.StaticMeshVertexBuffer.BindLightMapVertexBuffer(One->Factory.Get(), Data, 0);
		One->Points.ColorVertexBuffer.BindColorVertexBuffer(One->Factory.Get(), Data);
		One->Factory->SetData(RHICmdList, Data);
		One->Factory->InitResource(RHICmdList);
	}
}

void FFieldsCardBuffers::Release(TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe>& Buffers)
{
	if (Buffers.IsValid())
	{
		ENQUEUE_RENDER_COMMAND(HoamatFieldsRelease)([Last = MoveTemp(Buffers)](FRHICommandListImmediate&) mutable { Last.Reset(); });
		Buffers.Reset();
	}
}

TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe> UHoamatFieldsCards::Prepare(const FFieldsMerged& From)
{
	TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe> Out = MakeShared<FFieldsCardBuffers, ESPMode::ThreadSafe>();
	for (const FFieldsCard::FPart& Part : From.Parts)
	{
		const int32 Num = Part.Points.Num();
		if (Num == 0 || Part.Triangles.Num() == 0)
		{
			continue;
		}
		TUniquePtr<FFieldsCardBuffers::FSection> New = MakeUnique<FFieldsCardBuffers::FSection>();
		New->Material = Part.Material;
		New->Points.PositionVertexBuffer.Init(Num, false);
		New->Points.StaticMeshVertexBuffer.Init(Num, 2, false);
		New->Points.ColorVertexBuffer.Init(Num, false);
		for (int32 i = 0; i < Num; ++i)
		{
			const FFieldsPoint& Point = Part.Points[i];
			const FVector3f Normal(Point.NX, Point.NY, Point.NZ), Tangent(Point.TX, Point.TY, Point.TZ);
			New->Points.PositionVertexBuffer.VertexPosition(i) = FVector3f(Point.X, Point.Y, Point.Z);
			New->Points.StaticMeshVertexBuffer.SetVertexTangents(i, Tangent, FVector3f::CrossProduct(Normal, Tangent) * (Point.TW < 0 ? -1.f : 1.f), Normal);
			New->Points.StaticMeshVertexBuffer.SetVertexUV(i, 0, FVector2f(Point.U0, Point.V0));
			New->Points.StaticMeshVertexBuffer.SetVertexUV(i, 1, FVector2f(Point.U1, Point.V1));
			New->Points.ColorVertexBuffer.VertexColor(i) = FColor(Point.Colour);
		}
		New->Triangles.Indices = Part.Triangles;
		Out->Sections.Add(MoveTemp(New));
	}
	if (Out->Sections.Num() > 0)
	{
		Out->Box = FBox(From.Lowest, From.Highest);
	}
	return Out;
}

namespace
{
	class FHoamatFieldsCardsProxy final : public FPrimitiveSceneProxy
	{
	public:
		FHoamatFieldsCardsProxy(const UHoamatFieldsCards* Component, const TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe>& InBuffers)
			: FPrimitiveSceneProxy(Component), Buffers(InBuffers), Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
		{
			for (int32 i = 0; i < Buffers->Sections.Num(); ++i)
			{
				const UMaterialInterface* Material = Component->GetMaterial(i);
				Materials.Add((Material ? Material : UMaterial::GetDefaultMaterial(MD_Surface))->GetRenderProxy());
			}
		}

		virtual SIZE_T GetTypeHash() const override
		{
			static size_t Unique;
			return reinterpret_cast<size_t>(&Unique);
		}

		virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

		virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override
		{
			Buffers->InitResources(RHICmdList, GetScene().GetFeatureLevel());
		}

		virtual void DrawStaticElements(FStaticPrimitiveDrawInterface* PDI) override
		{
			PDI->ReserveMemoryForMeshes(Buffers->Sections.Num());
			for (int32 i = 0; i < Buffers->Sections.Num(); ++i)
			{
				const FFieldsCardBuffers::FSection& One = *Buffers->Sections[i];
				FMeshBatch Mesh;
				FMeshBatchElement& Element = Mesh.Elements[0];
				Element.IndexBuffer = &One.Triangles;
				Element.PrimitiveUniformBuffer = GetUniformBuffer();
				Element.FirstIndex = 0;
				Element.NumPrimitives = One.Triangles.Indices.Num() / 3;
				Element.MinVertexIndex = 0;
				Element.MaxVertexIndex = One.Points.PositionVertexBuffer.GetNumVertices() - 1;
				Mesh.VertexFactory = One.Factory.Get();
				Mesh.MaterialRenderProxy = Materials[i];
				Mesh.ReverseCulling = IsLocalToWorldDeterminantNegative();
				Mesh.Type = PT_TriangleList;
				Mesh.DepthPriorityGroup = SDPG_World;
				Mesh.LODIndex = 0;
				Mesh.SegmentIndex = uint8(i);
				Mesh.MeshIdInPrimitive = uint16(i);
				Mesh.CastShadow = CastsDynamicShadow();
				PDI->DrawMesh(Mesh, FLT_MAX);
			}
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bShadowRelevance = IsShadowCast(View);
			Result.bStaticRelevance = true;
			Result.bDynamicRelevance = false;
			Result.bRenderInMainPass = ShouldRenderInMainPass();
			Result.bUsesLightingChannels = GetLightingChannelMask() != GetDefaultLightingChannelMask();
			Relevance.SetPrimitiveViewRelevance(Result);
			return Result;
		}

	private:
		TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe> Buffers;
		TArray<const FMaterialRenderProxy*> Materials;
		FMaterialRelevance Relevance;
	};
}

void UHoamatFieldsCards::Init(const TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe>& InBuffers, const TArray<TObjectPtr<UMaterialInterface>>& Materials)
{
	Buffers = InBuffers;
	for (int32 i = 0; i < Buffers->Sections.Num(); ++i)
	{
		const int32 Material = Buffers->Sections[i]->Material;
		SetMaterial(i, Materials.IsValidIndex(Material) ? Materials[Material].Get() : nullptr);
	}
}

FPrimitiveSceneProxy* UHoamatFieldsCards::CreateSceneProxy()
{
	return Buffers.IsValid() && Buffers->Sections.Num() > 0 ? new FHoamatFieldsCardsProxy(this, Buffers) : nullptr;
}

int32 UHoamatFieldsCards::GetNumMaterials() const
{
	return Buffers.IsValid() ? Buffers->Sections.Num() : 0;
}

FBoxSphereBounds UHoamatFieldsCards::CalcBounds(const FTransform& LocalToWorld) const
{
	return Buffers.IsValid() && Buffers->Box.IsValid ? FBoxSphereBounds(Buffers->Box).TransformBy(LocalToWorld) : FBoxSphereBounds(LocalToWorld.GetLocation(), FVector::ZeroVector, 0);
}

void UHoamatFieldsCards::BeginDestroy()
{
	FFieldsCardBuffers::Release(Buffers);
	Super::BeginDestroy();
}
