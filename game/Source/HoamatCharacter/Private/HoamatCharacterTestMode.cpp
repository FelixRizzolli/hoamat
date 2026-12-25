#include "HoamatCharacterTestMode.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/RectLight.h"
#include "EngineUtils.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture.h"
#include "GameFramework/PlayerController.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "GroomInstance.h"
#include "HoamatCharacter.h"
#include "HoamatHairPart.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const TCHAR* DataPaths[] = {
		TEXT("/Game/Hoamat/Characters/Test/Generated/Man/DA_Person.DA_Person"),
		TEXT("/Game/Hoamat/Characters/Test/Generated/Woman/DA_Person.DA_Person") };

	/** Frames to wait after a change, so that hair and temporal filtering have settled */
	constexpr int32 SettleFrames = 45;
	constexpr int32 MeasureFrames = 300;
	/** For a single picture with "measure" */
	constexpr int32 ShotMeasureFrames = 60;

	struct FView
	{
		FVector Eye;
		FVector Target;
		float Fov;
	};
	const FView Views[] = {
		{ { 0, 600, 110 }, { 0, 0, 95 }, 32 },
		{ { 0, 135, 162 }, { 0, 0, 160 }, 26 },
		{ { 400, 450, 130 }, { 0, 0, 95 }, 32 },
	};

	double UsedMemoryMB()
	{
		return FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0);
	}

	double SizeMB(UObject* Object)
	{
		return Object ? Object->GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal) / (1024.0 * 1024.0) : 0;
	}

	/** What the automatic level of detail draws of every groom: geometry and level */
	FString HairLods(const AHoamatCharacter& Character)
	{
		FString Text;
		TInlineComponentArray<UGroomComponent*> Grooms(&Character);
		for (UGroomComponent* Groom : Grooms)
		{
			for (uint32 Group = 0; Groom->GroomAsset && Group < Groom->GetGroupCount(); ++Group)
			{
				const FHairGroupInstance* Instance = Groom->GetGroupInstance(Group);
				const TCHAR* Geometry = Instance->GeometryType == EHairGeometryType::Strands ? TEXT("strands")
					: Instance->GeometryType == EHairGeometryType::Cards ? TEXT("cards")
					: Instance->GeometryType == EHairGeometryType::Meshes ? TEXT("mesh") : TEXT("none");
				Text += FString::Printf(TEXT(", %s/%d %s %.1f"), *Groom->GroomAsset->GetName(), Group, Geometry, Instance->Debug.LODPredictedIndex);
			}
		}
		return Text;
	}

	double Average(const TArray<double>& Values)
	{
		double Sum = 0;
		for (const double Value : Values)
		{
			Sum += Value;
		}
		return Values.Num() ? Sum / Values.Num() : 0;
	}
}

AHoamatCharacterTestMode::AHoamatCharacterTestMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
}

void AHoamatCharacterTestMode::StartPlay()
{
	Super::StartPlay();

	FString File;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatShots="), File))
	{
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *File))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Script);
		}
		if (!Script)
		{
			UE_LOG(LogTemp, Error, TEXT("Cannot read the picture script %s"), *File);
			FPlatformMisc::RequestExit(false);
			return;
		}
		OutDir = Script->GetStringField(TEXT("out"));
	}

	MemoryBefore = UsedMemoryMB();
	Character = GetWorld()->SpawnActorDeferred<AHoamatCharacter>(AHoamatCharacter::StaticClass(), FTransform::Identity);
	for (const TCHAR* Path : DataPaths)
	{
		Character->People.Add(LoadObject<UHoamatCharacterData>(nullptr, Path));
	}
	Character->FinishSpawning(FTransform::Identity);

	ViewFrom(Views[0].Eye, Views[0].Target, Views[0].Fov);
	if (!Script)
	{
		ShowPanel();
	}
}

void AHoamatCharacterTestMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Panel && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
		Panel.Reset();
	}
	Super::EndPlay(Reason);
}

void AHoamatCharacterTestMode::ViewFrom(const FVector& Eye, const FVector& Target, float FieldOfView)
{
	if (!Camera)
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>();
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	}
	Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	Camera->GetCameraComponent()->SetFieldOfView(FieldOfView);
	if (APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0))
	{
		Player->SetViewTarget(Camera);
	}
}

