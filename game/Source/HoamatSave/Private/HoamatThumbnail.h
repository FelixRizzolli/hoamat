#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"

class FRHIGPUTextureReadback;

/**
 * Takes a small picture of the game without the interface and without waiting for the graphics card: the
 * finished picture is scaled down there and fetched a few frames later.
 */
class FHoamatThumbnail : public FSceneViewExtensionBase
{
public:
	FHoamatThumbnail(const FAutoRegister& AutoRegister);
	virtual ~FHoamatThumbnail() override;

	void Request(FIntPoint InSize);

	/** Game thread, once per frame. True when the picture is there. */
	bool Take(TArray<FColor>& Out);

	virtual void SetupViewFamily(FSceneViewFamily& Family) override {}
	virtual void SetupView(FSceneViewFamily& Family, FSceneView& View) override {}
	virtual void BeginRenderViewFamily(FSceneViewFamily& Family) override {}
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View, FPostProcessingPassDelegateArray& Callbacks, bool bIsPassEnabled) override;

protected:
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override { return bWanted; }

private:
	FIntPoint Size = FIntPoint::ZeroValue;
	std::atomic<bool> bWanted = false;

	/** Render thread */
	TUniquePtr<FRHIGPUTextureReadback> Readback;

	FCriticalSection Lock;
	TArray<FColor> Pixels;

	FScreenPassTexture Draw(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs);
};
