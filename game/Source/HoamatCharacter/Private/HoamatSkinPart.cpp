#include "HoamatSkinPart.h"

#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GroomComponent.h"
#include "HoamatCharacter.h"
#include "HoamatSkinData.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

namespace
{
	/** Sizes of the own textures, in pixels */
	constexpr int32 FaceSize = 1024;
	constexpr int32 BodySize = 2048;
	constexpr int32 MaskSize = 2048;
	constexpr int32 HeadInkSize = 2048;
	constexpr int32 ReliefSize = 1024;
	constexpr int32 PigmentSize = 1024;

	const FName SkinNpc = TEXT("npc");

	/** Whatever is drawn once must have all its pixels first, not the stand-in shown while they are loaded */
	void Ready(UTexture* Texture)
	{
#if WITH_EDITOR
		FTextureCompilingManager::Get().FinishCompilation({ Texture });
#endif
		if (UTexture2D* Streamed = Cast<UTexture2D>(Texture))
		{
			Streamed->SetForceMipLevelsToBeResident(30);
			Streamed->WaitForStreaming();
		}
	}

	uint32 Hash(std::initializer_list<float> Values)
	{
		uint32 Out = 1;
		for (const float Value : Values)
		{
			Out = HashCombine(Out, GetTypeHash(Value));
		}
		return Out;
	}

	uint32 Hash(const FLinearColor& Colour)
	{
		return Hash({ Colour.R, Colour.G, Colour.B });
	}

	FVector ReadVector(const FJsonObject& From, const TCHAR* Field, const FVector& Otherwise)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!From.TryGetArrayField(Field, List) || List->Num() < 2)
		{
			return Otherwise;
		}
		return FVector((*List)[0]->AsNumber(), (*List)[1]->AsNumber(), List->Num() > 2 ? (*List)[2]->AsNumber() : 0);
	}

	double ReadNumber(const FJsonObject& From, const TCHAR* Field, double Otherwise)
	{
		double Out = Otherwise;
		From.TryGetNumberField(Field, Out);
		return Out;
	}

	/** A tattoo zone of tattoos.json as a projection, moved by the sliders from -1 to 1. Returns the widest a picture gets. */
	bool Zone(const FHoamatSkinAnchors& Anchors, FName Id, float X, float Y, FHoamatProjection& Out, float& Width)
	{
		const TSharedPtr<FJsonObject> Zone = HoamatSkinStamp::Option(TEXT("tattoos.json"), TEXT("tattoos_1_zone"), Id);
		if (!Zone)
		{
			return false;
		}
		const FVector Bone = Anchors.Bones.FindRef(*Zone->GetStringField(TEXT("bone")));
		FString To;
		bool bHand = false;
		Zone->TryGetBoolField(TEXT("back_of_hand"), bHand);
		if (bHand)
		{
			const bool bLeft = Id.ToString().EndsWith(TEXT("_l"));
			const TCHAR* Suffix = bLeft ? TEXT("_l") : TEXT("_r");
			const FVector Middle = Anchors.Bones.FindRef(*Zone->GetStringField(TEXT("to")));
			const FVector Fingers = (Middle - Bone).GetSafeNormal();
			const FVector Across = Anchors.Bones.FindRef(*(FString(TEXT("pinky_01")) + Suffix))
				- Anchors.Bones.FindRef(*(FString(TEXT("index_01")) + Suffix));
			FVector Back = FVector::CrossProduct(Fingers, Across).GetSafeNormal();
			// the back of a hanging hand looks away from the body
			Back = Back.X * (bLeft ? 1 : -1) < 0 ? -Back : Back;
			Width = ReadNumber(*Zone, TEXT("width"), 8);
			const FVector Centre = FMath::Lerp(Bone, Middle, ReadNumber(*Zone, TEXT("along"), 0.75) + Y * -0.4)
				+ Across.GetSafeNormal() * X * 3;
			Out = FHoamatProjection::Flat(Centre, Back, FVector2D(Width), 0, ReadNumber(*Zone, TEXT("depth"), 4));
			Out.Down = Fingers;
			return true;
		}
		if (Zone->TryGetStringField(TEXT("to"), To))
		{
			const FVector End = Anchors.Bones.FindRef(*To);
			const FVector Span = ReadVector(*Zone, TEXT("span"), FVector(0.1, 0.9, 0));
			Out.bTube = true;
			Out.Down = (End - Bone).GetSafeNormal();
			Out.Front = ReadVector(*Zone, TEXT("front"), FVector(0, 1, 0));
			Out.Origin = FMath::Lerp(Bone, End, FMath::Lerp(Span.X, Span.Y, Y * -0.5 + 0.5));
			// a neck is read from the head down
			if (Out.Down.Z > 0)
			{
				Out.Down = -Out.Down;
				Out.Origin = FMath::Lerp(Bone, End, FMath::Lerp(Span.X, Span.Y, Y * 0.5 + 0.5));
			}
			Out.Radius = ReadNumber(*Zone, TEXT("radius"), 5);
			Out.Reach = ReadNumber(*Zone, TEXT("reach"), 9);
			Out.Angle = X * UE_PI;
			Width = Out.Radius * 3.2f;
			return true;
		}
		const FVector Normal = ReadVector(*Zone, TEXT("normal"), FVector(0, 1, 0));
		Width = ReadNumber(*Zone, TEXT("width"), 30);
		const FVector Right = FVector::CrossProduct(FVector(0, 0, -1), Normal);
		const FVector Centre = Bone + ReadVector(*Zone, TEXT("offset"), FVector::ZeroVector) + Right * X * Width / 2 + FVector(0, 0, Y * Width / 2);
		Out = FHoamatProjection::Flat(Centre, Normal, FVector2D(Width), 0, ReadNumber(*Zone, TEXT("depth"), 12));
		return true;
	}

	/** A place on the face in eye distances from between the eyes, x to the own left and y down */
	FHoamatProjection OnFace(const FHoamatSkinAnchors& Anchors, double X, double Y, double Width, double Height, float Turn)
	{
		const FVector Centre = Anchors.Face + FVector(X, 0, -Y) * Anchors.EyeDistance;
		FHoamatProjection Out = FHoamatProjection::Flat(Centre, FVector(FMath::Clamp(X * 0.55, -0.7, 0.7), 1, 0),
			FVector2D(Width, Height) * Anchors.EyeDistance, Turn, 7);
		Out.Facing = -0.05f;
		return Out;
	}

	/** Round the head, for what reaches to the ears */
	FHoamatProjection RoundHead(const FHoamatSkinAnchors& Anchors, double Y, double Width, double Height)
	{
		FHoamatProjection Out;
		Out.bTube = true;
		Out.Origin = Anchors.Face + FVector(0, -6.5, 0) - FVector(0, 0, Y * Anchors.EyeDistance);
		Out.Radius = 7.5f;
		Out.Reach = 14;
		Out.Size = FVector2D(Width, Height) * Anchors.EyeDistance;
		return Out;
	}
}

void UHoamatSkinPart::Build(AHoamatCharacter& Character)
{
	// it reads the old data
	Projected.Wait();
	Projected = {};
	Stamp = nullptr;
	Data = Character.GetData() ? Character.GetData()->SkinData.Get() : nullptr;
	Head.Reset();
	Body = EyeLeft = EyeRight = Teeth = nullptr;
	Done.Reset();
	Loaded.Reset();
	Targets.Reset();
	Loading.Reset();
	bTextureWaits = false;
	Used.Reset();
	Next.Reset();
	Drawing.Reset();
	bNext = bDrawing = bToneWaits = false;
	Shown = -1;
	if (!Data)
	{
		UE_LOG(LogTemp, Error, TEXT("HoamatCharacter without skin data"));
		return;
	}
	USkeletalMeshComponent* Face = Character.GetFace();
	const TArray<FName> Slots = Face->GetMaterialSlotNames();
	for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
	{
		const TObjectPtr<UMaterialInterface>* Material = Data->FaceMaterials.Find(Slots[Slot]);
		if (!Material)
		{
			continue;
		}
		const FString Name = Slots[Slot].ToString();
		const bool bHead = Name.StartsWith(TEXT("head"));
		const bool bEyeLeft = Name.StartsWith(TEXT("eyeLeft"));
		const bool bEyeRight = Name.StartsWith(TEXT("eyeRight"));
		const bool bTeeth = Name.StartsWith(TEXT("teeth"));
		if (!bHead && !bEyeLeft && !bEyeRight && !bTeeth)
		{
			Face->SetMaterial(Slot, *Material);
			continue;
		}
		UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(*Material, this);
		Face->SetMaterial(Slot, Instance);
		if (bHead) { Head.Add(Instance); }
		if (bEyeLeft) { EyeLeft = Instance; }
		if (bEyeRight) { EyeRight = Instance; }
		if (bTeeth) { Teeth = Instance; }
	}
	Body = UMaterialInstanceDynamic::Create(Data->BodyMaterial, this);
	for (int32 Slot = 0; Slot < Character.GetBody()->GetNumMaterials(); ++Slot)
	{
		Character.GetBody()->SetMaterial(Slot, Body);
	}
	// what the overlay needs to leave the underwear alone
	float Top = 0;
	Body->GetScalarParameterValue(TEXT("Show Top Underwear"), Top);
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Material->SetScalarParameterValue(TEXT("HoamatTop"), Top);
	}
	Body->SetScalarParameterValue(TEXT("HoamatTop"), Top);
	Body->SetScalarParameterValue(TEXT("HoamatIsBody"), 1);
	// the strands repeat every 8 cm: head and body have 47 and 142 cm per unit of texture space
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Material->SetScalarParameterValue(TEXT("HoamatHairTiles"), 5.8f);
	}
	Body->SetScalarParameterValue(TEXT("HoamatHairTiles"), 17.7f);
	Anchors.Read(Character.GetBody()->GetSkeletalMeshAsset(), Face->GetSkeletalMeshAsset());
}

