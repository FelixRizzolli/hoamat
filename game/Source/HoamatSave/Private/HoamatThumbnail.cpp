#include "HoamatThumbnail.h"

#include "PostProcess/PostProcessMaterialInputs.h"
#include "RHIGPUReadback.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "ScreenPass.h"

FHoamatThumbnail::FHoamatThumbnail(const FAutoRegister& AutoRegister)
	: FSceneViewExtensionBase(AutoRegister)
{
}

FHoamatThumbnail::~FHoamatThumbnail() = default;

void FHoamatThumbnail::Request(FIntPoint InSize)
{
	Size = InSize;
	{
		FScopeLock Guard(&Lock);
		Pixels.Reset();
	}
	bWanted = true;
}

bool FHoamatThumbnail::Take(TArray<FColor>& Out)
{
	{
		FScopeLock Guard(&Lock);
		if (Pixels.Num() > 0)
		{
			Out = MoveTemp(Pixels);
			Pixels.Reset();
			return true;
		}
	}
	ENQUEUE_RENDER_COMMAND(HoamatThumbnail)([This = StaticCastSharedRef<FHoamatThumbnail>(AsShared())](FRHICommandListImmediate&)
	{
		if (!This->Readback || !This->Readback->IsReady())
		{
			return;
		}
		int32 Pitch = 0;
		if (const FColor* Row = static_cast<const FColor*>(This->Readback->Lock(Pitch)))
		{
			FScopeLock Guard(&This->Lock);
			This->Pixels.SetNumUninitialized(This->Size.X * This->Size.Y);
			for (int32 Y = 0; Y < This->Size.Y; ++Y, Row += Pitch)
			{
				FMemory::Memcpy(&This->Pixels[Y * This->Size.X], Row, This->Size.X * sizeof(FColor));
			}
			for (FColor& Pixel : This->Pixels)
			{
				Pixel.A = 255;
			}
		}
		This->Readback->Unlock();
		This->Readback.Reset();
	});
	return false;
}

void FHoamatThumbnail::SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View, FPostProcessingPassDelegateArray& Callbacks, bool bIsPassEnabled)
{
	if (Pass == EPostProcessingPass::Tonemap && bWanted && !View.bIsSceneCapture)
	{
		Callbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FHoamatThumbnail::Draw));
	}
}

FScreenPassTexture FHoamatThumbnail::Draw(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
	const FScreenPassTexture Scene = FScreenPassTexture::CopyFromSlice(Graph, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
	if (Scene.IsValid() && bWanted.exchange(false))
	{
		// cut to the shape of the thumbnail, around the middle
		FIntRect Part = Scene.ViewRect;
		const FIntPoint Fit(FMath::Min(Part.Width(), Part.Height() * Size.X / Size.Y), FMath::Min(Part.Height(), Part.Width() * Size.Y / Size.X));
		Part.Min += (Part.Size() - Fit) / 2;
		Part.Max = Part.Min + Fit;

		// two steps, because one would skip most pixels of a large picture
		FScreenPassTexture From(Scene.Texture, Part);
		for (const int32 Factor : { 2, 1 })
		{
			const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(Size * Factor, PF_B8G8R8A8, FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource);
			const FScreenPassRenderTarget To(Graph.CreateTexture(Desc, TEXT("HoamatThumbnail")), ERenderTargetLoadAction::ENoAction);
			AddDrawTexturePass(Graph, FScreenPassViewInfo(View), From, To);
			From = To;
		}
		Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("HoamatThumbnail"));
		AddEnqueueCopyPass(Graph, Readback.Get(), From.Texture);
	}
	return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
}
