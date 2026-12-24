#include "HoamatCreatorTestMode.h"

#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HoamatCharacter.h"
#include "HoamatCreatorCamera.h"
#include "HoamatCreatorStudio.h"
#include "Misc/FileHelper.h"
#include "RHI.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

namespace
{
	const TCHAR* ViewNames[] = { TEXT("full"), TEXT("torso"), TEXT("face"), TEXT("eyes"), TEXT("mouth"),
		TEXT("hair"), TEXT("side"), TEXT("back"), TEXT("hands"), TEXT("feet") };

	/** Frames to wait after a change, so that hair and temporal filtering have settled */
	constexpr int32 SettleFrames = 50;
	constexpr int32 MeasureFrames = 240;
}

AHoamatCreatorTestMode::AHoamatCreatorTestMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
}

void AHoamatCreatorTestMode::StartPlay()
{
	Super::StartPlay();

	Studio = TActorIterator<AHoamatCreatorStudio>(GetWorld()) ? *TActorIterator<AHoamatCreatorStudio>(GetWorld()) : nullptr;
	if (!Studio)
	{
		UE_LOG(LogTemp, Error, TEXT("No creator studio in the level"));
		return;
	}
	Character = GetWorld()->SpawnActorDeferred<AHoamatCharacter>(AHoamatCharacter::StaticClass(), FTransform::Identity);
	Character->People = Studio->People;
	Character->FinishSpawning(FTransform::Identity);
	Camera = TActorIterator<AHoamatCreatorCamera>(GetWorld()) ? *TActorIterator<AHoamatCreatorCamera>(GetWorld())
		: GetWorld()->SpawnActor<AHoamatCreatorCamera>();
	Camera->SetCharacter(Character);
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
	{
		Player->SetViewTarget(Camera);
		Player->bShowMouseCursor = true;
	}

	FString File, Text;
	if (FParse::Value(FCommandLine::Get(), TEXT("HoamatStudioShots="), File))
	{
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Script) || !Script)
		{
			UE_LOG(LogTemp, Error, TEXT("Cannot read the picture script %s"), *File);
			FPlatformMisc::RequestExit(false);
			return;
		}
		OutDir = Script->GetStringField(TEXT("out"));
	}
}

void AHoamatCreatorTestMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Character || !Camera)
	{
		return;
	}
	if (Script)
	{
		TickScript(DeltaSeconds);
	}
	else
	{
		TickKeys();
	}
}

/** Drag to turn, wheel to zoom, V view, L light, P person, H hair, I idle life */
void AHoamatCreatorTestMode::TickKeys()
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player)
	{
		return;
	}
	float X = 0, Y = 0;
	Player->GetInputMouseDelta(X, Y);
	if (Player->IsInputKeyDown(EKeys::LeftMouseButton))
	{
		Camera->Orbit(-X * 4, -Y * 2);
	}
	if (Player->WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		Camera->Zoom(1);
	}
	if (Player->WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		Camera->Zoom(-1);
	}
	if (Player->WasInputKeyJustPressed(EKeys::V))
	{
		ViewIndex = (ViewIndex + 1) % UE_ARRAY_COUNT(ViewNames);
		Camera->SetView(ViewNames[ViewIndex]);
	}
	if (Player->WasInputKeyJustPressed(EKeys::L))
	{
		const TArray<FName> Lights = Studio->GetLights();
		LightIndex = (LightIndex + 1) % FMath::Max(Lights.Num(), 1);
		if (Lights.IsValidIndex(LightIndex))
		{
			Camera->SetLight(Lights[LightIndex]);
		}
	}
	FHoamatLook Look = Character->GetLook();
	if (Player->WasInputKeyJustPressed(EKeys::P))
	{
		Look.Person = (Look.Person + 1) % FMath::Max(Character->People.Num(), 1);
		Character->SetLook(Look);
	}
	if (Player->WasInputKeyJustPressed(EKeys::H) && Character->GetData())
	{
		Look.HairStyle = (Look.HairStyle + 2) % (Character->GetData()->HairStyles.Num() + 1) - 1;
		Character->SetLook(Look);
	}
	if (Player->WasInputKeyJustPressed(EKeys::I))
	{
		Camera->SetIdleLife(!Studio->bIdleLife);
	}
}