void UHoamatSkinPart::Apply(AHoamatCharacter& Character, const FHoamatLook& Look)
{
	if (!Data || !Body || !Data->Tones.Num() || !Data->Faces.Num())
	{
		return;
	}
	const bool bCheap = Character.GetChoice(TEXT("skin_detail")) == SkinNpc;
	Tone(Character, bCheap);
	Surface(Character);
	Eyes(Character);
	Makeup(Character, bCheap);
	Layers(Character, Look, bCheap);
	// a new body shows up complete
	if (Shown < 0)
	{
		Draw(Character, TNumericLimits<double>::Max());
	}
}

bool UHoamatSkinPart::Changed(FName Group, uint32 Value)
{
	uint32* Last = Done.Find(Group);
	if (Last && *Last == Value)
	{
		return false;
	}
	Done.Add(Group, Value);
	return true;
}

bool UHoamatSkinPart::Arrived(UTexture* Wanted)
{
	if (!Wanted)
	{
		return true;
	}
#if WITH_EDITOR
	if (Wanted->IsCompiling())
	{
		return false;
	}
#endif
	UTexture2D* Streamed = Cast<UTexture2D>(Wanted);
	if (!Streamed)
	{
		return true;
	}
	Streamed->SetForceMipLevelsToBeResident(30);
	// right after asking, nothing may be on its way yet and the small mips would be drawn
	return !Streamed->HasPendingInitOrStreaming() && Streamed->IsFullyStreamedIn();
}

void UHoamatSkinPart::Tick(AHoamatCharacter& Character, float DeltaSeconds)
{
	if (!Data || !Body)
	{
		return;
	}
	if (bToneWaits)
	{
		Tone(Character, Character.GetChoice(TEXT("skin_detail")) == SkinNpc);
	}
	if (bTextureWaits)
	{
		// whoever finds its textures missing again says so
		bTextureWaits = false;
		const bool bCheap = Character.GetChoice(TEXT("skin_detail")) == SkinNpc;
		Surface(Character);
		Eyes(Character);
		Makeup(Character, bCheap);
		Layers(Character, Character.GetLook(), bCheap);
	}
	if (bNext || bDrawing)
	{
		Idle = 0;
		Draw(Character, 1.5);
	}
	else if ((Idle += DeltaSeconds) > 5)
	{
		// the second set of textures is only needed while the look changes
		for (auto It = Targets.CreateIterator(); It; ++It)
		{
			if (It.Key().GetNumber() == NAME_EXTERNAL_TO_INTERNAL(1 - Shown))
			{
				It.RemoveCurrent();
			}
		}
	}
}

void UHoamatSkinPart::BeginDestroy()
{
	Projected.Wait();
	Super::BeginDestroy();
}

UTexture2D* UHoamatSkinPart::Load(const TSoftObjectPtr<UTexture2D>& Soft)
{
	return Soft.IsNull() ? nullptr : Soft.LoadSynchronous();
}

UTexture2D* UHoamatSkinPart::Texture(FName Name)
{
	if (const TObjectPtr<UTexture2D>* Found = Loaded.Find(Name))
	{
		return *Found;
	}
	const TSoftObjectPtr<UTexture2D> Soft = Data->Textures.FindRef(Name);
	// a new body shows up complete, later nothing may hold up a frame
	if (Shown >= 0 && !Soft.IsNull() && !Soft.Get())
	{
		TSharedPtr<FStreamableHandle>& Handle = Loading.FindOrAdd(Name);
		if (!Handle)
		{
			Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Soft.ToSoftObjectPath());
		}
		if (Handle && Handle->IsLoadingInProgress())
		{
			bTextureWaits = true;
			return nullptr;
		}
	}
	UTexture2D* Out = Load(Soft);
	Loading.Remove(Name);
	if (!Out)
	{
		UE_LOG(LogTemp, Error, TEXT("Character skin: no texture %s"), *Name.ToString());
	}
	Loaded.Add(Name, Out);
	return Out;
}

bool UHoamatSkinPart::Have(FName Name)
{
	Texture(Name);
	return Loaded.Contains(Name);
}

UTextureRenderTarget2D* UHoamatSkinPart::Target(UObject* World, FName Name, int32 Size, bool bColour)
{
	TObjectPtr<UTextureRenderTarget2D>& Out = Targets.FindOrAdd(Name);
	if (!Out)
	{
		Out = NewObject<UTextureRenderTarget2D>(this);
		Out->RenderTargetFormat = bColour ? RTF_RGBA8_SRGB : RTF_RGBA8;
		Out->bAutoGenerateMips = true;
		// the body samples its second tile of texture space
		Out->AddressX = Out->AddressY = TA_Wrap;
		Out->ClearColor = FLinearColor(0, 0, 0, 1);
		Out->InitAutoFormat(Size, Size);
		Out->UpdateResourceImmediate(true);
	}
	return Out;
}

UTexture* UHoamatSkinPart::Blend(UObject* World, FName Name, UTexture* A, UTexture* B, float Alpha)
{
	if (A == B || Alpha < 0.01f)
	{
		return A;
	}
	if (Alpha > 0.99f)
	{
		return B;
	}
	Ready(A);
	const int32 Size = FMath::Max(A->GetSurfaceWidth(), 512.f);
	UTextureRenderTarget2D* Out = Target(World, Name, Size, true);
	UMaterialInstanceDynamic* Tool = UMaterialInstanceDynamic::Create(Data->Tools.FindRef(TEXT("blend")), this);
	Tool->SetTextureParameterValue(TEXT("A"), A);
	Tool->SetTextureParameterValue(TEXT("B"), B);
	Tool->SetScalarParameterValue(TEXT("Alpha"), Alpha);
	Ready(B);
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, Out, Tool);
	return Out;
}

void UHoamatSkinPart::Around(const AHoamatCharacter& Character, int32& A, int32& B, float& Alpha) const
{
	const float At = FMath::Clamp(Character.GetSlider(TEXT("skin_tone")), 0.f, 1.f);
	A = 0;
	while (A + 2 < Data->Tones.Num() && Data->Tones[A + 1].At <= At)
	{
		++A;
	}
	B = FMath::Min(A + 1, Data->Tones.Num() - 1);
	Alpha = B > A ? FMath::Clamp((At - Data->Tones[A].At) / (Data->Tones[B].At - Data->Tones[A].At), 0.f, 1.f) : 0;
}

FLinearColor UHoamatSkinPart::SkinColour(const AHoamatCharacter& Character) const
{
	int32 A, B;
	float Alpha;
	Around(Character, A, B, Alpha);
	return FMath::Lerp(Data->Tones[A].Colour, Data->Tones[B].Colour, Alpha);
}

void UHoamatSkinPart::Scalar(FName Parameter, float Value)
{
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Material->SetScalarParameterValue(Parameter, Value);
	}
	Body->SetScalarParameterValue(Parameter, Value);
}

void UHoamatSkinPart::Vector(FName Parameter, const FLinearColor& Value)
{
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Material->SetVectorParameterValue(Parameter, Value);
	}
	Body->SetVectorParameterValue(Parameter, Value);
}

/** A texture of the head materials only, the body has other maps under the same names */
void UHoamatSkinPart::Map(FName Parameter, UTexture* Value)
{
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Material->SetTextureParameterValue(Parameter, Value);
	}
}

int32 UHoamatSkinPart::FaceVariant(const AHoamatCharacter& Character) const
{
	FString Choice = Character.GetChoice(TEXT("skin_face")).ToString();
	Choice.RemoveFromStart(TEXT("face"));
	return FMath::Clamp(FCString::Atoi(*Choice) - 1, 0, Data->Faces.Num() - 1);
}