void AHoamatCharacterTestMode::NextView()
{
	View = (View + 1) % UE_ARRAY_COUNT(Views);
	ViewFrom(Views[View].Eye, Views[View].Target, Views[View].Fov);
}

void AHoamatCharacterTestMode::SetFace(FName Control, float Value)
{
	Face.Add(Control, Value);
	Character->SetFaceControls(Face);
}

void AHoamatCharacterTestMode::ShowPanel()
{
	if (!GEngine || !GEngine->GameViewport || !Character || !Character->GetData())
	{
		return;
	}
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const auto Row = [&Rows](const FString& Label, TSharedRef<SWidget> Widget)
	{
		Rows->AddSlot().AutoHeight().Padding(4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(110)[SNew(STextBlock).Text(FText::FromString(Label))]]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(200)[Widget]]
		];
	};
	TWeakObjectPtr<AHoamatCharacterTestMode> Self(this);

	for (const FHoamatSlider& Slider : Character->GetData()->Sliders)
	{
		const FName Id = Slider.Id;
		// the face presets are chosen through the catalog, not one by one
		if (Id.ToString().StartsWith(TEXT("face_preset_")))
		{
			continue;
		}
		Row(Slider.Label, SNew(SSlider)
			.MinValue(Slider.Min).MaxValue(Slider.Max).Value(Slider.Default)
			.Value_Lambda([Self, Id] { return Self.IsValid() ? Self->Character->GetSlider(Id) : 0; })
			.OnValueChanged_Lambda([Self, Id](float Value)
			{
				if (Self.IsValid())
				{
					Self->ChangeLook([Id, Value](FHoamatLook& Look) { Look.Sliders.Add(Id, Value); });
				}
			}));
	}

	struct FPose { const TCHAR* Label; TArray<FName> Controls; };
	const FPose Poses[] = {
		{ TEXT("Blink"), { TEXT("CTRL_expressions_eyeBlinkL"), TEXT("CTRL_expressions_eyeBlinkR") } },
		{ TEXT("Smile"), { TEXT("CTRL_expressions_mouthCornerPullL"), TEXT("CTRL_expressions_mouthCornerPullR") } },
		{ TEXT("Open jaw"), { TEXT("CTRL_expressions_jawOpen") } },
		{ TEXT("Look left"), { TEXT("CTRL_expressions_eyeLookLeftL"), TEXT("CTRL_expressions_eyeLookLeftR") } },
		{ TEXT("Look right"), { TEXT("CTRL_expressions_eyeLookRightL"), TEXT("CTRL_expressions_eyeLookRightR") } } };
	for (const auto& Pose : Poses)
	{
		const TArray<FName> Controls = Pose.Controls;
		Row(Pose.Label, SNew(SSlider).Value_Lambda([Self, Controls] { return Self.IsValid() ? Self->Face.FindRef(Controls[0]) : 0; })
			.OnValueChanged_Lambda([Self, Controls](float Value)
			{
				for (const FName& Control : Controls)
				{
					if (Self.IsValid())
					{
						Self->SetFace(Control, Value);
					}
				}
			}));
	}

	const auto Toggle = [Self, &Row](const TCHAR* Label, bool FHoamatLook::* Field)
	{
		Row(Label, SNew(SCheckBox)
			.IsChecked_Lambda([Self, Field] { return Self.IsValid() && Self->Character->GetLook().*Field ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Self, Field](ECheckBoxState State)
			{
				if (Self.IsValid())
				{
					Self->ChangeLook([Field, State](FHoamatLook& Look) { Look.*Field = State == ECheckBoxState::Checked; });
				}
			}));
	};
	const auto Button = [Self, &Row](const TCHAR* Label, const TCHAR* Text, TFunction<void(FHoamatLook&)> Change)
	{
		Row(Label, SNew(SButton).Text(FText::FromString(Text)).OnClicked_Lambda([Self, Change]
		{
			if (Self.IsValid())
			{
				Self->ChangeLook(Change);
			}
			return FReply::Handled();
		}));
	};
	Button(TEXT("Body"), TEXT("Man / woman"), [this](FHoamatLook& Look) { Look.Person = (Look.Person + 1) % Character->People.Num(); });
	Button(TEXT("Hair"), TEXT("Next style"), [this](FHoamatLook& Look)
	{
		Look.HairStyle = (Look.HairStyle + 2) % (Character->GetData()->HairStyles.Num() + 1) - 1;
	});
	const auto Colour = [Self, &Row](const TCHAR* Label, float FHoamatLook::* Field)
	{
		Row(Label, SNew(SSlider).Value_Lambda([Self, Field] { return Self.IsValid() ? Self->Character->GetLook().*Field : 0; })
			.OnValueChanged_Lambda([Self, Field](float Value)
			{
				if (Self.IsValid())
				{
					Self->ChangeLook([Field, Value](FHoamatLook& Look) { Look.*Field = Value; });
				}
			}));
	};
	Colour(TEXT("Hair darkness"), &FHoamatLook::HairMelanin);
	Colour(TEXT("Hair redness"), &FHoamatLook::HairRedness);
	Toggle(TEXT("Beard"), &FHoamatLook::bBeard);
	Toggle(TEXT("Shirt"), &FHoamatLook::bTop);
	Toggle(TEXT("Shorts"), &FHoamatLook::bBottom);

	Row(TEXT("Walk"), SNew(SCheckBox).OnCheckStateChanged_Lambda([Self](ECheckBoxState State)
	{
		if (Self.IsValid())
		{
			Self->Character->SetWalking(State == ECheckBoxState::Checked);
		}
	}));
	Row(TEXT("Camera"), SNew(SButton).Text(FText::FromString(TEXT("Next view"))).OnClicked_Lambda([Self]
	{
		if (Self.IsValid())
		{
			Self->NextView();
		}
		return FReply::Handled();
	}));

	Panel = SNew(SOverlay) + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(16)[SNew(SBorder).Padding(8).BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox")).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.75f))[SNew(SBox).MaxDesiredHeight(850)[SNew(SScrollBox) + SScrollBox::Slot()[Rows]]]];
	GEngine->GameViewport->AddViewportWidgetContent(Panel.ToSharedRef());
	if (APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0))
	{
		Player->bShowMouseCursor = true;
		Player->SetInputMode(FInputModeUIOnly());
	}
}