void AHoamatCreatorTestMode::Apply(const FJsonObject& Wanted)
{
	FHoamatLook Look;
	Wanted.TryGetNumberField(TEXT("person"), Look.Person);
	Wanted.TryGetNumberField(TEXT("hair"), Look.HairStyle);
	Wanted.TryGetBoolField(TEXT("beard"), Look.bBeard);
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (Wanted.TryGetObjectField(TEXT("sliders"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			Look.Sliders.Add(FName(*Value.Key), Value.Value->AsNumber());
		}
	}
	Character->SetLook(Look);

	TMap<FName, float> Controls;
	if (Wanted.TryGetObjectField(TEXT("controls"), Object))
	{
		for (const auto& Value : (*Object)->Values)
		{
			Controls.Add(FName(*Value.Key), Value.Value->AsNumber());
		}
	}
	Character->SetFaceControls(Controls);

	bool bIdle = false;
	Wanted.TryGetBoolField(TEXT("idle"), bIdle);
	Camera->SetIdleLife(bIdle);
	FString Text;
	if (Wanted.TryGetStringField(TEXT("light"), Text))
	{
		Camera->SetLight(*Text);
	}
	double Number = 0;
	Camera->SetPanelOffset(Wanted.TryGetNumberField(TEXT("panel"), Number) ? Number : 0);
	bool bMove = false;
	Wanted.TryGetBoolField(TEXT("move"), bMove);
	if (Wanted.TryGetStringField(TEXT("view"), Text))
	{
		Camera->SetView(*Text);
	}
	Camera->ResetView();
	double Yaw = 0, Pitch = 0;
	Wanted.TryGetNumberField(TEXT("yaw"), Yaw);
	Wanted.TryGetNumberField(TEXT("pitch"), Pitch);
	Camera->Orbit(Yaw, Pitch);
	Camera->Zoom(Wanted.TryGetNumberField(TEXT("zoom"), Number) ? Number : 0);
	if (!bMove)
	{
		Camera->Snap();
	}
}

/**
 * Every shot: apply, wait, then one picture, or "series" pictures "step" seconds apart (named _00, _01, ...),
 * or with "measure" the average GPU time.
 */
void AHoamatCreatorTestMode::TickScript(float DeltaSeconds)
{
	const TArray<TSharedPtr<FJsonValue>>& Shots = Script->GetArrayField(TEXT("shots"));
	++Frames;
	if (Shot < 0)
	{
		if (Frames == 1 && Shots.Num())
		{
			Apply(*Shots[0]->AsObject());
		}
		int32 Warmup = 600;
		Script->TryGetNumberField(TEXT("warmup"), Warmup);
		if (Frames > Warmup)
		{
			Shot = 0;
			Frames = 0;
		}
		return;
	}
	if (Shot >= Shots.Num())
	{
		if (Report.Num())
		{
			FFileHelper::SaveStringArrayToFile(Report, *(OutDir / TEXT("studio_report.txt")));
			Report.Reset();
		}
		if (Frames > 30)
		{
			FPlatformMisc::RequestExit(false);
			Script.Reset();
		}
		return;
	}
	const FJsonObject& Wanted = *Shots[Shot]->AsObject();
	const FString Name = Wanted.GetStringField(TEXT("name"));
	bool bMeasure = false;
	Wanted.TryGetBoolField(TEXT("measure"), bMeasure);
	int32 Series = 0;
	Wanted.TryGetNumberField(TEXT("series"), Series);
	double Step = 0.5;
	Wanted.TryGetNumberField(TEXT("step"), Step);
	if (Frames == 1)
	{
		Apply(Wanted);
		Picture = 0;
		Waited = 0;
		GpuTimes.Reset();
		IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))->Set(bMeasure ? 0 : 60);
		return;
	}
	if (Frames == SettleFrames / 2)
	{
		// by now the body has taken its new shape
		bool bMove = false;
		Wanted.TryGetBoolField(TEXT("move"), bMove);
		if (!bMove)
		{
			Camera->Snap();
		}
	}
	bool bMoving = false;
	Wanted.TryGetBoolField(TEXT("move"), bMoving);
	// a series of a move starts at once
	if (Frames < (bMoving ? 3 : SettleFrames))
	{
		return;
	}
	bool bDone = false;
	if (bMeasure)
	{
		GpuTimes.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
		if (GpuTimes.Num() >= MeasureFrames)
		{
			GpuTimes.Sort();
			double Sum = 0;
			for (const double Time : GpuTimes)
			{
				Sum += Time;
			}
			Report.Add(FString::Printf(TEXT("%s: gpu %.2f ms median, %.2f ms average, %.2f ms 95th percentile (%d x %d)"), *Name,
				GpuTimes[GpuTimes.Num() / 2], Sum / GpuTimes.Num(), GpuTimes[GpuTimes.Num() * 95 / 100], GSystemResolution.ResX, GSystemResolution.ResY));
			bDone = true;
		}
	}
	else if (Series)
	{
		Waited -= DeltaSeconds;
		if (Waited <= 0 && Picture < Series)
		{
			FScreenshotRequest::RequestScreenshot(OutDir / FString::Printf(TEXT("%s_%02d.png"), *Name, Picture), false, false);
			++Picture;
			Waited += Step;
		}
		bDone = Picture >= Series && Waited < Step - 0.3;
	}
	else
	{
		if (Frames == SettleFrames)
		{
			FScreenshotRequest::RequestScreenshot(OutDir / Name + TEXT(".png"), false, false);
		}
		bDone = Frames >= SettleFrames + 8;
	}
	if (bDone)
	{
		++Shot;
		Frames = 0;
	}
}