/** Tone, undertone and face texture: the same values on head and body, so that there is no seam */
void UHoamatSkinPart::Tone(AHoamatCharacter& Character, bool bCheap)
{
	int32 A, B;
	float Alpha;
	Around(Character, A, B, Alpha);
	if (bCheap)
	{
		A = B = Alpha < 0.5f ? A : B;
		Alpha = 0;
	}
	const float Undertone = FMath::Clamp(Character.GetSlider(TEXT("skin_undertone")), -1.f, 1.f);
	const int32 Variant = FaceVariant(Character);
	// ask for every tone of this face at once, so that pulling the slider finds them there
	const FHoamatFaceVariant& Face = Data->Faces[Variant];
	if (Changed(TEXT("face"), GetTypeHash(Variant)))
	{
		TArray<FSoftObjectPath> Wanted;
		for (const TSoftObjectPtr<UTexture2D>& Soft : Face.Colours)
		{
			Wanted.Add(Soft.ToSoftObjectPath());
		}
		for (const TPair<FName, TSoftObjectPtr<UTexture2D>>& Pair : Face.Maps)
		{
			Wanted.Add(Pair.Value.ToSoftObjectPath());
		}
		Wanted.RemoveAll([](const FSoftObjectPath& Path) { return Path.IsNull(); });
		Faces = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Wanted));
	}
	// keep the old skin until the new one can be shown, except on a new body
	if (Shown >= 0)
	{
		bool bHere = !Faces || !Faces->IsLoadingInProgress();
		if (bHere)
		{
			for (const int32 Tone : { A, B })
			{
				bHere &= Arrived(Face.Colours[Tone].Get()) & Arrived(Data->Tones[Tone].ChestColour) & Arrived(Data->Tones[Tone].BodyColour);
			}
		}
		bToneWaits = !bHere;
		if (bToneWaits)
		{
			return;
		}
	}
	if (!Changed(TEXT("tone"), Hash({ float(A), float(B), Alpha, Undertone, float(Variant) })))
	{
		return;
	}
	const FHoamatSkinTone& From = Data->Tones[A];
	const FHoamatSkinTone& To = Data->Tones[B];
	const FVector Bias = FMath::Lerp(From.Bias, To.Bias, Alpha);
	const FVector Gain = FMath::Lerp(From.Gain, To.Gain, Alpha);
	const TCHAR* Channels[] = { TEXT("r"), TEXT("g"), TEXT("b") };
	for (int32 Channel = 0; Channel < 3; ++Channel)
	{
		Scalar(*FString::Printf(TEXT("%sbias"), Channels[Channel]), Bias[Channel]);
		Scalar(*FString::Printf(TEXT("%sgain"), Channels[Channel]), Gain[Channel]);
	}
	const FLinearColor Tint = FMath::Lerp(FLinearColor::White,
		FMath::Lerp(Undertone > 0 ? From.Warm : From.Cool, Undertone > 0 ? To.Warm : To.Cool, Alpha),
		// dark skin is warm enough as it is
		FMath::Abs(Undertone) * (Undertone > 0 ? 1 - 0.55f * FMath::Lerp(From.At, To.At, Alpha) : 1));
	Vector(TEXT("Basecolor Global Multiply"), Tint);

	UTexture* Colour = Blend(&Character, TEXT("face"), Load(Face.Colours[A]), Load(Face.Colours[B]), Alpha);
	Map(TEXT("Basecolor"), Colour);
	for (const TPair<FName, TSoftObjectPtr<UTexture2D>>& Pair : Face.Maps)
	{
		Map(Pair.Key, Load(Pair.Value));
	}
	Map(TEXT("Color_CHEST"), Blend(&Character, TEXT("chest"), From.ChestColour, To.ChestColour, Alpha));
	Body->SetTextureParameterValue(TEXT("Basecolor"), Blend(&Character, TEXT("body"), From.BodyColour, To.BodyColour, Alpha));
}

/** The wrinkles follow the age of the skin and, if the face has its own age slider, the older of the two */
static float Years(const AHoamatCharacter& Character)
{
	return FMath::Max(Character.GetSlider(TEXT("skin_age")), Character.GetSlider(TEXT("face_age")));
}

/** Age, redness, sunburn, dark circles, oiliness, freckles and the shade of stubble */
void UHoamatSkinPart::Surface(AHoamatCharacter& Character)
{
	const auto Value = [&Character](const TCHAR* Id) { return Character.GetSlider(Id); };
	const float Age = Years(Character);
	// blood and sunburn show much less through dark skin
	const float Tone = Value(TEXT("skin_tone"));
	const float Shows = 1 - 0.9f * Tone;
	const float NoseShows = 1 - 0.75f * Tone;
	// even calm skin has some blood showing in cheeks, nose and ears
	const float Red = FMath::Lerp(0.22f, 1.f, Value(TEXT("skin_redness"))) * Shows;
	const float Burn = Value(TEXT("skin_sunburn")) * Shows;
	const float Circles = Value(TEXT("skin_circles"));
	const float Oil = Value(TEXT("skin_roughness"));
	const float Freckles = Value(TEXT("skin_freckles"));
	const FName Pattern = Character.GetChoice(TEXT("skin_freckle_type"));
	const float Relief = Data->Faces[FaceVariant(Character)].Relief;
	const TCHAR* Masks = Pattern == TEXT("b") ? TEXT("freckles_2") : Pattern == TEXT("c") ? TEXT("freckles_3") : TEXT("freckles_1");
	if (Freckles > 0 && !Have(Masks))
	{
		return;
	}
	if (!Changed(TEXT("surface"), HashCombine(Hash({ Age, Red, Burn, Circles, Oil, Freckles, Tone, Relief }), GetTypeHash(Pattern))))
	{
		return;
	}

	// the pores, to be seen from close by
	Scalar(TEXT("Micro Skin Normal Strength"), 1.45f);
	Scalar(TEXT("Normal Global Strength"), 1 + Age * 0.35f);
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Material->SetScalarParameterValue(TEXT("Normal Global Strength"), (1 + Age * 0.35f) * Relief);
	}
	// below zero the skin is oily and shines, above it is dry and matt
	Scalar(TEXT("Roughness UI Multiply"), 1.06f + Oil * (Oil < 0 ? 0.3f : 0.2f) + Age * 0.04f);

	// the accents of the material are neutral at 0.5
	const auto Accent = [this](const TCHAR* Region, float Redness, float Saturation, float Lightness)
	{
		Scalar(*FString::Printf(TEXT("SA_%sRedness"), Region), Redness);
		Scalar(*FString::Printf(TEXT("SA_%sSaturation"), Region), Saturation);
		Scalar(*FString::Printf(TEXT("SA_%sLightness"), Region), Lightness);
	};
	Accent(TEXT("Cheeks"), 0.5f + Red * 0.5f + Burn * 0.08f, 0.5f + Red * 0.12f, 0.5f);
	Accent(TEXT("Nose"), 0.5f + (Red * 0.45f + Burn * 0.12f) * NoseShows, 0.5f + Red * 0.12f * NoseShows, 0.5f - Burn * 0.04f);
	Accent(TEXT("Chin"), 0.5f + Red * 0.25f, 0.5f, 0.5f);
	Accent(TEXT("Ears"), 0.5f + Red * 0.25f + Burn * 0.15f + 0.04f * Shows, 0.5f, 0.5f);
	Accent(TEXT("Forehead"), 0.5f + Red * 0.1f + Burn * 0.1f, 0.5f, 0.5f - Burn * 0.04f);
	Accent(TEXT("UnderEye"), 0.5f + Circles * 0.2f, 0.5f - Circles * 0.15f, 0.5f - Circles * 0.45f);
	// light skin has pink lips, the lips of dark skin are darker above than below
	const float Light = FMath::Clamp((0.45f - Tone) / 0.45f, 0.f, 1.f);
	const float Dark = FMath::Clamp((Tone - 0.4f) / 0.5f, 0.f, 1.f);
	Accent(TEXT("Lips"), 0.5f + Light * 0.1f, 0.5f + Light * 0.06f, 0.5f);

	// colour per region of the body and face, white leaves it alone
	const auto Region = [this](std::initializer_list<const TCHAR*> Names, const FLinearColor& Colour)
	{
		for (const TCHAR* Name : Names)
		{
			Vector(*FString::Printf(TEXT("Basecolor %s"), Name), Colour);
		}
	};
	const auto Towards = [](const FLinearColor& Colour, float Amount) { return FMath::Lerp(FLinearColor::White, Colour, Amount); };
	const FLinearColor Burnt(0.98f, 0.73f, 0.77f);
	Region({ TEXT("Face Nasal Bridge"), TEXT("Face Nasal Tip"), TEXT("Body Neck Back"), TEXT("Body Arms Top") }, Towards(Burnt, Burn));
	Region({ TEXT("Face Frontal Main"), TEXT("Face Temporal Cheeks"), TEXT("Body Arms Main"), TEXT("Body Hands Main") }, Towards(Burnt, Burn * 0.6f));
	Region({ TEXT("Body Neck Main"), TEXT("Body Chest") }, Towards(Burnt, Burn * 0.45f));
	Region({ TEXT("Face Orbital Eyebags") }, Towards(FLinearColor(0.72f, 0.66f, 0.74f), Circles));
	const auto Both = [&](const FLinearColor& OnLight, const FLinearColor& OnDark) { return Towards(OnLight, Light) * Towards(OnDark, Dark); };
	Region({ TEXT("Face Oral Lip Upper") }, Both(FLinearColor(1.0f, 0.9f, 0.93f), FLinearColor(0.64f, 0.57f, 0.65f)));
	Region({ TEXT("Face Oral Lip Lower") }, Both(FLinearColor(1.0f, 0.9f, 0.92f), FLinearColor(1.26f, 0.98f, 1.04f)));
	Region({ TEXT("Face Oral Lip Corners") }, Both(FLinearColor::White, FLinearColor(0.66f, 0.58f, 0.61f)));
	Region({ TEXT("Face Auricular Main"), TEXT("Face Auricular Inner"), TEXT("Face Auricular Outer") },
		Both(FLinearColor(1.02f, 0.88f, 0.87f), FLinearColor(0.82f, 0.78f, 0.8f)));

	Scalar(TEXT("Freckles"), Freckles > 0 ? 1 : 0);
	if (Freckles > 0)
	{
		Map(TEXT("FrecklesMask"), Texture(Masks));
		Scalar(TEXT("FrecklesDensity"), 0.35f + Freckles * 0.5f);
		Scalar(TEXT("FrecklesStrength"), FMath::Min(Freckles * 0.75f, 1.f) * (1 - 0.6f * Tone));
		Scalar(TEXT("FrecklesSaturation"), 0.6f);
		Scalar(TEXT("FrecklesToneShift"), 0.65f);
	}
}

