#include "HoamatTerrainTools.h"

#include "ImageCore.h"
#include "ImageUtils.h"
#include "Landscape.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeInfo.h"
#include "LandscapeLayerInfoObject.h"

int32 UHoamatTerrainTools::ImportHoles(ALandscape* Landscape, FName EditLayer, const FString& File)
{
	ULandscapeInfo* Info = Landscape ? Landscape->GetLandscapeInfo() : nullptr;
	const ULandscapeEditLayerBase* Layer = Landscape ? Landscape->GetEditLayerConst(EditLayer) : nullptr;
	FIntRect Extent;
	FImage Image;
	if (!Info || !Layer || !Info->GetLandscapeExtent(Extent) || !FImageUtils::LoadImage(*File, Image))
	{
		return -1;
	}
	Image.ChangeFormat(ERawImageFormat::G8, EGammaSpace::Linear);
	const int32 Width = Extent.Max.X - Extent.Min.X + 1;
	const int32 Height = Extent.Max.Y - Extent.Min.Y + 1;
	if (Image.SizeX != Width || Image.SizeY != Height)
	{
		return -1;
	}

	TArray<uint8> Weights;
	Weights.SetNumUninitialized(Width * Height);
	const TArrayView64<uint8> Pixels = Image.AsG8();
	int32 Count = 0;
	for (int32 Index = 0; Index < Weights.Num(); ++Index)
	{
		Weights[Index] = Pixels[Index] > 127 ? 255 : 0;
		Count += Weights[Index] ? 1 : 0;
	}

	const FScopedSetLandscapeEditingLayer Scope(Landscape, Layer->GetGuid(), [Landscape]
	{
		Landscape->RequestLayersContentUpdate(ELandscapeLayerUpdateMode::Update_Weightmap_All);
	});
	TAlphamapAccessor<false> Accessor(Info, ALandscapeProxy::VisibilityLayer);
	Accessor.SetData(Extent.Min.X, Extent.Min.Y, Extent.Max.X, Extent.Max.Y, Weights.GetData(), ELandscapeLayerPaintingRestriction::None);
	return Count;
}
