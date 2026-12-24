#include "HoamatCharacterBaker.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "TextureResource.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "ObjectTools.h"

namespace
{
	template <typename T>
	T* NewSkinAsset(const FString& Folder, const FString& Name)
	{
		UPackage* Package = CreatePackage(*(Folder / Name));
		T* Asset = NewObject<T>(Package, *Name, RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(Asset);
		Package->MarkPackageDirty();
		return Asset;
	}

	/** A texture that only lives in memory, such as a synthesized face, becomes an asset */
	UTexture* Keep(UTexture* Texture, const FString& Folder, const FString& Name, TMap<UTexture*, UTexture*>& Kept)
	{
		if (!Texture || Texture->GetOutermost() != GetTransientPackage())
		{
			return Texture;
		}
		if (UTexture** Found = Kept.Find(Texture))
		{
			return *Found;
		}
		UTexture2D* From = CastChecked<UTexture2D>(Texture);
		// a texture made in memory may have its pixels only in the form the renderer reads
		FImage Image;
		if (From->Source.IsValid())
		{
			From->Source.GetMipImage(Image, 0);
		}
		else
		{
			FTexturePlatformData* Pixels = From->GetPlatformData();
			check(Pixels && Pixels->PixelFormat == PF_B8G8R8A8);
			Image.Init(Pixels->SizeX, Pixels->SizeY, ERawImageFormat::BGRA8, From->SRGB ? EGammaSpace::sRGB : EGammaSpace::Linear);
			FMemory::Memcpy(Image.RawData.GetData(), Pixels->Mips[0].BulkData.LockReadOnly(), Image.RawData.Num());
			Pixels->Mips[0].BulkData.Unlock();
		}
		// named after the content, so that skin tones share the maps that do not differ between them
		const FString Unique = FString::Printf(TEXT("%s_%08X"), *Name, FCrc::MemCrc32(Image.RawData.GetData(), Image.RawData.Num()));
		if (UTexture2D* Saved = FindObject<UTexture2D>(nullptr, *(Folder / Unique + TEXT(".") + Unique)))
		{
			Kept.Add(Texture, Saved);
			return Saved;
		}
		UTexture2D* Copy = NewSkinAsset<UTexture2D>(Folder, Unique);
		Copy->Source.Init(Image);
		Copy->SRGB = From->SRGB;
		Copy->CompressionSettings = From->CompressionSettings;
		Copy->LODGroup = From->LODGroup;
		Copy->MipGenSettings = TMGS_FromTextureGroup;
		Copy->PostEditChange();
		UE_LOG(LogTemp, Display, TEXT("CHARACTER texture %s: %d px"), *Unique, int32(Copy->Source.GetSizeX()));
		Kept.Add(Texture, Copy);
		return Copy;
	}

	UMaterialInterface* KeepMaterial(UMaterialInterface* Material, const FString& Folder, const FString& Name,
		TMap<UTexture*, UTexture*>& Kept)
	{
		if (!Cast<UMaterialInstanceDynamic>(Material))
		{
			return Material;
		}
		// values set closer to the mesh win over those further up the chain
		TArray<UMaterialInstance*> Chain;
		UMaterialInterface* Parent = Material;
		while (UMaterialInstance* Instance = Cast<UMaterialInstance>(Parent))
		{
			if (!Instance->IsA<UMaterialInstanceDynamic>() && !Instance->GetPathName().StartsWith(TEXT("/Engine/Transient")))
			{
				break;
			}
			Chain.Insert(Instance, 0);
			Parent = Instance->Parent;
		}

		UMaterialInstanceConstant* Out = NewSkinAsset<UMaterialInstanceConstant>(Folder, Name);
		Out->SetParentEditorOnly(Parent);
		for (const UMaterialInstance* Instance : Chain)
		{
			for (const FScalarParameterValue& Value : Instance->ScalarParameterValues)
			{
				Out->SetScalarParameterValueEditorOnly(Value.ParameterInfo, Value.ParameterValue);
			}
			for (const FVectorParameterValue& Value : Instance->VectorParameterValues)
			{
				Out->SetVectorParameterValueEditorOnly(Value.ParameterInfo, Value.ParameterValue);
			}
			for (const FTextureParameterValue& Value : Instance->TextureParameterValues)
			{
				// wrinkle maps would need their weights driven every frame, which this character does not do
				const FString Parameter = Value.ParameterInfo.Name.ToString();
				if (Parameter.Contains(TEXT("Animated Delta")))
				{
					continue;
				}
				const FString TextureName = TEXT("T_") + ObjectTools::SanitizeObjectName(Parameter);
				Out->SetTextureParameterValueEditorOnly(Value.ParameterInfo, Keep(Value.ParameterValue, Folder, TextureName, Kept));
			}
		}
		Out->PostEditChange();
		return Out;
	}
}

void UHoamatCharacterBaker::ShowSkin(UMetaHumanCharacter* InCharacter)
{
	GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>()->UpdateCharacterPreviewMaterial(
		InCharacter, EMetaHumanCharacterSkinPreviewMaterial::Editable, false);
}

TMap<FName, UMaterialInterface*> UHoamatCharacterBaker::SaveSkin(UMetaHumanCharacter* InCharacter, const FString& Folder, const FString& Suffix)
{
	UMetaHumanCharacterEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>();
	TMap<FName, UMaterialInterface*> Out;
	TMap<UTexture*, UTexture*> Kept;
	const USkeletalMesh* Face = &*Subsystem->GetFaceEditMesh(InCharacter);
	for (const FSkeletalMaterial& Slot : Face->GetMaterials())
	{
		const FString Short = Slot.MaterialSlotName.ToString().Replace(TEXT("_shader"), TEXT(""));
		Out.Add(Slot.MaterialSlotName, KeepMaterial(Slot.MaterialInterface, Folder, FString::Printf(TEXT("MI_%s_%s"), *Short, *Suffix), Kept));
	}
	const USkeletalMesh* Body = &*Subsystem->GetBodyEditMesh(InCharacter);
	Out.Add(TEXT("body"), KeepMaterial(Body->GetMaterials()[0].MaterialInterface, Folder, TEXT("MI_body_") + Suffix, Kept));
	return Out;
}