void UHoamatSkinPart::Eyes(AHoamatCharacter& Character)
{
	const float IrisSize = Character.GetSlider(TEXT("skin_iris_size"));
	const float White = Character.GetSlider(TEXT("skin_eye_white"));
	const float Red = Character.GetSlider(TEXT("skin_eye_red"));
	const float Yellow = Character.GetSlider(TEXT("skin_teeth"));
	const float At = Character.GetSlider(TEXT("skin_tone"));
	const FName Sides[] = { Character.GetChoice(TEXT("skin_eye_left")), Character.GetChoice(TEXT("skin_eye_right")) };
	UMaterialInstanceDynamic* Materials[] = { EyeLeft, EyeRight };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		UMaterialInstanceDynamic* Eye = Materials[Side];
		const TSharedPtr<FJsonObject> Preset = HoamatSkinStamp::Option(TEXT("skin.json"), TEXT("skin_eye_left"), Sides[Side]);
		const int32 Pattern = Preset ? ReadNumber(*Preset, TEXT("pattern"), 0) : 0;
		const FName Masks = *FString::Printf(TEXT("iris_m_%d"), Pattern);
		const FName Bumps = *FString::Printf(TEXT("iris_n_%d"), Pattern);
		if (Preset && !(int32(Have(Masks)) & int32(Have(Bumps))))
		{
			continue;
		}
		if (!Eye || !Changed(Side ? TEXT("eyeR") : TEXT("eyeL"), HashCombine(GetTypeHash(Sides[Side]), Hash({ IrisSize, White, Red, At }))))
		{
			continue;
		}
		if (Preset)
		{
			const FVector Primary = ReadVector(*Preset, TEXT("primary"), FVector(0.2, 0.3, 0));
			const FVector Secondary = ReadVector(*Preset, TEXT("secondary"), FVector(0.1, 0.3, 0));
			Eye->SetTextureParameterValue(TEXT("Iris Pattern Masks"), Texture(Masks));
			Eye->SetTextureParameterValue(TEXT("Iris Normal"), Texture(Bumps));
			Eye->SetScalarParameterValue(TEXT("Iris Primary Color Hue"), Primary.X);
			Eye->SetScalarParameterValue(TEXT("Iris Primary Color Value"), Primary.Y);
			Eye->SetScalarParameterValue(TEXT("Iris Secondary Color Hue"), Secondary.X);
			Eye->SetScalarParameterValue(TEXT("Iris Secondary Color Value"), Secondary.Y);
			Eye->SetScalarParameterValue(TEXT("Iris Color Blend Coverage"), ReadNumber(*Preset, TEXT("blend"), 0.5));
			Eye->SetScalarParameterValue(TEXT("Iris Global Saturation"), ReadNumber(*Preset, TEXT("saturation"), 1.8));
		}
		Eye->SetScalarParameterValue(TEXT("Cornea Size"), 0.163f + IrisSize * 0.028f);
		// darker skin comes with a warmer white
		FLinearColor Sclera = FMath::Lerp(FLinearColor::White, FLinearColor(0.77f, 0.71f, 0.68f), At);
		// below zero the white is dull and yellowed, above it is clear and bright
		Sclera *= White < 0 ? FMath::Lerp(FLinearColor::White, FLinearColor(0.72f, 0.62f, 0.45f), -White)
			: FMath::Lerp(FLinearColor::White, FLinearColor(1.4f, 1.48f, 1.6f), White);
		Sclera *= FMath::Lerp(FLinearColor::White, FLinearColor(1.0f, 0.6f, 0.56f), Red);
		Eye->SetVectorParameterValue(TEXT("Sclera Color Multiply"), Sclera);
		Eye->SetScalarParameterValue(TEXT("Sclera Irritation Veins Opacity"), 0.6f + Red * 3.4f);
		Eye->SetScalarParameterValue(TEXT("Sclera Irritation Area Size"), 0.17f + Red * 0.4f);
	}
	const float Gap = Character.GetSlider(TEXT("skin_teeth_gap"));
	const float Crooked = Character.GetSlider(TEXT("skin_teeth_crooked"));
	const FName Work = Character.GetChoice(TEXT("skin_teeth_work"));
	const bool bBraces = Character.GetChoice(TEXT("skin_braces")) == TEXT("steel");
	if (Teeth && Changed(TEXT("teeth"), HashCombine(Hash({ Yellow, Gap, Crooked, bBraces ? 1.f : 0.f }), GetTypeHash(Work))))
	{
		// the widest gap is a good 2 mm
		Teeth->SetScalarParameterValue(TEXT("HoamatGap"), Gap * 0.23f);
		Teeth->SetScalarParameterValue(TEXT("HoamatCrooked"), Crooked);
		Teeth->SetScalarParameterValue(TEXT("HoamatMissing"), Work == TEXT("missing") ? 1 : 0);
		Teeth->SetScalarParameterValue(TEXT("HoamatGold"), Work == TEXT("gold") ? 1 : 0);
		Teeth->SetScalarParameterValue(TEXT("HoamatBraces"), bBraces ? 1 : 0);
		Teeth->SetVectorParameterValue(TEXT("Teeth Basecolor Multiply"),
			// the texture of the teeth is cream by itself: the default takes that out, yellow comes with the slider
			Yellow < 0.3f ? FMath::Lerp(FLinearColor(1.04f, 1.12f, 1.42f), FLinearColor(0.98f, 1.04f, 1.2f), Yellow / 0.3f)
				: FMath::Lerp(FLinearColor(0.98f, 1.04f, 1.2f), FLinearColor(0.84f, 0.7f, 0.47f), (Yellow - 0.3f) / 0.7f));
	}
}

