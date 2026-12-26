#include "HoamatCharacterBaker.h"
#include "HoamatCharacterSkinBaker.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "TextureResource.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionGetMaterialAttributes.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSetMaterialAttributes.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTransform.h"
#include "MaterialDomain.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "Materials/MaterialExpressionUtils.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "MetaHumanFaceTextureSynthesizer.h"
#include "Rendering/SkeletalMeshModel.h"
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

	UMetaHumanCharacterEditorSubsystem* SkinSculptor()
	{
		return GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>();
	}

	/** The preview material of one slot of the sculpted meshes */
	UMaterialInstance* Preview(const USkeletalMesh* Mesh, const TCHAR* Slot)
	{
		for (const FSkeletalMaterial& Material : Mesh->GetMaterials())
		{
			if (!Slot || Material.MaterialSlotName == Slot)
			{
				return CastChecked<UMaterialInstance>(Material.MaterialInterface);
			}
		}
		return nullptr;
	}

	/** Draw what HoamatSkinPart puts into its textures over the finished skin */
	const TCHAR* ColourCode = TEXT(R"(
float4 ink = Texture2DSample(Map, MapSampler, UV);
// ink is under the underwear the skin material paints: red is the top and green the pants on the body,
// blue the top where it reaches onto the head mesh
float3 worn = Texture2DSample(Cover, CoverSampler, UV).rgb;
float shown = 1 - saturate(IsBody > 0.5 ? worn.r * Top + worn.g : worn.b * Top);
// what changes the colour of the skin itself: red is skin without pigment, green a birthmark
float3 pigment = Texture2DSample(Pigment, PigmentSampler, UV).rgb * PigmentOn * shown;
float light = dot(In, float3(0.3, 0.59, 0.11)) / max(Lum, 0.01);
float3 colour = lerp(In, Pale.rgb * clamp(light, 0.65, 1.3), saturate(pigment.r));
colour *= lerp(float3(1, 1, 1), Mark.rgb, saturate(pigment.g));
colour = lerp(colour, colour * ink.a + ink.rgb, On * shown);
// body hair lies over everything: blue says how much, the three sets of strands come one after the other
float2 at = UV * Tiles;
float3 sets = Texture2DSample(Hair, HairSampler, at).rgb * saturate(pigment.b * 3 - float3(0, 1, 2));
float strand = max(sets.r, max(sets.g, sets.b));
// towards the maximum a second, shifted coat lies between the first
float3 more = Texture2DSample(Hair, HairSampler, at * 1.31 + float2(0.37, 0.61)).rgb * saturate(pigment.b * 2.5 - 1.5);
strand = max(strand, max(more.r, max(more.g, more.b)));
// from further away single hairs vanish in the small mips, what is left of them is a darker coat
float far = saturate((length(fwidth(at)) - 0.004) * 45);
colour = lerp(colour, HairColour.rgb, saturate(pigment.b) * lerp(0.07, 0.34, far));
return lerp(colour, HairColour.rgb, saturate(strand * 1.15));
)");

	const TCHAR* RoughnessCode = TEXT(R"(
float height = (Texture2DSample(Map, MapSampler, UV).r - 128.0 / 255.0) * On;
float hair = Texture2DSample(Pigment, PigmentSampler, UV).b * PigmentOn;
return saturate(In - abs(height) * 0.3 + hair * 0.14);
)");

	const TCHAR* NormalCode = TEXT(R"(
float2 texel = float2(1.0 / 1024.0, 0);
float across = Texture2DSample(Map, MapSampler, UV + texel.xy).r - Texture2DSample(Map, MapSampler, UV - texel.xy).r;
float down = Texture2DSample(Map, MapSampler, UV + texel.yx).r - Texture2DSample(Map, MapSampler, UV - texel.yx).r;
float3 slope = float3(-across, -down, 0) * 5.0 * On;
float3 worn = Texture2DSample(Cover, CoverSampler, UV).rgb;
float shown = 1 - saturate(IsBody > 0.5 ? worn.r * Top + worn.g : worn.b * Top);
float much = Texture2DSample(Pigment, PigmentSampler, UV).b * PigmentOn * shown;
if (much > 0)
{
    float3 sets = saturate(much * 3 - float3(0, 1, 2));
    float2 at = UV * Tiles, dx = ddx(at), dy = ddy(at);
    float around[4];
    for (int i = 0; i < 4; ++i)
    {
        float2 step_ = (i < 2 ? float2(1, 0) : float2(0, 1)) * ((i & 1) ? -1.0 : 1.0) / 1024.0;
        float3 strands = Hair.SampleGrad(HairSampler, at + step_, dx, dy).rgb * sets;
        around[i] = max(strands.r, max(strands.g, strands.b));
    }
    slope += float3(around[1] - around[0], around[3] - around[2], 0) * 0.35;
}
return normalize(In + slope);
)");

	/**
	 * One node per property: the engine compiles a node with all its inputs, and the skin's base colour
	 * depends on the normal, which may then not depend on the base colour
	 */
	void AddOverlayNodes(UMaterial* Material)
	{
		const auto Make = [Material](UClass* Class)
		{
			UMaterialExpression* Expression = NewObject<UMaterialExpression>(Material, Class, NAME_None, RF_Transactional);
			Expression->Material = Material;
			Material->GetExpressionCollection().AddExpression(Expression);
			return Expression;
		};
		UMaterialEditorOnlyData* Editor = Material->GetEditorOnlyData();
		check(Material->bUseMaterialAttributes && Editor->MaterialAttributes.Expression);
		UTexture* Black = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/Black.Black"));
		UMaterialExpression* Coordinate = Make(UMaterialExpressionTextureCoordinate::StaticClass());
		const auto Parameter = [&Make, Black](const TCHAR* Name, UMaterialExpression*& Texture, UMaterialExpression*& On)
		{
			auto* Object = CastChecked<UMaterialExpressionTextureObjectParameter>(Make(UMaterialExpressionTextureObjectParameter::StaticClass()));
			Object->ParameterName = Name;
			Object->Texture = Black;
			Object->SamplerType = SAMPLERTYPE_Color;
			auto* Switch = CastChecked<UMaterialExpressionScalarParameter>(Make(UMaterialExpressionScalarParameter::StaticClass()));
			Switch->ParameterName = *(FString(Name) + TEXT("On"));
			Texture = Object;
			On = Switch;
		};
		UMaterialExpression* Ink = nullptr;
		UMaterialExpression* InkOn = nullptr;
		UMaterialExpression* Relief = nullptr;
		UMaterialExpression* ReliefOn = nullptr;
		Parameter(TEXT("HoamatInk"), Ink, InkOn);
		Parameter(TEXT("HoamatRelief"), Relief, ReliefOn);
		UMaterialExpression* Pigment = nullptr;
		UMaterialExpression* PigmentOn = nullptr;
		Parameter(TEXT("HoamatPigment"), Pigment, PigmentOn);

		auto* Get = CastChecked<UMaterialExpressionGetMaterialAttributes>(Make(UMaterialExpressionGetMaterialAttributes::StaticClass()));
		Get->MaterialAttributes.Connect(Editor->MaterialAttributes.OutputIndex, Editor->MaterialAttributes.Expression);
		auto* Set = CastChecked<UMaterialExpressionSetMaterialAttributes>(Make(UMaterialExpressionSetMaterialAttributes::StaticClass()));
		Set->Inputs[0].Connect(Editor->MaterialAttributes.OutputIndex, Editor->MaterialAttributes.Expression);

		const auto Change = [&](EMaterialProperty Property, const TCHAR* Code, ECustomMaterialOutputType Type,
			UMaterialExpression* Map, UMaterialExpression* On)
		{
			Get->AttributeGetTypes.Add(FMaterialAttributeDefinitionMap::GetID(Property));
			Get->Outputs.Add(FExpressionOutput(*FMaterialAttributeDefinitionMap::GetDisplayNameForMaterial(Property, Material).ToString()));
			auto* Custom = CastChecked<UMaterialExpressionCustom>(Make(UMaterialExpressionCustom::StaticClass()));
			Custom->Code = Code;
			Custom->OutputType = Type;
			Custom->Inputs.Reset();
			const auto Input = [Custom](const TCHAR* Name, UMaterialExpression* From, int32 Output)
			{
				FCustomInput& Added = Custom->Inputs.AddDefaulted_GetRef();
				Added.InputName = Name;
				Added.Input.Connect(Output, From);
			};
			// output 0 of the get node passes all attributes on
			Input(TEXT("In"), Get, Get->AttributeGetTypes.Num());
			Input(TEXT("UV"), Coordinate, 0);
			Input(TEXT("Map"), Map, 0);
			Input(TEXT("On"), On, 0);
			Set->AttributeSetTypes.Add(FMaterialAttributeDefinitionMap::GetID(Property));
			Set->Inputs.AddDefaulted_GetRef().Connect(0, Custom);
			return Custom;
		};
		const auto Object = [&Make](const TCHAR* Name, UTexture* Texture)
		{
			auto* Out = CastChecked<UMaterialExpressionTextureObjectParameter>(Make(UMaterialExpressionTextureObjectParameter::StaticClass()));
			Out->ParameterName = Name;
			Out->Texture = Texture;
			Out->SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(Texture);
			return Out;
		};
		const auto Scalar = [&Make](const TCHAR* Name, float Default)
		{
			auto* Out = CastChecked<UMaterialExpressionScalarParameter>(Make(UMaterialExpressionScalarParameter::StaticClass()));
			Out->ParameterName = Name;
			Out->DefaultValue = Default;
			return Out;
		};
		const auto Vector = [&Make](const TCHAR* Name)
		{
			auto* Out = CastChecked<UMaterialExpressionVectorParameter>(Make(UMaterialExpressionVectorParameter::StaticClass()));
			Out->ParameterName = Name;
			Out->DefaultValue = FLinearColor::White;
			return Out;
		};
		UMaterialExpression* Cover = Object(TEXT("HoamatCover"),
			LoadObject<UTexture>(nullptr, TEXT("/MetaHumanCharacter/Textures/Shared/1K/T_Underwear_M.T_Underwear_M")));
		UMaterialExpression* IsBody = Scalar(TEXT("HoamatIsBody"), 0);
		UMaterialExpression* Top = Scalar(TEXT("HoamatTop"), 0);
		UMaterialExpression* Hair = Object(TEXT("HoamatHair"), Black);
		UMaterialExpression* Tiles = Scalar(TEXT("HoamatHairTiles"), 1);
		const auto Extra = [](UMaterialExpressionCustom* To, const TCHAR* Name, UMaterialExpression* From)
		{
			FCustomInput& Input = To->Inputs.AddDefaulted_GetRef();
			Input.InputName = Name;
			Input.Input.Connect(0, From);
		};

		UMaterialExpressionCustom* Colour = Change(MP_BaseColor, ColourCode, CMOT_Float3, Ink, InkOn);
		Extra(Colour, TEXT("Cover"), Cover);
		Extra(Colour, TEXT("IsBody"), IsBody);
		Extra(Colour, TEXT("Top"), Top);
		Extra(Colour, TEXT("Pigment"), Pigment);
		Extra(Colour, TEXT("PigmentOn"), PigmentOn);
		Extra(Colour, TEXT("Lum"), Scalar(TEXT("HoamatLum"), 0.2f));
		Extra(Colour, TEXT("Pale"), Vector(TEXT("HoamatPale")));
		Extra(Colour, TEXT("Mark"), Vector(TEXT("HoamatMark")));
		Extra(Colour, TEXT("Hair"), Hair);
		Extra(Colour, TEXT("Tiles"), Tiles);
		Extra(Colour, TEXT("HairColour"), Vector(TEXT("HoamatHairColour")));
		UMaterialExpressionCustom* Rough = Change(MP_Roughness, RoughnessCode, CMOT_Float1, Relief, ReliefOn);
		Extra(Rough, TEXT("Pigment"), Pigment);
		Extra(Rough, TEXT("PigmentOn"), PigmentOn);
		UMaterialExpressionCustom* Normal = Change(MP_Normal, NormalCode, CMOT_Float3, Relief, ReliefOn);
		Extra(Normal, TEXT("Cover"), Cover);
		Extra(Normal, TEXT("IsBody"), IsBody);
		Extra(Normal, TEXT("Top"), Top);
		Extra(Normal, TEXT("Pigment"), Pigment);
		Extra(Normal, TEXT("PigmentOn"), PigmentOn);
		Extra(Normal, TEXT("Hair"), Hair);
		Extra(Normal, TEXT("Tiles"), Tiles);
		Editor->MaterialAttributes.Connect(0, Set);
	}

	/**
	 * Where each tooth lies along u of the texture space, which both rows of teeth unwrap into: the upper
	 * row above v = 0.2, the lower one below it, gums outside. Read off the MetaHuman teeth mesh.
	 */
	const TCHAR* ToothCode = TEXT(R"(
const float upper[15] = { 0.096, 0.146, 0.21, 0.258, 0.306, 0.364, 0.417, 0.486, 0.561, 0.613, 0.671, 0.727, 0.779, 0.856, 0.896 };
const float lower[15] = { 0.102, 0.163, 0.231, 0.277, 0.336, 0.383, 0.427, 0.47, 0.513, 0.561, 0.619, 0.667, 0.723, 0.795, 0.86 };
bool top = UV.y < 0.2;
int tooth = -1;
float centre = 0, half_ = 1;
for (int i = 0; i < 14; ++i)
{
	float from = top ? upper[i] : lower[i], to = top ? upper[i + 1] : lower[i + 1];
	if (UV.x >= from && UV.x < to)
	{
		tooth = i;
		centre = (from + to) / 2;
		half_ = (to - from) / 2;
	}
}
// 0 in the gums, 1 on the crown
float crown = UV.y > 0.39 || tooth < 0 ? 0 : top ? smoothstep(0.058, 0.074, UV.y) : 1 - smoothstep(0.29, 0.31, UV.y);
float4 exact = UV.y < 0.24 ? Texture2DSampleLevel(Mask, MaskSampler, float2(UV.x, UV.y * 2), 0) : float4(0.5, 0.5, 0.5, 0);
float golden = UV.y < 0.24 ? Texture2DSampleLevel(Mask, MaskSampler, float2(UV.x, UV.y * 2 + 0.5), 0).a : 0;
float gone = Missing > 0.5 ? smoothstep(0.4, 0.6, exact.a) : 0;
)");

	// moves teeth in the space of the mesh, centimetres: x to the own left, y out of the mouth, z up
	const TCHAR* ToothShapeCode = TEXT(R"(
float3 move = 0;
if (crown > 0)
{
	if (top && tooth >= 4 && tooth <= 9)
	{
		float part[6] = { -0.3, -0.6, -1, 1, 0.6, 0.3 };
		move.x = part[tooth - 4] * Gap * 0.5;
	}
	float seed = tooth + (top ? 0 : 17);
	float3 chance = frac(sin(seed * float3(12.9898, 78.233, 39.425)) * 43758.5453) - 0.5;
	// each tooth a little off its place and turned on its own axis
	move += float3(chance.x * 0.12, chance.y * 0.42 + (frac(chance.z * 7.3) - 0.5) * 0.65 * clamp((UV.x - centre) / half_, -1, 1), chance.z * 0.22) * Crooked;
}
// a missing tooth: its crown lies flat over the hole inside its gum line
return move * crown * (1 - gone) + (exact.rgb - 0.5) * 4 * gone;
)");

	// steel of the braces and the gold tooth: red says gold, green steel
	const TCHAR* ToothMetalCode = TEXT(R"(
// in what comes out, gold is positive and gum in the place of a missing tooth negative
float gold = Gold > 0.5 ? smoothstep(0.4, 0.6, golden) : 0;
float steel = 0, shine = 0, shadow = 0;
if (Braces > 0.5 && crown > 0 && tooth >= 2 && tooth <= 11)
{
	float middle = top ? 0.086 : 0.282;
	float2 from = float2(UV.x - centre, UV.y - middle);
	// the bracket: a dark rim round a raised face with a slot for the wire
	float2 box = abs(from) / float2(0.0052, 0.0062);
	float edge = max(box.x, box.y);
	float bracket = 1 - smoothstep(0.9, 1.05, edge);
	float raised = edge < 0.62 ? 0.75 + 0.25 * saturate(-from.y / 0.004) : 0.25;
	raised *= 1 - 0.7 * step(abs(from.y), 0.0016);
	// the wire is round: bright along its upper side
	float across = from.y / 0.0011;
	float wire = 1 - smoothstep(0.85, 1.15, abs(across));
	float roundness = saturate(1 - (across + 0.3) * (across + 0.3));
	steel = max(bracket, wire);
	shine = wire > 0.5 ? 0.1 + 0.9 * roundness : raised;
	// both stand off the tooth and darken it just below
	float2 low = abs(from - float2(0.0008, 0.0022)) / float2(0.0056, 0.0062);
	shadow = max(1 - smoothstep(0.8, 1.25, max(low.x, low.y)), 1 - smoothstep(0.8, 1.6, abs(from.y - 0.0022) / 0.0011)) * (1 - steel);
}
return float4(gold - gone, steel * (1 - gone), shine, shadow * (1 - gone));
)");

	void ReadSurface(const USkeletalMesh* Mesh, const TCHAR* SlotStart, FHoamatSkinSurface& Out);

	/** The mask the teeth material that is being made reads, see MakeTeethMask */
	UTexture2D* TeethMask = nullptr;

	/**
	 * Each row of teeth is one surface with its gums, but the gum line is a sharp hollow edge all round a
	 * tooth: the crown is what can be reached from its tip without crossing that edge. The mask covers the
	 * upper quarter of the texture space twice, one half for each of two teeth, and holds nothing negative.
	 * Upper half: alpha is 1 on the crown of the tooth that can be missing, colour / 0.25 - 2 is the way
	 * that takes each of its points onto a smooth surface spanning its gum line, in the space of the mesh.
	 * Lower half: alpha is 1 on the crown of the tooth that can be gold.
	 */
	UTexture2D* MakeTeethMask(const USkeletalMesh* Face, const FString& Folder)
	{
		FHoamatSkinSurface Teeth;
		ReadSurface(Face, TEXT("teeth"), Teeth);
		// points at the same place are one point
		TArray<int32> Point;
		TArray<FVector3f> Places;
		TMap<FIntVector, int32> Known;
		for (const FVector3f& Position : Teeth.Positions)
		{
			const FIntVector Key(FMath::RoundToInt(Position.X * 1000), FMath::RoundToInt(Position.Y * 1000), FMath::RoundToInt(Position.Z * 1000));
			const int32* Found = Known.Find(Key);
			Point.Add(Found ? *Found : Known.Add(Key, Places.Add(Position)));
		}
		const int32 Count = Teeth.Triangles.Num() / 3;
		TArray<FVector3f> Normals, Centres;
		TArray<FVector2f> Middles;
		TMap<uint64, TArray<int32>> Edges;
		const auto Edge = [](int32 A, int32 B) { return (uint64(FMath::Min(A, B)) << 32) | uint32(FMath::Max(A, B)); };
		double Outward = 0;
		for (int32 T = 0; T < Count; ++T)
		{
			const int32* V = &Teeth.Triangles[T * 3];
			const FVector3f Normal = FVector3f::CrossProduct(Teeth.Positions[V[1]] - Teeth.Positions[V[0]], Teeth.Positions[V[2]] - Teeth.Positions[V[0]]).GetSafeNormal();
			Normals.Add(Normal);
			Outward += FVector3f::DotProduct(Normal, Teeth.Normals[V[0]] + Teeth.Normals[V[1]] + Teeth.Normals[V[2]]);
			Centres.Add((Teeth.Positions[V[0]] + Teeth.Positions[V[1]] + Teeth.Positions[V[2]]) / 3);
			Middles.Add((Teeth.Uvs[V[0]] + Teeth.Uvs[V[1]] + Teeth.Uvs[V[2]]) / 3);
			for (int32 Side = 0; Side < 3; ++Side)
			{
				Edges.FindOrAdd(Edge(Point[V[Side]], Point[V[(Side + 1) % 3]])).Add(T);
			}
		}
		if (Outward < 0)
		{
			for (FVector3f& Normal : Normals) { Normal = -Normal; }
		}

		constexpr int32 Width = 1024, Half = 256, Height = Half * 2;
		TArray<FLinearColor> Texels;
		Texels.Init(FLinearColor(0.5f, 0.5f, 0.5f, 0), Width * Height);
		// the upper lateral incisor and canine of the own left, by their place in the texture
		const struct { float From, To, Code; } Wanted[] = { { 0.561f, 0.613f, 1.f }, { 0.613f, 0.671f, -1.f } };
		for (const auto& Tooth : Wanted)
		{
			int32 Tip = INDEX_NONE;
			for (int32 T = 0; T < Count; ++T)
			{
				if (Middles[T].X > Tooth.From + 0.008f && Middles[T].X < Tooth.To - 0.008f && Middles[T].Y < 0.13f
					&& (Tip == INDEX_NONE || Centres[T].Z < Centres[Tip].Z))
				{
					Tip = T;
				}
			}
			if (Tip == INDEX_NONE)
			{
				UE_LOG(LogTemp, Error, TEXT("CHARACTER teeth: no tooth found at %.3f"), Tooth.From);
				continue;
			}
			TSet<int32> Crown;
			// the gum line is a hollow. On some heads it is so shallow that the fill runs past it: then ask for
			// less of a hollow, and do not leave the column of this tooth in the texture
			for (const float Hollow : { 22.f, 17.f, 12.f, 8.f })
			{
				const bool bColumn = Hollow < 22.f;
				Crown = { Tip };
				TArray<int32> Open = { Tip };
				while (Open.Num())
				{
					const int32 T = Open.Pop();
					for (int32 Side = 0; Side < 3; ++Side)
					{
						for (const int32 Next : Edges[Edge(Point[Teeth.Triangles[T * 3 + Side]], Point[Teeth.Triangles[T * 3 + (Side + 1) % 3]])])
						{
							const bool bHollow = FVector3f::DotProduct(Centres[Next] - Centres[T], Normals[T]) > 0
								&& FVector3f::DotProduct(Normals[T], Normals[Next]) < FMath::Cos(FMath::DegreesToRadians(Hollow));
							const bool bOutside = bColumn && (Middles[Next].X < Tooth.From - 0.004f || Middles[Next].X > Tooth.To + 0.004f);
							if (!bHollow && !bOutside && !Crown.Contains(Next))
							{
								Crown.Add(Next);
								Open.Add(Next);
							}
						}
					}
				}
				if (Crown.Num() <= 500)
				{
					break;
				}
			}
			UE_LOG(LogTemp, Display, TEXT("CHARACTER teeth: crown at %.3f has %d triangles"), Tooth.From, Crown.Num());
			if (Crown.Num() > 500)
			{
				UE_LOG(LogTemp, Error, TEXT("CHARACTER teeth: the crown at %.3f ran past its gum line"), Tooth.From);
				continue;
			}

			// the points of the crown that are not on its gum line settle between their neighbours
			TSet<int32> Ring;
			for (int32 T = 0; T < Count; ++T)
			{
				if (!Crown.Contains(T))
				{
					for (int32 Side = 0; Side < 3; ++Side) { Ring.Add(Point[Teeth.Triangles[T * 3 + Side]]); }
				}
			}
			TMap<int32, TSet<int32>> Neighbours;
			for (const int32 T : Crown)
			{
				for (int32 Side = 0; Side < 3; ++Side)
				{
					const int32 A = Point[Teeth.Triangles[T * 3 + Side]], B = Point[Teeth.Triangles[T * 3 + (Side + 1) % 3]];
					Neighbours.FindOrAdd(A).Add(B);
					Neighbours.FindOrAdd(B).Add(A);
				}
			}
			TArray<FVector3f> Settled = Places;
			for (int32 Round = 0; Round < 600; ++Round)
			{
				for (const TPair<int32, TSet<int32>>& One : Neighbours)
				{
					if (!Ring.Contains(One.Key))
					{
						FVector3f Sum = FVector3f::ZeroVector;
						for (const int32 Other : One.Value) { Sum += Settled[Other]; }
						Settled[One.Key] = Sum / One.Value.Num();
					}
				}
			}

			for (const int32 T : Crown)
			{
				const int32* V = &Teeth.Triangles[T * 3];
				FVector2f P[3];
				FVector3f Move[3];
				for (int32 K = 0; K < 3; ++K)
				{
					P[K] = FVector2f(Teeth.Uvs[V[K]].X * Width, Teeth.Uvs[V[K]].Y * 4 * Half + (Tooth.Code > 0 ? 0 : Half)) - FVector2f(0.5f, 0.5f);
					Move[K] = Tooth.Code > 0 ? Settled[Point[V[K]]] - Places[Point[V[K]]] : FVector3f::ZeroVector;
				}
				const float Area = FVector2f::CrossProduct(P[1] - P[0], P[2] - P[0]);
				if (FMath::Abs(Area) < 1e-6f)
				{
					continue;
				}
				const FVector2f Low = FVector2f::Min(FVector2f::Min(P[0], P[1]), P[2]), High = FVector2f::Max(FVector2f::Max(P[0], P[1]), P[2]);
				for (int32 Y = FMath::Max(FMath::FloorToInt(Low.Y), 0); Y <= FMath::Min(FMath::CeilToInt(High.Y), Height - 1); ++Y)
				{
					for (int32 X = FMath::Max(FMath::FloorToInt(Low.X), 0); X <= FMath::Min(FMath::CeilToInt(High.X), Width - 1); ++X)
					{
						const FVector2f At(X, Y);
						const float A = FVector2f::CrossProduct(P[1] - At, P[2] - At) / Area;
						const float B = FVector2f::CrossProduct(P[2] - At, P[0] - At) / Area;
						if (A >= -0.02f && B >= -0.02f && A + B <= 1.02f)
						{
							const FVector3f Way = Move[0] * A + Move[1] * B + Move[2] * (1 - A - B);
							Texels[Y * Width + X] = FLinearColor(Way.X * 0.25f + 0.5f, Way.Y * 0.25f + 0.5f, Way.Z * 0.25f + 0.5f, 1);
						}
					}
				}
			}
		}
		// one texel wider, so that sampling at the rim does not mix in nothing
		const TArray<FLinearColor> Drawn = Texels;
		for (int32 Y = 1; Y < Height - 1; ++Y)
		{
			for (int32 X = 1; X < Width - 1; ++X)
			{
				const int32 Here = Y * Width + X;
				for (const int32 Step : { -1, 1, -Width, Width })
				{
					if (Drawn[Here].A == 0 && Drawn[Here + Step].A != 0) { Texels[Here] = Drawn[Here + Step]; }
				}
			}
		}

		TArray<FFloat16Color> Pixels;
		for (const FLinearColor& Texel : Texels) { Pixels.Add(FFloat16Color(Texel)); }
		UTexture2D* Mask = NewSkinAsset<UTexture2D>(Folder, TEXT("T_TeethMask"));
		Mask->Source.Init(Width, Height, 1, 1, TSF_RGBA16F, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Mask->SRGB = false;
		Mask->CompressionSettings = TC_HDR;
		Mask->MipGenSettings = TMGS_NoMipmaps;
		Mask->AddressX = TA_Clamp;
		Mask->AddressY = TA_Clamp;
		Mask->PostEditChange();
		return Mask;
	}

	void AddTeethNodes(UMaterial* Material)
	{
		const auto Make = [Material](UClass* Class)
		{
			UMaterialExpression* Expression = NewObject<UMaterialExpression>(Material, Class, NAME_None, RF_Transactional);
			Expression->Material = Material;
			Material->GetExpressionCollection().AddExpression(Expression);
			return Expression;
		};
		UMaterialEditorOnlyData* Editor = Material->GetEditorOnlyData();
		check(Material->bUseMaterialAttributes && Editor->MaterialAttributes.Expression);
		UMaterialExpression* Coordinate = Make(UMaterialExpressionTextureCoordinate::StaticClass());
		auto* Get = CastChecked<UMaterialExpressionGetMaterialAttributes>(Make(UMaterialExpressionGetMaterialAttributes::StaticClass()));
		Get->MaterialAttributes.Connect(Editor->MaterialAttributes.OutputIndex, Editor->MaterialAttributes.Expression);
		auto* Set = CastChecked<UMaterialExpressionSetMaterialAttributes>(Make(UMaterialExpressionSetMaterialAttributes::StaticClass()));
		Set->Inputs[0].Connect(Editor->MaterialAttributes.OutputIndex, Editor->MaterialAttributes.Expression);

		const auto Custom = [&Make, Coordinate](const FString& Code, ECustomMaterialOutputType Type, std::initializer_list<const TCHAR*> Settings)
		{
			auto* Out = CastChecked<UMaterialExpressionCustom>(Make(UMaterialExpressionCustom::StaticClass()));
			Out->Code = Code;
			Out->OutputType = Type;
			Out->Inputs.Reset();
			FCustomInput& UV = Out->Inputs.AddDefaulted_GetRef();
			UV.InputName = TEXT("UV");
			UV.Input.Connect(0, Coordinate);
			for (const TCHAR* Name : Settings)
			{
				auto* Value = CastChecked<UMaterialExpressionScalarParameter>(Make(UMaterialExpressionScalarParameter::StaticClass()));
				Value->ParameterName = *(FString(TEXT("Hoamat")) + Name);
				FCustomInput& Input = Out->Inputs.AddDefaulted_GetRef();
				Input.InputName = Name;
				Input.Input.Connect(0, Value);
			}
			return Out;
		};
		// the code of a tooth reads the mask
		auto* Mask = CastChecked<UMaterialExpressionTextureObjectParameter>(Make(UMaterialExpressionTextureObjectParameter::StaticClass()));
		Mask->ParameterName = TEXT("HoamatTeethMask");
		Mask->Texture = TeethMask;
		Mask->SamplerType = SAMPLERTYPE_LinearColor;
		const auto Read = [Material, Get](EMaterialProperty Property)
		{
			Get->AttributeGetTypes.Add(FMaterialAttributeDefinitionMap::GetID(Property));
			Get->Outputs.Add(FExpressionOutput(*FMaterialAttributeDefinitionMap::GetDisplayNameForMaterial(Property, Material).ToString()));
			return Get->AttributeGetTypes.Num();
		};
		const auto Write = [Set](EMaterialProperty Property, UMaterialExpression* From)
		{
			Set->AttributeSetTypes.Add(FMaterialAttributeDefinitionMap::GetID(Property));
			Set->Inputs.AddDefaulted_GetRef().Connect(0, From);
		};
		const auto Add = [](UMaterialExpressionCustom* To, const TCHAR* Name, UMaterialExpression* From, int32 Output)
		{
			FCustomInput& Input = To->Inputs.AddDefaulted_GetRef();
			Input.InputName = Name;
			Input.Input.Connect(Output, From);
		};

		UMaterialExpressionCustom* Metal = Custom(FString(ToothCode) + ToothMetalCode, CMOT_Float4, { TEXT("Gold"), TEXT("Braces"), TEXT("Missing") });
		const TPair<EMaterialProperty, const TCHAR*> Changes[] = {
			{ MP_BaseColor, TEXT("float light = saturate(dot(In, float3(0.3, 0.59, 0.11)) * 2);\n"
				"float3 colour = lerp(In, float3(0.86, 0.68, 0.34) * (0.6 + 0.4 * light), saturate(Metal.x));\n"
				"colour = lerp(colour, float3(0.36, 0.11, 0.11), saturate(-Metal.x));\n"
				"colour *= 1 - 0.55 * Metal.w;\n"
				"return lerp(colour, float3(0.5, 0.52, 0.55) * (0.12 + 0.88 * Metal.z * Metal.z), Metal.y);") },
			{ MP_Metallic, TEXT("return max(In, max(Metal.x, Metal.y));") },
			{ MP_Roughness, TEXT("return lerp(lerp(lerp(In, 0.27, saturate(Metal.x)), 0.33, saturate(-Metal.x)), 0.24, Metal.y);") },
			// no light shines through gold
			{ MP_Opacity, TEXT("return In * (1 - saturate(Metal.x));") } };
		for (const TPair<EMaterialProperty, const TCHAR*>& Change : Changes)
		{
			UMaterialExpressionCustom* Node = Custom(Change.Value, Change.Key == MP_BaseColor ? CMOT_Float3 : CMOT_Float1, {});
			Add(Node, TEXT("In"), Get, Read(Change.Key));
			Add(Node, TEXT("Metal"), Metal, 0);
			Write(Change.Key, Node);
		}

		Add(Metal, TEXT("Mask"), Mask, 0);
		UMaterialExpressionCustom* Shape = Custom(FString(ToothCode) + ToothShapeCode, CMOT_Float3,
			{ TEXT("Gap"), TEXT("Crooked"), TEXT("Missing") });
		Add(Shape, TEXT("Mask"), Mask, 0);
		auto* World = CastChecked<UMaterialExpressionTransform>(Make(UMaterialExpressionTransform::StaticClass()));
		World->TransformSourceType = TRANSFORMSOURCE_Local;
		World->TransformType = TRANSFORM_World;
		World->Input.Connect(0, Shape);
		UMaterialExpressionCustom* Offset = Custom(TEXT("return In + Move;"), CMOT_Float3, {});
		Add(Offset, TEXT("In"), Get, Read(MP_WorldPositionOffset));
		Add(Offset, TEXT("Move"), World, 0);
		Write(MP_WorldPositionOffset, Offset);
		Editor->MaterialAttributes.Connect(0, Set);
	}

	/** A copy of a material and of all its parents, with the overlay in the base material */
	UMaterialInterface* Overlaid(UMaterialInterface* Source, const FString& Folder, void (*AddNodes)(UMaterial*))
	{
		const FString Name = Source->GetName() + TEXT("_Hoamat");
		if (UMaterialInterface* Done = FindObject<UMaterialInterface>(nullptr, *(Folder / Name + TEXT(".") + Name)))
		{
			return Done;
		}
		UMaterialInterface* Parent = nullptr;
		if (UMaterialInstance* Instance = Cast<UMaterialInstance>(Source))
		{
			Parent = Overlaid(Instance->Parent, Folder, AddNodes);
		}
		UPackage* Package = CreatePackage(*(Folder / Name));
		UMaterialInterface* Copy = DuplicateObject<UMaterialInterface>(Source, Package, *Name);
		Copy->SetFlags(RF_Public | RF_Standalone);
		if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Copy))
		{
			Instance->SetParentEditorOnly(Parent);
		}
		else
		{
			AddNodes(CastChecked<UMaterial>(Copy));
		}
		Copy->PostEditChange();
		FAssetRegistryModule::AssetCreated(Copy);
		Package->MarkPackageDirty();
		return Copy;
	}

	void ReadSurface(const USkeletalMesh* Mesh, const TCHAR* SlotStart, FHoamatSkinSurface& Out)
	{
		Out = FHoamatSkinSurface();
		const FSkeletalMeshLODModel& Model = Mesh->GetImportedModel()->LODModels[0];
		FBox2f Uvs(ForceInit);
		for (const FSkelMeshSection& Section : Model.Sections)
		{
			const FString Slot = Mesh->GetMaterials()[Section.MaterialIndex].MaterialSlotName.ToString();
			if (SlotStart && !Slot.StartsWith(SlotStart))
			{
				continue;
			}
			const int32 Base = Out.Positions.Num();
			for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
			{
				Out.Positions.Add(Vertex.Position);
				Out.Normals.Add(FVector3f(Vertex.TangentZ));
				Out.Uvs.Add(Vertex.UVs[0]);
				Uvs += Vertex.UVs[0];
			}
			for (uint32 Index = Section.BaseIndex; Index < Section.BaseIndex + Section.NumTriangles * 3; ++Index)
			{
				Out.Triangles.Add(Base + Model.IndexBuffer[Index] - Section.BaseVertexIndex);
			}
		}
		// the body keeps its texture space in another tile than the first
		const FVector2f Tile(FMath::FloorToFloat(Uvs.Min.X), FMath::FloorToFloat(Uvs.Min.Y));
		for (FVector2f& Uv : Out.Uvs)
		{
			Uv -= Tile;
		}
		double Area = 0, UvArea = 0;
		FBox3f Bounds(Out.Positions);
		for (int32 First = 0; First + 2 < Out.Triangles.Num(); First += 3)
		{
			const int32 A = Out.Triangles[First], B = Out.Triangles[First + 1], C = Out.Triangles[First + 2];
			Area += FVector3f::CrossProduct(Out.Positions[B] - Out.Positions[A], Out.Positions[C] - Out.Positions[A]).Size() / 2;
			const FVector2f U = Out.Uvs[B] - Out.Uvs[A], V = Out.Uvs[C] - Out.Uvs[A];
			UvArea += FMath::Abs(U.X * V.Y - U.Y * V.X) / 2;
		}
		UE_LOG(LogTemp, Display, TEXT("CHARACTER surface %s: %d triangles, z %.0f..%.0f, uv %.3f,%.3f..%.3f,%.3f, %.0f cm2, %.1f cm per uv unit"),
			*Mesh->GetName(), Out.Triangles.Num() / 3, Bounds.Min.Z, Bounds.Max.Z, Uvs.Min.X, Uvs.Min.Y, Uvs.Max.X, Uvs.Max.Y,
			Area, FMath::Sqrt(Area / FMath::Max(UvArea, 1e-6)));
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

void UHoamatSkinBaker::Describe(UMetaHumanCharacter* Character)
{
	for (int32 V = 0; V <= 4; ++V)
	{
		FString Line;
		for (int32 U = 0; U <= 4; ++U)
		{
			const FColor Tone = SkinSculptor()->GetSkinTone(FVector2f(U / 4.f, V / 4.f)).ToFColor(false);
			Line += FString::Printf(TEXT("u%.2f %d,%d,%d  "), U / 4.f, Tone.R, Tone.G, Tone.B);
		}
		UE_LOG(LogTemp, Display, TEXT("CHARACTER tone v%.2f: %s"), V / 4.f, *Line);
	}
	const FMetaHumanFaceTextureAttributeMap& Map = SkinSculptor()->GetFaceTextureAttributeMap();
	UE_LOG(LogTemp, Display, TEXT("CHARACTER face textures: %d"), SkinSculptor()->GetMaxHighFrequencyIndex());
	for (int32 Attribute = 0; Attribute < Map.NumAttributes(); ++Attribute)
	{
		FString Values;
		for (const int32 Value : Map.GetAttributeValues(Attribute))
		{
			Values.AppendInt(Value);
		}
		UE_LOG(LogTemp, Display, TEXT("CHARACTER attribute %s (%s): %s"), *Map.GetAttributeName(Attribute),
			*FString::Join(Map.GetAttributeValueNames(Attribute), TEXT("|")), *Values);
	}
}

FHoamatSkinTone UHoamatSkinBaker::ReadTone(UMetaHumanCharacter* Character, float At, float U)
{
	FHoamatSkinTone Out;
	Out.At = At;
	const UMaterialInstance* Body = Preview(&*SkinSculptor()->GetBodyEditMesh(Character), nullptr);
	const UMaterialInstance* Head = Preview(&*SkinSculptor()->GetFaceEditMesh(Character), TEXT("head_shader_shader"));
	const TCHAR* Channels[] = { TEXT("r"), TEXT("g"), TEXT("b") };
	for (int32 Channel = 0; Channel < 3; ++Channel)
	{
		float Bias = 0, Gain = 0;
		Body->GetScalarParameterValue(*FString::Printf(TEXT("%sbias"), Channels[Channel]), Bias);
		Body->GetScalarParameterValue(*FString::Printf(TEXT("%sgain"), Channels[Channel]), Gain);
		Out.Bias[Channel] = Bias;
		Out.Gain[Channel] = Gain;
	}
	UTexture* BodyColour = nullptr;
	UTexture* ChestColour = nullptr;
	Body->GetTextureParameterValue(TEXT("Basecolor"), BodyColour);
	Head->GetTextureParameterValue(TEXT("Color_CHEST"), ChestColour);
	Out.BodyColour = Cast<UTexture2D>(BodyColour);
	Out.ChestColour = Cast<UTexture2D>(ChestColour);
	// the model gives colours as they are shown on a screen
	const auto Tone = [U](float V)
	{
		const FLinearColor Shown = SkinSculptor()->GetSkinTone(FVector2f(U, V));
		return FLinearColor(FMath::Pow(Shown.R, 2.2f), FMath::Pow(Shown.G, 2.2f), FMath::Pow(Shown.B, 2.2f));
	};
	Out.Colour = Tone(0.5f);
	const FLinearColor Warm = Tone(0), Cool = Tone(1);
	Out.Warm = FLinearColor(Warm.R / Out.Colour.R, Warm.G / Out.Colour.G, Warm.B / Out.Colour.B);
	Out.Cool = FLinearColor(Cool.R / Out.Colour.R, Cool.G / Out.Colour.G, Cool.B / Out.Colour.B);
	UE_LOG(LogTemp, Display, TEXT("CHARACTER tone %.2f: bias %s gain %s body %s chest %s"), At, *Out.Bias.ToString(), *Out.Gain.ToString(),
		*GetNameSafe(BodyColour), *GetNameSafe(ChestColour));
	return Out;
}

TMap<FName, UTexture2D*> UHoamatSkinBaker::SaveFaceMaps(UMetaHumanCharacter* Character, const FString& Folder, bool bColour)
{
	const UMaterialInstance* Head = Preview(&*SkinSculptor()->GetFaceEditMesh(Character), TEXT("head_shader_shader"));
	TArray<FName> Names;
	if (bColour)
	{
		Names = { TEXT("Basecolor") };
	}
	else
	{
		// the local synthesis has no wrinkle maps of its own, age is drawn by the game instead
		Names = { TEXT("Normal"), TEXT("Cavity") };
	}
	TMap<FName, UTexture2D*> Out;
	TMap<UTexture*, UTexture*> Kept;
	for (const FName Name : Names)
	{
		UTexture* Texture = nullptr;
		if (!Head->GetTextureParameterValue(Name, Texture) || !Texture)
		{
			UE_LOG(LogTemp, Warning, TEXT("CHARACTER no face map %s"), *Name.ToString());
			continue;
		}
		const FString AssetName = TEXT("T_") + ObjectTools::SanitizeObjectName(Name.ToString().Replace(TEXT(" "), TEXT("")));
		if (UTexture2D* Saved = Cast<UTexture2D>(Keep(Texture, Folder, AssetName, Kept)))
		{
			Out.Add(Name, Saved);
		}
	}
	return Out;
}

void UHoamatSkinBaker::AddOverlay(UMaterialInstanceConstant* Material, const FString& Folder)
{
	Material->SetParentEditorOnly(Overlaid(Material->Parent, Folder, AddOverlayNodes));
	Material->PostEditChange();
	Material->MarkPackageDirty();
}

void UHoamatSkinBaker::AddTeeth(UMaterialInstanceConstant* Material, const USkeletalMesh* Face, const FString& Folder)
{
	TeethMask = MakeTeethMask(Face, Folder);
	Material->SetParentEditorOnly(Overlaid(Material->Parent, Folder, AddTeethNodes));
	Material->PostEditChange();
	Material->MarkPackageDirty();
}

void UHoamatSkinBaker::SaveSurfaces(UHoamatSkinData* Data, USkeletalMesh* Face, USkeletalMesh* Body)
{
	ReadSurface(Face, TEXT("head_"), Data->Head);
	ReadSurface(Body, nullptr, Data->Body);
	Data->MarkPackageDirty();
}