void AHoamatCharacterTestMode::ChangeLook(TFunctionRef<void(FHoamatLook&)> Change)
{
	FHoamatLook Look = Character->GetLook();
	Change(Look);
	Character->SetLook(Look);
}

void AHoamatCharacterTestMode::ApplyShot(const FJsonObject& Wanted)
{
	FHoamatLook Look;
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (Wanted.TryGetObjectField(TEXT("sliders"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			Look.Sliders.Add(FName(*Value.Key), Value.Value->AsNumber());
		}
	}
	if (Wanted.TryGetObjectField(TEXT("choices"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			Look.Choices.Add(FName(*Value.Key), FName(*Value.Value->AsString()));
		}
	}
	if (Wanted.TryGetObjectField(TEXT("colours"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>& Parts = Value.Value->AsArray();
			Look.Colours.Add(FName(*Value.Key), FLinearColor(Parts[0]->AsNumber(), Parts[1]->AsNumber(), Parts[2]->AsNumber()));
		}
	}
	Wanted.TryGetNumberField(TEXT("person"), Look.Person);
	Wanted.TryGetNumberField(TEXT("hair"), Look.HairStyle);
	Wanted.TryGetBoolField(TEXT("beard"), Look.bBeard);
	Wanted.TryGetBoolField(TEXT("top"), Look.bTop);
	Wanted.TryGetBoolField(TEXT("bottom"), Look.bBottom);
	Wanted.TryGetNumberField(TEXT("melanin"), Look.HairMelanin);
	Wanted.TryGetNumberField(TEXT("redness"), Look.HairRedness);
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Wanted.TryGetArrayField(TEXT("dye"), List))
	{
		Look.HairDye = FLinearColor((*List)[0]->AsNumber(), (*List)[1]->AsNumber(), (*List)[2]->AsNumber());
	}
	if (Wanted.TryGetObjectField(TEXT("choices"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			Look.Choices.Add(FName(*Value.Key), FName(*Value.Value->AsString()));
		}
	}
	if (Wanted.TryGetObjectField(TEXT("colours"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>& Parts = Value.Value->AsArray();
			Look.Colours.Add(FName(*Value.Key), FLinearColor(Parts[0]->AsNumber(), Parts[1]->AsNumber(), Parts[2]->AsNumber()));
		}
	}
	int32 HairLod = -1;
	Wanted.TryGetNumberField(TEXT("hairlod"), HairLod);
	Character->SetHairLod(HairLod);

	// the same studio seen from another side: the lights turn around the person
	double Turn = 0;
	Wanted.TryGetNumberField(TEXT("lightturn"), Turn);
	static TMap<TWeakObjectPtr<ARectLight>, FTransform> Placed;
	for (TActorIterator<ARectLight> It(Character->GetWorld()); It; ++It)
	{
		const FTransform At = Placed.FindOrAdd(*It, It->GetActorTransform());
		const FQuat By(FVector::UpVector, FMath::DegreesToRadians(Turn));
		It->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		It->SetActorLocationAndRotation(By.RotateVector(At.GetLocation()), By * At.GetRotation());
	}

	const double Start = FPlatformTime::Seconds();
	Character->SetLook(Look);
	Report.Add(FString::Printf(TEXT("apply %s: %.3f ms"), *Wanted.GetStringField(TEXT("name")), (FPlatformTime::Seconds() - Start) * 1000));

	Face.Reset();
	if (Wanted.TryGetObjectField(TEXT("controls"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			Face.Add(FName(*Value.Key), Value.Value->AsNumber());
		}
	}
	Character->SetFaceControls(Face);
	bool bWalk = false;
	Wanted.TryGetBoolField(TEXT("walk"), bWalk);
	Character->SetWalking(bWalk);
	bool bStill = false;
	Wanted.TryGetBoolField(TEXT("still"), bStill);
	Character->SetStill(bStill);
	double Held = 0.5;
	Wanted.TryGetNumberField(TEXT("time"), Held);
	Character->HoldAnimation(Held);

	Frame(Wanted);
	bool bWithPanel = false;
	if (Wanted.TryGetBoolField(TEXT("ui"), bWithPanel) && bWithPanel && !Panel)
	{
		ShowPanel();
	}
}

/** Aims the camera. With "atEyes" the heights are counted from the eyes of the character. */
void AHoamatCharacterTestMode::Frame(const FJsonObject& Wanted)
{
	const TArray<TSharedPtr<FJsonValue>>& Eye = Wanted.GetArrayField(TEXT("eye"));
	const TArray<TSharedPtr<FJsonValue>>& Target = Wanted.GetArrayField(TEXT("target"));
	bool bAtEyes = false;
	Wanted.TryGetBoolField(TEXT("atEyes"), bAtEyes);
	const FVector Up(0, 0, bAtEyes ? Character->GetEyeHeight() : 0);
	ViewFrom(FVector(Eye[0]->AsNumber(), Eye[1]->AsNumber(), Eye[2]->AsNumber()) + Up,
		FVector(Target[0]->AsNumber(), Target[1]->AsNumber(), Target[2]->AsNumber()) + Up, Wanted.GetNumberField(TEXT("fov")));
}

void AHoamatCharacterTestMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Script && Character)
	{
		TickScript(DeltaSeconds);
	}
}

/** A slider pulled from end to end like with the mouse, one step per frame, and what a frame costs meanwhile */
bool AHoamatCharacterTestMode::Drag(const FJsonObject& Wanted)
{
	constexpr int32 Start = 90, End = 210, Rest = 300;
	static double Worst[3], Sum[3], Call;
	if (Frames == 1)
	{
		ApplyShot(Wanted);
		FMemory::Memzero(Worst);
		FMemory::Memzero(Sum);
		Call = 0;
	}
	else if (Frames >= Start / 2)
	{
		// the time of the frame before this one
		const int32 Part = Frames <= Start ? 0 : Frames <= End ? 1 : 2;
		const double Ms = FPlatformTime::ToMilliseconds(GGameThreadTime);
		Worst[Part] = FMath::Max(Worst[Part], Ms);
		Sum[Part] += Ms;
	}
	if (Frames == SettleFrames / 2)
	{
		Frame(Wanted);
	}
	const FString Id = Wanted.GetStringField(TEXT("drag"));
	if (Frames >= Start && Frames < End)
	{
		FHoamatLook Look = Character->GetLook();
		Look.Sliders.Add(*Id, FMath::Lerp(Wanted.GetNumberField(TEXT("from")), Wanted.GetNumberField(TEXT("to")), double(Frames - Start) / (End - Start)));
		const double Before = FPlatformTime::Seconds();
		Character->SetLook(Look);
		Call = FMath::Max(Call, (FPlatformTime::Seconds() - Before) * 1000);
	}
	if (Frames == Rest)
	{
		Report.Add(FString::Printf(TEXT("drag %s: game thread avg/max ms, still %.2f/%.2f, dragging %.2f/%.2f, after %.2f/%.2f; SetLook max %.2f"),
			*Id, Sum[0] / (Start - Start / 2 + 1), Worst[0], Sum[1] / (End - Start), Worst[1], Sum[2] / (Rest - End), Worst[2], Call));
		// from here on it is a picture like the others
		Frames = SettleFrames - 1;
		return true;
	}
	return false;
}

void AHoamatCharacterTestMode::TickScript(float DeltaSeconds)
{
	const TArray<TSharedPtr<FJsonValue>>& Shots = Script->GetArrayField(TEXT("shots"));
	++Frames;
	// a picture waits until the hair it asks for has been loaded
	const UHoamatHairPart* Hair = UHoamatHairPart::Of(*Character);
	if (Hair && Hair->IsLoading() && Frames > 2)
	{
		--Frames;
		++LoadingFrames;
		LongestLoadingFrame = FMath::Max(LongestLoadingFrame, DeltaSeconds);
		return;
	}
	if (LoadingFrames > 0)
	{
		// the frame in which the grooms arrived shows the hitch, if there is one
		Report.Add(FString::Printf(TEXT("hair loaded for shot %d: %d frames, longest %.1f ms"), Shot, LoadingFrames,
			FMath::Max(LongestLoadingFrame, DeltaSeconds) * 1000));
		LoadingFrames = 0;
		LongestLoadingFrame = 0;
	}
	if (Shot < 0)
	{
		int32 Warmup = 600;
		Script->TryGetNumberField(TEXT("warmup"), Warmup);
		if (Frames == 1 && Shots.Num())
		{
			ApplyShot(*Shots[0]->AsObject());
		}
		if (Frames > Warmup)
		{
			Shot = 0;
			Frames = 0;
		}
		return;
	}
	if (Shot < Shots.Num())
	{
		const FJsonObject& Wanted = *Shots[Shot]->AsObject();
		if (Wanted.HasField(TEXT("drag")))
		{
			if (!Drag(Wanted))
			{
				return;
			}
			Shots[Shot]->AsObject()->RemoveField(TEXT("drag"));
		}
		// with "measure" the picture comes after the frame times have been taken
		bool bMeasured = false;
		if (Wanted.TryGetBoolField(TEXT("measure"), bMeasured) && bMeasured && Frames >= SettleFrames && Frames < SettleFrames + ShotMeasureFrames)
		{
			GpuTimes.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			// Frames has been counted up already, this is the last measured frame
			if (GpuTimes.Num() == ShotMeasureFrames)
			{
				Report.Add(FString::Printf(TEXT("%s: gpu %.2f ms%s"), *Wanted.GetStringField(TEXT("name")), Average(GpuTimes), *HairLods(*Character)));
				GpuTimes.Reset();
				FFileHelper::SaveStringArrayToFile(Report, *(OutDir / TEXT("report.txt")));
				Frames = SettleFrames - 1;
				Script->GetArrayField(TEXT("shots"))[Shot]->AsObject()->RemoveField(TEXT("measure"));
			}
			return;
		}
		// "settle" takes the picture sooner, to see the first frames after a change
		int32 Settle = SettleFrames;
		Wanted.TryGetNumberField(TEXT("settle"), Settle);
		if (Frames == 1)
		{
			ApplyShot(Wanted);
		}
		else if (Frames == SettleFrames / 2)
		{
			// by now the body has taken its new shape
			Frame(Wanted);
		}
		else if (Frames == Settle)
		{
			bool bWithPanel = false;
		Wanted.TryGetBoolField(TEXT("ui"), bWithPanel);
		FScreenshotRequest::RequestScreenshot(OutDir / Wanted.GetStringField(TEXT("name")) + TEXT(".png"), bWithPanel, false);
		}
		else if (Frames == Settle + 10)
		{
			++Shot;
			Frames = 0;
		}
		return;
	}
	bool bStats = false;
	Script->TryGetBoolField(TEXT("stats"), bStats);
	if (bStats && Phase < 2)
	{
		Measure();
	}
	else
	{
		FinishScript();
	}
}

/** Frame and GPU time with the character shown (phase 0) and hidden (phase 1), then memory */
void AHoamatCharacterTestMode::Measure()
{
	if (Frames == 1)
	{
		ApplyShot(*Script->GetArrayField(TEXT("shots"))[0]->AsObject());
		Character->HoldAnimation(-1);
		Character->SetActorHiddenInGame(Phase == 1);
		IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))->Set(0);
		IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))->Set(0);
		FrameTimes.Reset();
		GpuTimes.Reset();
	}
	else if (Frames > SettleFrames)
	{
		FrameTimes.Add(FApp::GetDeltaTime() * 1000);
		GpuTimes.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
	}
	if (Frames == SettleFrames + MeasureFrames)
	{
		Report.Add(FString::Printf(TEXT("%s character: frame %.2f ms, gpu %.2f ms (%d x %d)"), Phase == 0 ? TEXT("with") : TEXT("without"),
			Average(FrameTimes), Average(GpuTimes), GSystemResolution.ResX, GSystemResolution.ResY));
		++Phase;
		Frames = 0;
	}
}