void UHoamatSkinPart::Makeup(AHoamatCharacter& Character, bool bCheap)
{
	const auto Value = [&Character](const TCHAR* Id) { return Character.GetSlider(Id); };
	const auto Colour = [&Character](const TCHAR* Id) { return Character.GetColour(Id); };
	const auto Mask = [&Character](const TCHAR* Entry, FName Choice) -> FString
	{
		FString Out;
		const TSharedPtr<FJsonObject> Option = HoamatSkinStamp::Option(TEXT("makeup.json"), Entry, Choice);
		if (Option)
		{
			Option->TryGetStringField(TEXT("mask"), Out);
		}
		return Out;
	};

	const FString Blush = Mask(TEXT("makeup_blush"), Character.GetChoice(TEXT("makeup_blush")));
	const FString Shadow = Mask(TEXT("makeup_eyeshadow"), Character.GetChoice(TEXT("makeup_eyeshadow")));
	const FString Liner = Mask(TEXT("makeup_eyeliner"), Character.GetChoice(TEXT("makeup_eyeliner")));
	const float ShadowStrength = Shadow.IsEmpty() ? 0 : Value(TEXT("makeup_eyeshadow_strength"));
	const float LinerStrength = Liner.IsEmpty() ? 0 : Value(TEXT("makeup_eyeliner_strength"));
	const bool bEyeMask = (ShadowStrength > 0 || LinerStrength > 0) && !bCheap;
	const FName ShadowName = *(TEXT("eye_") + (Shadow.IsEmpty() ? FString(TEXT("SoftSmokey")) : Shadow));
	const FName LinerName = *(TEXT("eye_") + (Liner.IsEmpty() ? FString(TEXT("ThinLiner")) : Liner));
	bool bHere = true;
	const auto Need = [this, &bHere](bool bNeeded, FName Name) { bHere &= !bNeeded || Have(Name); };
	Need(Value(TEXT("makeup_foundation")) > 0, TEXT("foundation"));
	Need(!Blush.IsEmpty(), *(TEXT("blush_") + Blush));
	Need(Value(TEXT("makeup_lipstick")) > 0, TEXT("lips_Natural"));
	Need(bEyeMask, ShadowName);
	Need(bEyeMask, LinerName);
	// the two eye masks are drawn from here, so all their pixels have to be in memory
	if (bHere && bEyeMask && Shown >= 0 && !(int32(Arrived(Texture(ShadowName))) & int32(Arrived(Texture(LinerName)))))
	{
		bTextureWaits = true;
		bHere = false;
	}
	if (!bHere)
	{
		return;
	}

	const float Foundation = Value(TEXT("makeup_foundation"));
	Vector(TEXT("Makeup Foundation Color"), Colour(TEXT("makeup_foundation_colour")));
	Vector(TEXT("Makeup Concealer Color"), Colour(TEXT("makeup_foundation_colour")) * 1.12f);
	Scalar(TEXT("Makeup Foundation Opacity"), Foundation * 0.85f);
	Scalar(TEXT("Makeup Concealer Opacity"), Foundation * 0.5f);
	Scalar(TEXT("Makeup Foundation Roughness"), 0.62f);
	if (Foundation > 0)
	{
		Map(TEXT("Makeup FoundationConcealer Mask"), Texture(TEXT("foundation")));
	}

	Scalar(TEXT("Makeup Blusher Opacity"), Blush.IsEmpty() ? 0 : Value(TEXT("makeup_blush_strength")));
	Vector(TEXT("Makeup Blusher Color"), Colour(TEXT("makeup_blush_colour")));
	Scalar(TEXT("Makeup Blusher Roughness"), 0.6f);
	if (!Blush.IsEmpty())
	{
		Map(TEXT("Makeup Blusher Mask"), Texture(*(TEXT("blush_") + Blush)));
	}

	const float Lips = Value(TEXT("makeup_lipstick"));
	Vector(TEXT("Makeup Lipstick Color"), Colour(TEXT("makeup_lipstick_colour")));
	Scalar(TEXT("Makeup Lipstick Opacity"), Lips * 0.92f);
	Scalar(TEXT("Makeup Lipstick Roughness"), FMath::Lerp(0.72f, 0.12f, Value(TEXT("makeup_lipstick_gloss"))));
	Scalar(TEXT("Makeup Lipstick Metallic"), 0);
	if (Lips > 0)
	{
		Map(TEXT("Makeup Lipstick Mask"), Texture(TEXT("lips_Natural")));
	}

	// eye shadow and liner share one mask of the material, red and green, so it is put together here
	Vector(TEXT("Makeup Eye Primary Color"), Colour(TEXT("makeup_eyeshadow_colour")));
	Vector(TEXT("Makeup Eye Secondary Color"), Colour(TEXT("makeup_eyeliner_colour")));
	Scalar(TEXT("Makeup Eye Primary Opacity"), ShadowStrength);
	Scalar(TEXT("Makeup Eye Secondary Opacity"), LinerStrength);
	Scalar(TEXT("Makeup Eye Primary Roughness"), 0.7f);
	Scalar(TEXT("Makeup Eye Secondary Roughness"), 0.62f);
	Scalar(TEXT("Makeup Eye Primary Metallic"), 0);
	Scalar(TEXT("Makeup Eye Secondary Metallic"), 0);
	if (bEyeMask && Changed(TEXT("eyemask"), HashCombine(GetTypeHash(Shadow), GetTypeHash(Liner))))
	{
		UMaterialInstanceDynamic* Tool = UMaterialInstanceDynamic::Create(Data->Tools.FindRef(TEXT("eyemask")), this);
		UTexture2D* A = Texture(ShadowName);
		UTexture2D* B = Texture(LinerName);
		if (Shown < 0)
		{
			Ready(A);
			Ready(B);
		}
		Tool->SetTextureParameterValue(TEXT("Shadow"), A);
		Tool->SetTextureParameterValue(TEXT("Liner"), B);
		Tool->SetScalarParameterValue(TEXT("ShadowOn"), Shadow.IsEmpty() ? 0 : 1);
		Tool->SetScalarParameterValue(TEXT("LinerOn"), Liner.IsEmpty() ? 0 : 1);
		UTextureRenderTarget2D* Out = Target(&Character, TEXT("eyemask"), MaskSize, false);
		UKismetRenderingLibrary::DrawMaterialToRenderTarget(&Character, Out, Tool);
		Map(TEXT("Makeup EyeMask"), Out);
	}

	const float Polish = Value(TEXT("makeup_nails"));
	for (const TCHAR* Nail : { TEXT("Fingernail"), TEXT("Toenail") })
	{
		Body->SetVectorParameterValue(*FString::Printf(TEXT("%s Tint Color"), Nail), Colour(TEXT("makeup_nails_colour")));
		Body->SetScalarParameterValue(*FString::Printf(TEXT("%s Tint Intensity"), Nail), Polish);
		Body->SetScalarParameterValue(*FString::Printf(TEXT("%s Roughness"), Nail), FMath::Lerp(0.5f, 0.18f, Polish));
	}
}

/** Over the joints dark skin is darker still and light skin pinker, without that both look like plastic */
void UHoamatSkinPart::Joints(AHoamatCharacter& Character, TArray<FHoamatSkinMark>& Marks)
{
	const float Tone = Character.GetSlider(TEXT("skin_tone"));
	const float Dark = FMath::Clamp((Tone - 0.25f) / 0.6f, 0.f, 1.f);
	const float Light = FMath::Clamp((0.45f - Tone) / 0.45f, 0.f, 1.f);
	const FLinearColor Skin = SkinColour(Character);
	const FLinearColor Ink = Skin * FMath::Lerp(FMath::Lerp(FLinearColor(0.9f, 0.82f, 0.8f), FLinearColor(1.05f, 0.62f, 0.6f), Light),
		FLinearColor(0.34f, 0.28f, 0.29f), Dark);
	const float Strength = 0.32f + 0.3f * Light + 0.66f * Dark;
	const auto Shade = [&](const TCHAR* Picture, const FHoamatProjection& Where, float Amount, const FLinearColor& Tint)
	{
		FHoamatSkinMark Mark;
		Mark.Picture = Picture;
		Mark.Where = Where;
		Mark.Ink = Tint;
		Mark.Strength = Strength * Amount;
		Mark.bHead = false;
		Mark.bBody = true;
		Marks.Add(Mark);
	};
	// the back of the hand is seen close: on dark skin a warm shade there, a grey one reads as a bruise
	const FLinearColor Knuckle = FMath::Lerp(Ink, Skin * FLinearColor(0.58f, 0.46f, 0.43f), Dark);
	for (const int32 Side : { 1, -1 })
	{
		const TCHAR* Suffix = Side > 0 ? TEXT("_l") : TEXT("_r");
		const auto Bone = [this, Suffix](const TCHAR* Name) { return Anchors.Bones.FindRef(*(FString(Name) + Suffix)); };
		FHoamatProjection Where;
		float Width = 0;
		if (Zone(Anchors, *(FString(TEXT("hand")) + Suffix), 0, 0, Where, Width))
		{
			Where.Size = FVector2D(16);
			Where.Reach = 5;
			Where.Facing = -0.1f;
			Shade(TEXT("knuckles"), Where, 0.75f, Knuckle);
		}
		Where = FHoamatProjection::Flat(Bone(TEXT("lowerarm")), FVector(Side * 0.4, -1, 0), FVector2D(11), 0, 8);
		Where.Facing = 0;
		Shade(TEXT("joint"), Where, 0.9f, Ink);
		Where = FHoamatProjection::Flat(Bone(TEXT("calf")), FVector(0, 1, 0), FVector2D(14), 0, 11);
		Shade(TEXT("joint"), Where, 0.8f, Ink);
	}
}

/** How much hair grows where goes into the blue of the pigment texture, the material puts the strands there */
void UHoamatSkinPart::BodyHair(AHoamatCharacter& Character, const FHoamatLook& Look, TArray<FHoamatSkinMark>& Marks)
{
	const float Chest = Character.GetSlider(TEXT("skin_hair_chest"));
	const float Belly = Character.GetSlider(TEXT("skin_hair_belly"));
	const float Arms = Character.GetSlider(TEXT("skin_hair_arms"));
	const float Legs = Character.GetSlider(TEXT("skin_hair_legs"));
	if (FMath::Max(FMath::Max(Chest, Belly), FMath::Max(Arms, Legs)) <= 0)
	{
		return;
	}

	if (!Have(TEXT("bodyhair_strands")))
	{
		return;
	}

	// the colour of the hair on the head, unless one is chosen for the body
	FLinearColor Colour = FMath::Lerp(FLinearColor(0.23f, 0.15f, 0.065f), FLinearColor(0.055f, 0.027f, 0.013f),
		FMath::Clamp(Look.HairMelanin * 2, 0.f, 1.f));
	Colour = FMath::Lerp(Colour, FLinearColor(0.007f, 0.005f, 0.004f), FMath::Clamp(Look.HairMelanin * 2 - 1, 0.f, 1.f));
	Colour = FMath::Lerp(Colour, FLinearColor(0.2f, 0.048f, 0.012f), FMath::Clamp(Look.HairRedness - 0.3f, 0.f, 0.7f) * (1 - Look.HairMelanin * 0.6f));
	Colour = Colour * Look.HairDye;
	// with dark skin the body hair is as good as black, a lighter brown would not be seen on it
	Colour = Colour * 0.7f * FMath::Clamp(SkinColour(Character).GetLuminance() * 4.f, 0.12f, 1.f);
	if (const FLinearColor* Chosen = Look.Colours.Find(TEXT("skin_hair_colour")))
	{
		Colour = *Chosen;
	}
	Vector(TEXT("HoamatHairColour"), Colour);
	Map(TEXT("HoamatHair"), Texture(TEXT("bodyhair_strands")));
	Body->SetTextureParameterValue(TEXT("HoamatHair"), Texture(TEXT("bodyhair_strands")));

	const auto Grow = [&Marks](const TCHAR* Picture, const FHoamatProjection& Where, float Amount, bool bHead)
	{
		FHoamatSkinMark Mark;
		Mark.Picture = Picture;
		Mark.Where = Where;
		Mark.Ink = FLinearColor(0, 0, 1);
		Mark.Strength = Amount;
		Mark.bPigment = true;
		Mark.bHead = bHead;
		Mark.bBody = true;
		Marks.Add(Mark);
	};
	FHoamatProjection Where;
	float Width = 0;
	if (Chest > 0 && Zone(Anchors, TEXT("chest"), 0, 0, Where, Width))
	{
		Where.Size = FVector2D(36, 30);
		Grow(TEXT("bodyhair_chest"), Where, Chest, true);
	}
	if (Belly > 0)
	{
		const FVector Navel = Anchors.Bones.FindRef(TEXT("spine_02"));
		Where = FHoamatProjection::Flat(Navel + FVector(0, 11, -2), FVector(0, 1, 0), FVector2D(28, 32), 0, 14);
		Grow(TEXT("bodyhair_belly"), Where, Belly, false);
	}
	const auto Limb = [this, &Grow](const TCHAR* Name, float Amount)
	{
		for (const TCHAR* Side : { TEXT("_l"), TEXT("_r") })
		{
			FHoamatProjection Round;
			float Around = 0;
			if (Amount > 0 && Zone(Anchors, *(FString(Name) + Side), 0, 0, Round, Around))
			{
				const TSharedPtr<FJsonObject> Ends = HoamatSkinStamp::Option(TEXT("tattoos.json"), TEXT("tattoos_1_zone"), *(FString(Name) + Side));
				const double Length = FVector::Dist(Anchors.Bones.FindRef(*Ends->GetStringField(TEXT("bone"))),
					Anchors.Bones.FindRef(*Ends->GetStringField(TEXT("to"))));
				Round.Repeat = 1;
				Round.Size = FVector2D(UE_TWO_PI * Round.Radius, Length * 1.05);
				Grow(TEXT("bodyhair_limb"), Round, Amount, false);
			}
		}
	};
	Limb(TEXT("forearm"), Arms);
	Limb(TEXT("upperarm"), Arms * 0.45f);
	Limb(TEXT("calf"), Legs);
	Limb(TEXT("thigh"), Legs * 0.75f);
}

