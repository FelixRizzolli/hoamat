#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "HoamatFieldsCore.h"
#include "HoamatFieldsCards.generated.h"

class FFieldsCardBuffers;

/** Many far plants in one mesh. It never changes: a new one is made instead. */
UCLASS(NotBlueprintable, Transient)
class UHoamatFieldsCards : public UMeshComponent
{
	GENERATED_BODY()

public:
	/** Copies the points into buffers for the graphics card; for a job in the background */
	static TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe> Prepare(const FFieldsMerged& From);

	/** Materials: all of them, by the numbers in the parts. Before it is registered. */
	void Init(const TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe>& InBuffers, const TArray<TObjectPtr<UMaterialInterface>>& Materials);

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual int32 GetNumMaterials() const override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual void BeginDestroy() override;

private:
	TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe> Buffers;
};

/** The points and triangles of one mesh, shared by the component and the renderer */
class FFieldsCardBuffers
{
public:
	struct FSection;

	FFieldsCardBuffers();
	~FFieldsCardBuffers();

	/** On the render thread, once */
	void InitResources(FRHICommandListBase& RHICmdList, ERHIFeatureLevel::Type FeatureLevel);
	/** The last owner has to go on the render thread */
	static void Release(TSharedPtr<FFieldsCardBuffers, ESPMode::ThreadSafe>& Buffers);

	TArray<TUniquePtr<FSection>> Sections;
	FBox Box;
	bool bReady = false;
};