void AHoamatCharacterTestMode::FinishScript()
{
	if (Frames == 1)
	{
		Character->SetActorHiddenInGame(false);
		UHoamatCharacterData* Data = Character->GetData();
		Report.Add(FString::Printf(TEXT("process memory: %.0f MB before the character, %.0f MB at the end"), MemoryBefore, UsedMemoryMB()));
		TArray<UObject*> Assets = { Data->Face, Data->Body, Data->Top, Data->Bottom };
		for (UObject* Asset : Assets)
		{
			if (Asset)
			{
				Report.Add(FString::Printf(TEXT("asset %s: %.1f MB"), *Asset->GetName(), SizeMB(Asset)));
			}
		}
		TSet<UTexture*> Textures;
		for (UActorComponent* Component : Character->GetCharacterComponents())
		{
			if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
			{
				TArray<UTexture*> Used;
				Primitive->GetUsedTextures(Used, EMaterialQualityLevel::High);
				Textures.Append(Used);
			}
		}
		double Total = 0;
		for (UTexture* Texture : Textures)
		{
			Total += SizeMB(Texture);
		}
		Report.Add(FString::Printf(TEXT("textures of the character: %d, %.0f MB"), Textures.Num(), Total));

		// time of a change of all sliders at once, without anything else
		FHoamatLook Look = Character->GetLook();
		const double Start = FPlatformTime::Seconds();
		constexpr int32 Changes = 100;
		for (int32 Change = 0; Change < Changes; ++Change)
		{
			for (const FHoamatSlider& Slider : Data->Sliders)
			{
				Look.Sliders.Add(Slider.Id, FMath::Lerp(Slider.Min, Slider.Max, float(Change % 11) / 10));
			}
			Character->SetLook(Look);
		}
		Report.Add(FString::Printf(TEXT("SetLook, all sliders changed: %.3f ms on the game thread (average of %d)"),
			(FPlatformTime::Seconds() - Start) * 1000 / Changes, Changes));
		FFileHelper::SaveStringArrayToFile(Report, *(OutDir / TEXT("report.txt")));
	}
	if (Frames > 30)
	{
		FPlatformMisc::RequestExit(false);
		Script.Reset();
	}
}