/** Vitiligo and birthmarks change the colour of the skin itself, so the pores stay as they are */
void UHoamatSkinPart::Pigment(AHoamatCharacter& Character, TArray<FHoamatSkinMark>& Marks)
{
	// what skin without pigment looks like, and how light the own skin is on average
	const FLinearColor Skin = SkinColour(Character);
	Scalar(TEXT("HoamatLum"), Skin.GetLuminance());
	Vector(TEXT("HoamatPale"), Data->Tones[0].Colour * FLinearColor(1.12f, 1.04f, 1.02f));

	const float Amount = Character.GetSlider(TEXT("skin_vitiligo"));
	const float Strength = Character.GetSlider(TEXT("skin_vitiligo_strength"));
	const TSharedPtr<FJsonObject> Pattern = HoamatSkinStamp::Option(TEXT("skin.json"), TEXT("skin_vitiligo_pattern"),
		Character.GetChoice(TEXT("skin_vitiligo_pattern")));
	if (Amount > 0 && Strength > 0 && Pattern)
	{
		const auto Patch = [&](const FHoamatProjection& Where, int32 Variant, bool bMirrored, bool bHead, bool bBody)
		{
			FHoamatSkinMark Mark;
			Mark.Picture = *FString::Printf(TEXT("vitiligo_%d"), Variant);
			Mark.Mask = Mark.Picture;
			Mark.Where = Where;
			// the two sides are near mirror images of each other
			Mark.Where.Size.X *= bMirrored ? -1 : 1;
			Mark.Ink = FLinearColor(1, 0, 0);
			Mark.Strength = Strength;
			Mark.Boost = 255;
			Mark.Cut = FMath::Lerp(0.88f, 0.2f, Amount);
			Mark.bPigment = true;
			Mark.bHead = bHead;
			Mark.bBody = bBody;
			Marks.Add(Mark);
		};
		FString Only;
		Pattern->TryGetStringField(TEXT("side"), Only);
		const TArray<TSharedPtr<FJsonValue>>* Sites = nullptr;
		Pattern->TryGetArrayField(TEXT("sites"), Sites);
		for (int32 Index = 0; Sites && Index < Sites->Num(); ++Index)
		{
			const FString Site = (*Sites)[Index]->AsString();
			// left is +1: the own left of the person
			for (const int32 Side : { 1, -1 })
			{
				const bool bLeft = Side > 0;
				if (!Only.IsEmpty() && (Only == TEXT("l")) != bLeft)
				{
					continue;
				}
				const TCHAR* Suffix = bLeft ? TEXT("_l") : TEXT("_r");
				const auto Bone = [this, Suffix](const TCHAR* Name) { return Anchors.Bones.FindRef(*(FString(Name) + Suffix)); };
				FHoamatProjection Where;
				float Width = 0;
				if (Site == TEXT("eyes"))
				{
					Patch(OnFace(Anchors, Side * 0.52, 0.05, 1.25, 1.1, 0), 1, !bLeft, true, false);
				}
				else if (Site == TEXT("mouth") && (bLeft || !Only.IsEmpty()))
				{
					// one side only: the patch stops short of the middle of the lips
					Patch(OnFace(Anchors, Only.IsEmpty() ? 0 : Side * 0.45, 1.18, Only.IsEmpty() ? 1.9 : 1.4, 1.5, 0), 2, false, true, false);
				}
				else if (Site == TEXT("forehead"))
				{
					Patch(OnFace(Anchors, Side * 0.75, -1.05, 1.5, 1.2, 0), 3, !bLeft, true, false);
				}
				else if (Site == TEXT("neck"))
				{
					if (Zone(Anchors, TEXT("neck"), Side * 0.3f, 0, Where, Width))
					{
						Where.Size = FVector2D(11);
						Patch(Where, 3, !bLeft, true, true);
					}
				}
				else if (Site == TEXT("hands"))
				{
					if (Zone(Anchors, *(FString(TEXT("hand")) + Suffix), 0, -0.1f, Where, Width))
					{
						Where.Size = FVector2D(19);
						Where.Reach = 6;
						Where.Facing = -0.35f;
						Patch(Where, 2, !bLeft, false, true);
					}
				}
				else if (Site == TEXT("elbows"))
				{
					Where = FHoamatProjection::Flat(Bone(TEXT("lowerarm")), FVector(Side * 0.4, -1, 0), FVector2D(14), 0, 8);
					Where.Facing = -0.1f;
					Patch(Where, 1, !bLeft, false, true);
				}
				else if (Site == TEXT("knees"))
				{
					Where = FHoamatProjection::Flat(Bone(TEXT("calf")), FVector(0, 1, 0), FVector2D(17), 0, 11);
					Patch(Where, 3, !bLeft, false, true);
				}
				else if (Site == TEXT("feet"))
				{
					Where = FHoamatProjection::Flat(Bone(TEXT("foot")), FVector(0, 0.4, 1), FVector2D(20), 0, 12);
					Where.Down = FVector(0, -1, 0);
					Where.Facing = -0.2f;
					Patch(Where, 2, !bLeft, false, true);
				}
				else if (Site == TEXT("chest") || Site == TEXT("back"))
				{
					const bool bBack = Site == TEXT("back");
					if (Zone(Anchors, *Site, Side * 0.35f * (bBack ? -1 : 1), bBack ? 0.3f : -0.35f, Where, Width))
					{
						Where.Size = FVector2D(19);
						Patch(Where, bBack ? 1 : 2, !bLeft, false, true);
					}
				}
			}
		}
	}

	const FName Kind = Character.GetChoice(TEXT("skin_birthmark"));
	const TSharedPtr<FJsonObject> Look = HoamatSkinStamp::Option(TEXT("skin.json"), TEXT("skin_birthmark"), Kind);
	const TSharedPtr<FJsonObject> Place = HoamatSkinStamp::Option(TEXT("skin.json"), TEXT("skin_birthmark_place"),
		Character.GetChoice(TEXT("skin_birthmark_place")));
	const float Seen = Character.GetSlider(TEXT("skin_birthmark_strength"));
	if (Kind == TEXT("none") || Kind.IsNone() || !Look || !Place || Seen <= 0)
	{
		return;
	}
	Vector(TEXT("HoamatMark"), FLinearColor(ReadVector(*Look, TEXT("tint"), FVector(0.7, 0.55, 0.45))));
	const float X = Character.GetSlider(TEXT("skin_birthmark_x"));
	const float Y = Character.GetSlider(TEXT("skin_birthmark_y"));
	const float Size = FMath::Clamp(Character.GetSlider(TEXT("skin_birthmark_size")), 0.f, 1.f);
	const float Turn = Character.GetSlider(TEXT("skin_birthmark_turn")) * UE_PI;
	FHoamatSkinMark Mark;
	FString ZoneName;
	if (Place->TryGetStringField(TEXT("zone"), ZoneName))
	{
		float Width = 0;
		if (!Zone(Anchors, *ZoneName, X, Y, Mark.Where, Width))
		{
			return;
		}
		Mark.Where.Size = FVector2D(FMath::Lerp(2.5f, 18.f, Size));
		Mark.Where.Turn = Turn;
		Mark.bBody = true;
	}
	else
	{
		const FVector At = ReadVector(*Place, TEXT("face"), FVector::ZeroVector);
		const double Wide = FMath::Lerp(0.3, 1.7, Size);
		Mark.Where = OnFace(Anchors, At.X + X * 0.4, At.Y - Y * 0.4, Wide, Wide, Turn);
	}
	Mark.Picture = *(TEXT("birthmark_") + Kind.ToString());
	Mark.Ink = FLinearColor(0, 1, 0);
	Mark.Strength = Seen;
	Mark.bPigment = true;
	Marks.Add(Mark);
	double Raised = 0;
	if (Look->TryGetNumberField(TEXT("raised"), Raised))
	{
		Mark.Picture = *(TEXT("birthmarkh_") + Kind.ToString());
		Mark.Strength = Raised * Seen * 0.5f;
		Mark.bPigment = false;
		Mark.bRelief = true;
		Marks.Add(Mark);
	}
}

/** Everything that is drawn into the skin: tattoos, face paint, scars, moles, stubble dots and lip liner */
void UHoamatSkinPart::Layers(AHoamatCharacter& Character, const FHoamatLook& Look, bool bCheap)
{
	TArray<FHoamatSkinMark> Marks;
	const auto Value = [&Character](const FString& Id) { return Character.GetSlider(*Id); };
	const auto Choice = [&Character](const FString& Id) { return Character.GetChoice(*Id); };
	const FLinearColor Skin = SkinColour(Character);

	Joints(Character, Marks);

	// age: folds where a face gets them, as relief with a little shade in them
	const float Old = Years(Character);
	if (Old > 0)
	{
		FHoamatSkinMark Mark;
		Mark.Where = OnFace(Anchors, 0, 0.45, 3.2, 3.6, 0);
		Mark.Where.Front = FVector(0, 1, 0);
		Mark.Where.Reach = 9;
		Mark.Picture = TEXT("wrinkles");
		Mark.Strength = Old;
		Mark.bRelief = true;
		Marks.Add(Mark);
		Mark.Picture = TEXT("wrinkle_shade");
		Mark.Ink = Skin * FLinearColor(0.5f, 0.36f, 0.32f);
		Mark.Strength = Old * 0.9f;
		Mark.bRelief = false;
		Marks.Add(Mark);
	}

	// face paint
	const FName Paint = Choice(TEXT("makeup_paint"));
	if (Paint != TEXT("none") && !Paint.IsNone())
	{
		FHoamatSkinMark Mark;
		Mark.Picture = *(TEXT("paint_") + Paint.ToString());
		Mark.Ink = Character.GetColour(TEXT("makeup_paint_colour"));
		Mark.Strength = Value(TEXT("makeup_paint_strength"));
		Mark.Where = OnFace(Anchors, 0, 0.45, 3.4, 3.4, 0);
		Mark.Where.Front = FVector(0, 1, 0);
		Mark.Where.Reach = 9;
		Marks.Add(Mark);
	}

	// stubble: dots tiled round the lower face, shaped by a mask
	const float Stubble = Value(TEXT("skin_stubble"));
	if (Stubble > 0)
	{
		// the shade of the roots under the skin, then the cut hairs
		FHoamatSkinMark Shade;
		Shade.Picture = TEXT("stubble_region");
		Shade.Ink = FMath::Lerp(Skin * FLinearColor(0.2f, 0.25f, 0.32f), Character.GetColour(TEXT("skin_stubble_colour")), 0.3f);
		Shade.Strength = Stubble * 0.36f;
		Shade.Where = RoundHead(Anchors, 1.5, 5.0, 2.6);
		Marks.Add(Shade);

		FHoamatSkinMark Mark;
		Mark.Picture = TEXT("stubble");
		Mark.Mask = TEXT("stubble_region");
		Mark.Ink = Character.GetColour(TEXT("skin_stubble_colour"));
		Mark.Strength = Stubble;
		Mark.Tiles = FVector2D(9, 4.5);
		Mark.Where = RoundHead(Anchors, 1.5, 5.0, 2.6);
		Marks.Add(Mark);
	}

	// moles, a few on the face and on the body; the slider shows more of them
	const float Moles = Value(TEXT("skin_moles"));
	if (Moles > 0)
	{
		const FLinearColor Ink = Skin * FLinearColor(0.34f, 0.24f, 0.2f);
		for (const bool bRelief : { false, true })
		{
			FHoamatSkinMark Mark;
			Mark.Picture = bRelief ? TEXT("molesh") : TEXT("moles");
			Mark.Mask = TEXT("moles");
			Mark.bRelief = bRelief;
			Mark.Ink = Ink;
			Mark.Strength = 0.9f;
			Mark.Cut = 1 - Moles;
			Mark.Where = OnFace(Anchors, 0.05, 0.5, 2.8, 3.6, 0);
			Mark.Where.Front = FVector(0, 1, 0);
			Marks.Add(Mark);
			Mark.bHead = Mark.bBody = true;
			const TPair<const TCHAR*, float> Places[] = { { TEXT("chest"), 0.3f }, { TEXT("back"), 2.1f }, { TEXT("forearm_l"), 1.2f }, { TEXT("upperarm_r"), 4.0f } };
			for (const auto& Place : Places)
			{
				float Width = 0;
				if (Zone(Anchors, Place.Key, 0, 0, Mark.Where, Width))
				{
					Mark.Where.Size = FVector2D(Width);
					Mark.Where.Turn = Place.Value;
					Marks.Add(Mark);
				}
			}
		}
	}

	// scars: paler and pinker than the skin, with their own relief
	for (int32 Scar = 1; Scar <= 3; ++Scar)
	{
		const FString Id = FString::Printf(TEXT("skin_scar%d"), Scar);
		const FName Kind = Choice(Id);
		const float Strength = Value(Id + TEXT("_strength"));
		const TSharedPtr<FJsonObject> Place = HoamatSkinStamp::Option(TEXT("skin.json"), TEXT("skin_scar1_place"), Choice(Id + TEXT("_place")));
		if (Kind == TEXT("none") || Kind.IsNone() || !Place || Strength <= 0)
		{
			continue;
		}
		FHoamatSkinMark Mark;
		FString ZoneName;
		if (Place->TryGetStringField(TEXT("zone"), ZoneName))
		{
			float Width = 0;
			const FVector Offset(ReadNumber(*Place, TEXT("x"), 0), ReadNumber(*Place, TEXT("y"), 0), 0);
			if (!Zone(Anchors, *ZoneName, Offset.X, Offset.Y, Mark.Where, Width))
			{
				continue;
			}
			Mark.Where.Size = FVector2D(ReadNumber(*Place, TEXT("size"), 8));
			Mark.bBody = true;
		}
		else
		{
			const FVector At = ReadVector(*Place, TEXT("face"), FVector::ZeroVector);
			const double Size = ReadNumber(*Place, TEXT("size"), 0.6);
			Mark.Where = OnFace(Anchors, At.X, At.Y, Size, Size, FMath::DegreesToRadians(ReadNumber(*Place, TEXT("turn"), 0)));
		}
		Mark.Picture = *(TEXT("scar_") + Kind.ToString());
		Mark.Ink = FMath::Lerp(Skin * 1.25f, FLinearColor(0.55f, 0.2f, 0.19f), 0.45f);
		Mark.Strength = Strength * 0.6f;
		Marks.Add(Mark);
		Mark.Picture = *(TEXT("scarh_") + Kind.ToString());
		Mark.Mask = *(TEXT("scar_") + Kind.ToString());
		Mark.Strength = Strength;
		Mark.bRelief = true;
		Marks.Add(Mark);
	}

	// tattoos
	for (int32 Number = 1; Number <= 6; ++Number)
	{
		const FString Id = FString::Printf(TEXT("tattoos_%d_"), Number);
		const FName Design = Choice(Id + TEXT("design"));
		if (Design == TEXT("none") || Design.IsNone())
		{
			continue;
		}
		FHoamatSkinMark Mark;
		float Width = 0;
		if (!Zone(Anchors, Choice(Id + TEXT("zone")), Value(Id + TEXT("x")), Value(Id + TEXT("y")), Mark.Where, Width))
		{
			continue;
		}
		const float Age = Value(Id + TEXT("age"));
		const float Size = FMath::Lerp(0.3f, 1.f, Value(Id + TEXT("size"))) * Width;
		Mark.Where.Size = FVector2D(Size);
		Mark.Where.Turn = Value(Id + TEXT("turn")) * UE_PI;
		if (Mark.Where.bTube && Design.ToString().EndsWith(TEXT("_band")))
		{
			Mark.Where.Repeat = FMath::Max(1, FMath::RoundToInt32(UE_TWO_PI * Mark.Where.Radius / Size));
			Mark.Where.Size = FVector2D(UE_TWO_PI * Mark.Where.Radius / Mark.Where.Repeat);
			Mark.Where.Turn = 0;
		}
		Mark.Picture = *(TEXT("tattoo_") + Design.ToString());
		// old ink spreads, pales and turns blue green
		Mark.Ink = FMath::Lerp(Character.GetColour(*(Id + TEXT("colour"))), FLinearColor(0.035f, 0.085f, 0.085f), Age * 0.6f);
		Mark.Strength = FMath::Lerp(0.93f, 0.42f, Age);
		Mark.Blur = Age * 2.2f;
		// on dark skin ink has little to stand against: it is taken deeper and cooler, and the thin lines
		// and dots of a picture, which would sink in, are drawn fuller
		const float Dark = FMath::Clamp((Value(TEXT("skin_tone")) - 0.35f) / 0.45f, 0.f, 1.f);
		Mark.Ink *= FMath::Lerp(FLinearColor::White, FLinearColor(0.3f, 0.45f, 0.7f), Dark);
		Mark.Strength = FMath::Min(Mark.Strength * (1 + 0.06f * Dark), 1.f);
		Mark.Boost = 1.6f + 1.8f * Dark * (1 - 0.5f * Age);
		Mark.bBody = true;
		Marks.Add(Mark);
	}

	Pigment(Character, Marks);
	BodyHair(Character, Look, Marks);

	const float Liner = Value(TEXT("makeup_lipliner"));
	const FLinearColor LinerColour = Character.GetColour(TEXT("makeup_lipliner_colour"));

	uint32 All = HashCombine(Hash({ Liner, bCheap ? 1.f : 0.f }), Hash(LinerColour));
	for (const FHoamatSkinMark& Mark : Marks)
	{
		All = HashCombine(All, HashCombine(GetTypeHash(Mark.Picture), GetTypeHash(Mark.Where.Origin)));
		All = HashCombine(All, GetTypeHash(Mark.Where.Front));
		All = HashCombine(All, Hash({ Mark.Strength, Mark.Blur, Mark.Cut, float(Mark.Where.Size.X), Mark.Where.Turn, Mark.Where.Angle, float(Mark.Where.Repeat) }));
		All = HashCombine(All, Hash(Mark.Ink));
	}
	if (!Changed(TEXT("layers"), All))
	{
		return;
	}

	Next = bCheap ? TArray<FHoamatSkinMark>() : MoveTemp(Marks);
	NextLiner = bCheap ? 0 : Liner;
	NextLinerColour = LinerColour;
	bNext = true;
}

void UHoamatSkinPart::Draw(AHoamatCharacter& Character, double Budget)
{
	const double Start = FPlatformTime::Seconds();
	if (!bDrawing)
	{
		if (!bNext)
		{
			return;
		}
		Drawing = MoveTemp(Next);
		DrawingLiner = NextLiner;
		DrawingLinerColour = NextLinerColour;
		bNext = false;
		bDrawing = true;
		Step = Sent = 0;
		Stamp = nullptr;
		Used.Reset();

		// where each mark lies is plain arithmetic on the baked surfaces, so another thread can do it
		const FHoamatSkinSurface* HeadSurface = &Data->Head;
		const FHoamatSkinSurface* BodySurface = &Data->Body;
		Projected = UE::Tasks::Launch(TEXT("HoamatSkinMarks"), [Marks = Drawing, HeadSurface, BodySurface]
		{
			TArray<TArray<FCanvasUVTri>> Out;
			Out.SetNum(Marks.Num() * 2);
			for (int32 Index = 0; Index < Out.Num(); ++Index)
			{
				const FHoamatSkinMark& Mark = Marks[Index / 2];
				const bool bHeadMesh = Index % 2 == 0;
				if (bHeadMesh ? Mark.bHead : Mark.bBody)
				{
					const int32 Size = Mark.bRelief ? ReliefSize : Mark.bPigment ? PigmentSize : bHeadMesh ? HeadInkSize : BodySize;
					Out[Index] = HoamatSkinStamp::Project(bHeadMesh ? *HeadSurface : *BodySurface, Mark.Where, FVector2D(Size));
				}
			}
			return Out;
		});
	}
	const int32 Buffer = Shown == 0 ? 1 : 0;
	const bool bNow = Budget == TNumericLimits<double>::Max();

	// ink, relief and pigment texture per mesh, made when the first mark needs it
	const auto Canvas = [this, &Character, Buffer](bool bHeadMesh, bool bRelief, bool bPigment = false)
	{
		const FName Name = *(FString(bHeadMesh ? TEXT("head") : TEXT("body")) + (bRelief ? TEXT("Relief") : bPigment ? TEXT("Pigment") : TEXT("Ink")));
		if (const TObjectPtr<UTextureRenderTarget2D>* Found = Used.Find(Name))
		{
			return Found->Get();
		}
		const int32 Size = bRelief ? ReliefSize : bPigment ? PigmentSize : bHeadMesh ? HeadInkSize : BodySize;
		UTextureRenderTarget2D* Out = Target(&Character, FName(Name, NAME_EXTERNAL_TO_INTERNAL(Buffer)), Size, !bRelief && !bPigment);
		// ink: nothing drawn and all of the skin showing. relief: level. pigment: none changed.
		UKismetRenderingLibrary::ClearRenderTarget2D(&Character, Out, bRelief ? FLinearColor(0.5f, 0, 0, 1) : FLinearColor(0, 0, 0, 1));
		Used.Add(Name, Out);
		return Out;
	};

	if (!bNow && !Projected.IsCompleted())
	{
		return;
	}
	const TArray<TArray<FCanvasUVTri>>& Triangles = Projected.GetResult();

	// one step is one mark on one mesh, a big one is sent in several pieces
	constexpr int32 Piece = 4000;
	while (Step < Triangles.Num())
	{
		if ((FPlatformTime::Seconds() - Start) * 1000 > Budget)
		{
			return;
		}
		const TArray<FCanvasUVTri>& All = Triangles[Step];
		const FHoamatSkinMark& Mark = Drawing[Step / 2];
		if (All.Num() && (!Have(Mark.Picture) || (!Mark.Mask.IsNone() && !Have(Mark.Mask))))
		{
			return;
		}
		UTexture2D* Picture = All.Num() ? Texture(Mark.Picture) : nullptr;
		if (!Picture)
		{
			++Step;
			continue;
		}
		if (!Stamp)
		{
			UTexture2D* Shape = Mark.Mask.IsNone() ? nullptr : Texture(Mark.Mask);
			if (bNow)
			{
				Ready(Picture);
				if (Shape)
				{
					Ready(Shape);
				}
			}
			else if (!Arrived(Picture) || !Arrived(Shape))
			{
				return;
			}
			Stamp = UMaterialInstanceDynamic::Create(Data->Tools.FindRef(Mark.bRelief ? TEXT("relief") : Mark.bPigment ? TEXT("pigment") : TEXT("stamp")), this);
			Stamp->SetTextureParameterValue(TEXT("Picture"), Picture);
			if (Shape)
			{
				Stamp->SetTextureParameterValue(TEXT("Shape"), Shape);
			}
			Stamp->SetVectorParameterValue(TEXT("Ink"), Mark.Ink);
			Stamp->SetScalarParameterValue(TEXT("Strength"), Mark.Strength);
			Stamp->SetScalarParameterValue(TEXT("Blur"), Mark.Blur);
			Stamp->SetScalarParameterValue(TEXT("Cut"), Mark.Cut);
			Stamp->SetScalarParameterValue(TEXT("Shaped"), Mark.Mask == TEXT("stubble_region") ? 1 : 0);
			// faint spots of the mole picture are as dark as the others once they show
			// and fine lines of a tattoo would pale away in the smaller mips
			Stamp->SetScalarParameterValue(TEXT("Boost"), Mark.Boost > 0 ? Mark.Boost : Mark.Picture == TEXT("moles") ? 3
				: Mark.Picture.ToString().StartsWith(TEXT("tattoo_")) || Mark.Picture == TEXT("stubble") ? 1.6f : 1);
			Stamp->SetVectorParameterValue(TEXT("Tiles"), FLinearColor(Mark.Tiles.X, Mark.Tiles.Y, 0, 0));
			Stamp->SetScalarParameterValue(TEXT("Band"), Mark.Where.Repeat ? 1 : 0);
		}
		const int32 Count = FMath::Min(Piece, All.Num() - Sent);
		HoamatSkinStamp::Draw(&Character, Canvas(Step % 2 == 0, Mark.bRelief, Mark.bPigment), Stamp,
			Count == All.Num() ? All : TArray<FCanvasUVTri>(All.GetData() + Sent, Count));
		if ((Sent += Count) >= All.Num())
		{
			Sent = 0;
			Stamp = nullptr;
			++Step;
		}
	}

	if (DrawingLiner > 0)
	{
		// the outline of the lips, straight in the texture space of the face
		if (!Have(TEXT("lips_Natural")))
		{
			return;
		}
		UTexture2D* Lips = Texture(TEXT("lips_Natural"));
		if (bNow)
		{
			Ready(Lips);
		}
		else if (!Arrived(Lips))
		{
			return;
		}
		UMaterialInstanceDynamic* Tool = UMaterialInstanceDynamic::Create(Data->Tools.FindRef(TEXT("liner")), this);
		Tool->SetTextureParameterValue(TEXT("Lips"), Lips);
		Tool->SetVectorParameterValue(TEXT("Ink"), DrawingLinerColour);
		Tool->SetScalarParameterValue(TEXT("Strength"), DrawingLiner);
		UKismetRenderingLibrary::DrawMaterialToRenderTarget(&Character, Canvas(true, false), Tool);
	}

	// drawing on a canvas leaves the smaller mips as they were
	for (const auto& Pair : Used)
	{
		Pair.Value->UpdateResourceImmediate(false);
	}

	const auto Show = [this](UMaterialInstanceDynamic* Material, const TCHAR* Mesh)
	{
		for (const TCHAR* Layer : { TEXT("Ink"), TEXT("Relief"), TEXT("Pigment") })
		{
			const TObjectPtr<UTextureRenderTarget2D>* Drawn = Used.Find(*(FString(Mesh) + Layer));
			const FString Parameter = FString(TEXT("Hoamat")) + Layer;
			Material->SetScalarParameterValue(*(Parameter + TEXT("On")), Drawn ? 1 : 0);
			if (Drawn) { Material->SetTextureParameterValue(*Parameter, *Drawn); }
		}
	};
	for (UMaterialInstanceDynamic* Material : Head)
	{
		Show(Material, TEXT("head"));
	}
	Show(Body, TEXT("body"));
	Shown = Buffer;
	bDrawing = false;
}
