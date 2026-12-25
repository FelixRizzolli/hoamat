#include "HoamatSoundSubsystem.h"

#include "AudioDevice.h"
#include "Camera/PlayerCameraManager.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatLimiter.h"
#include "HoamatSynthComponent.h"
#include "HoamatVehicleSound.h"
#include "HoamatVoice.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Sound/SoundSubmix.h"
#include "TimerManager.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"

namespace
{
	constexpr float NearShots = 400, FarShots = 3000;
	constexpr float VehicleRange = 600, TwoSourcesFrom = 20, TwoSourcesTo = 35;

	const TCHAR* ShotOf(FName Material)
	{
		if (Material == TEXT("Glass")) { return TEXT("BreakGlass"); }
		if (Material == TEXT("Wood")) { return TEXT("BreakWood"); }
		if (Material == TEXT("Stone")) { return TEXT("BreakStone"); }
		if (Material == TEXT("Vines")) { return TEXT("BreakVines"); }
		if (Material == TEXT("Crates")) { return TEXT("Crates"); }
		if (Material == TEXT("Body")) { return TEXT("HitBody"); }
		return TEXT("HitMetal");
	}

	/** How loud a short sound still is. Far ones are explosions and bells. */
	float ShotGain(float Metres, bool bFar)
	{
		const float Full = bFar ? 50 : 4;
		const float Reach = bFar ? FarShots : NearShots;
		return FMath::Pow(Full / FMath::Max(Metres, Full * 0.6f), 0.9f) * (1 - FMath::SmoothStep(Reach * 0.6f, Reach, Metres));
	}

	void Finish(const TWeakObjectPtr<UHoamatSynthComponent>& Component)
	{
		if (Component.IsValid()) { Component->Stop(); Component->DestroyComponent(); }
	}
}

/** One place with short sounds. It is used again for the next sound. */
struct UHoamatSoundSubsystem::FShotVoice
{
	TWeakObjectPtr<UHoamatSynthComponent> Component;
	FVector Where;
	/** World time at which the last sound has reached the listener and died away */
	double FreeAt = 0;
	bool bFar = false;
};

/** A lasting sound: animals, wind, a stream, a fire, a siren */
struct UHoamatSoundSubsystem::FWorldVoice
{
	TWeakObjectPtr<UHoamatSynthComponent> Component;
	FName Sound;
	FHoamatControl Control;
	FVector Where = FVector::ZeroVector;
	bool bAtPlace = false, bWanted = false, bTone = false;
	float Reach = 0;
	double QuietSince = 0;
};

UHoamatSoundSubsystem::UHoamatSoundSubsystem() = default;
UHoamatSoundSubsystem::~UHoamatSoundSubsystem() = default;

bool UHoamatSoundSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatSoundSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatSoundSubsystem, STATGROUP_Tickables);
}

void UHoamatSoundSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FHoamatSoundData::Get();
	MakeGroups();
	BellTime = Conditions.Time;
	SpawnHandle = InWorld.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UHoamatSoundSubsystem::OnActorSpawned));
	for (TActorIterator<APawn> It(&InWorld); It; ++It) { OnActorSpawned(*It); }
}

void UHoamatSoundSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(SpawnHandle);
		if (FAudioDevice* Device = World->GetAudioDeviceRaw())
		{
			// children first
			for (USoundSubmix* Echo : Echoes) { Device->UnregisterSoundSubmix(Echo, false); }
			for (int32 i = Groups.Num() - 1; i >= 0; --i) { Device->UnregisterSoundSubmix(Groups[i], false); }
		}
	}
	bReady = false;
	Super::Deinitialize();
}

void UHoamatSoundSubsystem::MakeGroups()
{
	FAudioDevice* Device = GetWorld()->GetAudioDeviceRaw();
	if (!Device) { return; }

	const UEnum* Names = StaticEnum<EHoamatSoundGroup>();
	const auto Make = [this](const FString& Name, USoundSubmix* Under)
	{
		USoundSubmix* Submix = NewObject<USoundSubmix>(this, *FString::Printf(TEXT("Hoamat%s"), *Name));
		if (Under) { Submix->SetParentSubmix(Under, false); }
		return Submix;
	};
	for (int32 i = 0; i <= static_cast<int32>(EHoamatSoundGroup::Speech); ++i)
	{
		Groups.Add(Make(Names->GetNameStringByValue(i), i > 0 ? Groups[0].Get() : nullptr));
	}
	Reverb = NewObject<USubmixEffectReverbPreset>(this);
	for (const EHoamatSoundGroup Group : { EHoamatSoundGroup::Engine, EHoamatSoundGroup::World })
	{
		USoundSubmix* Echo = Make(Names->GetNameStringByValue(static_cast<int64>(Group)) + TEXT("Echo"), GetGroup(Group));
		Echo->SubmixEffectChain.Add(Reverb);
		Echoes.Add(Echo);
	}
	Limiter = NewObject<UHoamatLimiterPreset>(this);
	Groups[0]->SubmixEffectChain.Add(Limiter);
	for (USoundSubmix* Group : Groups) { Device->RegisterSoundSubmix(Group, true); }
	for (USoundSubmix* Echo : Echoes) { Device->RegisterSoundSubmix(Echo, true); Echo->SetSubmixOutputVolume(this, 0); }
	bReady = true;
	ApplySettings(Settings);
}

USoundSubmix* UHoamatSoundSubsystem::GetGroup(EHoamatSoundGroup Group) const
{
	return Groups.IsValidIndex(static_cast<int32>(Group)) ? Groups[static_cast<int32>(Group)].Get() : nullptr;
}

void UHoamatSoundSubsystem::ApplySettings(const FHoamatSoundSettings& To)
{
	Settings = To;
	const float Values[] = { To.Master, To.Engine, To.World, To.Music, To.Speech };
	for (int32 i = 0; i < Groups.Num(); ++i)
	{
		// squared: half the slider sounds about half as loud
		const float Value = FMath::Clamp(Values[i], 0.f, 1.f);
		Groups[i]->SetSubmixOutputVolume(this, Value * Value);
	}
}

void UHoamatSoundSubsystem::SetConditions(const FHoamatSoundConditions& To)
{
	Conditions = To;
}

AActor* UHoamatSoundSubsystem::GetHolder()
{
	if (!Holder)
	{
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags |= RF_Transient;
		Holder = GetWorld()->SpawnActor<AActor>(Spawn);
	}
	return Holder;
}

UHoamatSynthComponent* UHoamatSoundSubsystem::MakeSynth(AActor* Owner, EHoamatSoundGroup Group, bool bInSpace, int32 Channels)
{
	UHoamatSynthComponent* Synth = NewObject<UHoamatSynthComponent>(Owner, NAME_None, RF_Transient);
	Synth->SoundSubmix = GetGroup(Group);
	Synth->bAllowSpatialization = bInSpace;
	Synth->AttenuationOverrides.bSpatialize = bInSpace;
	Synth->SetChannels(Channels > 0 ? Channels : (bInSpace ? 1 : 2));
	const int32 Echo = Group == EHoamatSoundGroup::Engine ? 0 : 1;
	if (bInSpace && Group != EHoamatSoundGroup::Music && Echoes.IsValidIndex(Echo))
	{
		FSoundSubmixSendInfo& Send = Synth->SoundSubmixSends.AddDefaulted_GetRef();
		Send.SoundSubmix = Echoes[Echo];
		Send.SendLevelControlMethod = ESendLevelControlMethod::Manual;
		Send.SendLevel = 1;
	}
	Synth->RegisterComponent();
	return Synth;
}

void UHoamatSoundSubsystem::OnActorSpawned(AActor* Actor)
{
	APawn* Pawn = Cast<APawn>(Actor);
	if (!Pawn || Pawn->FindComponentByClass<UHoamatVehicleSound>()) { return; }
	if (Pawn->FindComponentByClass<UChaosWheeledVehicleMovementComponent>() || Pawn->Implements<UHoamatVehicleSoundSource>())
	{
		NewObject<UHoamatVehicleSound>(Pawn, NAME_None, RF_Transient)->RegisterComponent();
	}
}

void UHoamatSoundSubsystem::AddVehicle(UHoamatVehicleSound* Vehicle)
{
	Vehicles.AddUnique(Vehicle);
	ChooseLeft = 0;
}

void UHoamatSoundSubsystem::RemoveVehicle(UHoamatVehicleSound* Vehicle)
{
	Vehicles.Remove(Vehicle);
}

void UHoamatSoundSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bReady) { return; }
	Conditions.Time += FTimespan::FromSeconds(DeltaTime * Conditions.ClockSpeed);
	FindListener();

	const auto Due = [DeltaTime](float& Left, float Every)
	{
		Left -= DeltaTime;
		if (Left > 0) { return false; }
		Left = Every;
		return true;
	};
	if (Due(LookLeft, 0.25f)) { LookAround(); }
	if (Due(ChooseLeft, 0.25f)) { ChooseVehicles(); }
	if (Due(WorldLeft, 0.5f)) { UpdateWorld(); }
	UpdateLasting();
	UpdateBells();

	// places keep their distance while the listener moves
	const double Now = GetWorld()->GetTimeSeconds();
	const auto Follow = [this, Now](FShotVoice& Voice)
	{
		if (!Voice.Component.IsValid()) { return false; }
		if (Now > Voice.FreeAt + 3) { Finish(Voice.Component); return false; }
		FHoamatControl Control;
		Control.Space.Distance = static_cast<float>(FVector::Dist(Voice.Where, ListenerAt)) / 100;
		Control.Gain = ShotGain(Control.Space.Distance, Voice.bFar);
		Voice.Component->Link->Send(Control);
		return true;
	};
	Shots.RemoveAll([&Follow](const TSharedPtr<FShotVoice>& Voice) { return !Follow(*Voice); });
	for (auto It = Bells.CreateIterator(); It; ++It) { if (!Follow(*It.Value())) { It.RemoveCurrent(); } }
}

void UHoamatSoundSubsystem::FindListener()
{
	if (bOwnListener) { return; }
	if (const APlayerController* Player = GetWorld()->GetFirstPlayerController())
	{
		FVector Front, Right;
		Player->GetAudioListenerPosition(ListenerAt, Front, Right);
		ListenerFacing = Front.Rotation();
	}
}

void UHoamatSoundSubsystem::LookAround()
{
	constexpr float Reach = 3000;
	const FCollisionObjectQueryParams Fixed(ECC_WorldStatic);
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatSoundWalls), false);
	const auto Look = [&](const FVector& Direction)
	{
		FHitResult Hit;
		return GetWorld()->LineTraceSingleByObjectType(Hit, ListenerAt, ListenerAt + Direction * Reach, Fixed, Query) ? static_cast<float>(Hit.Distance) / 100 : 0.f;
	};
	float Closed = 0;
	float Walls[8];
	for (int32 i = 0; i < 8; ++i)
	{
		Walls[i] = Look(FRotator(0, ListenerFacing.Yaw + i * 45, 0).Vector());
		Closed += Walls[i] > 0 ? (1 - Walls[i] / 32) / 8 : 0;
	}
	Around.Closed = Closed;
	Around.Wall[0] = Walls[6];
	Around.Wall[1] = Walls[2];
	const FVector Ahead = FRotator(0, ListenerFacing.Yaw, 0).Vector() * 0.5f;
	const float Up = Look(FVector::UpVector);
	Around.bRoof = Up > 0 && Up < 15 && (Look((FVector::UpVector + Ahead).GetSafeNormal()) > 0 || Look((FVector::UpVector - Ahead).GetSafeNormal()) > 0);

	// long and full below a roof, short between houses, nothing in the open
	FSubmixEffectReverbSettings Room;
	Room.WetLevel = 1;
	Room.DryLevel = 0;
	Room.DecayTime = Around.bRoof ? 0.8f + 1.8f * Closed : 0.35f + 0.6f * Closed;
	Room.LateDelay = Around.bRoof ? 0.02f : 0.035f;
	Room.DecayHFRatio = 0.55f;
	Reverb->SetSettings(Room);
	const float Level = Closed * (Around.bRoof ? 0.45f : 0.2f);
	for (USoundSubmix* Echo : Echoes) { Echo->SetSubmixOutputVolume(this, Level); }
}

void UHoamatSoundSubsystem::ChooseVehicles()
{
	struct FNear { UHoamatVehicleSound* Vehicle; float Metres, Rank; };
	TArray<FNear> All;
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const AActor* Own = Player ? Player->GetPawn() : nullptr;
	Vehicles.RemoveAll([](const TWeakObjectPtr<UHoamatVehicleSound>& Vehicle) { return !Vehicle.IsValid(); });
	for (const TWeakObjectPtr<UHoamatVehicleSound>& Vehicle : Vehicles)
	{
		const float Metres = static_cast<float>(FVector::Dist(Vehicle->GetOwner()->GetActorLocation(), ListenerAt)) / 100;
		const bool bOwn = Vehicle->GetOwner() == Own;
		if ((Vehicle->IsQuiet() && !bOwn) || Metres > VehicleRange) { Vehicle->SetDetail(0); continue; }
		// sirens carry far, and who is heard already stays a little longer
		const float Rank = bOwn ? -1 : Metres * (Vehicle->GetState().Siren.IsNone() ? 1 : 0.3f) * (Vehicle->GetDetail() > 0 ? 0.85f : 1);
		All.Add({ Vehicle.Get(), Metres, Rank });
	}
	All.Sort([](const FNear& A, const FNear& B) { return A.Rank < B.Rank; });
	const int32 Most = FHoamatSoundData::Get().MaxVehicles;
	for (int32 i = 0; i < All.Num(); ++i)
	{
		const bool bTwo = i < 2 && All[i].Metres < (All[i].Vehicle->GetDetail() == 2 ? TwoSourcesTo : TwoSourcesFrom);
		All[i].Vehicle->SetDetail(i >= Most ? 0 : (bTwo ? 2 : 1));
	}
}

FName UHoamatSoundSubsystem::GroundOf(const FHitResult& Hit) const
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	TArray<FString, TInlineAllocator<4>> Texts;
	if (const UPhysicalMaterial* Physical = Hit.PhysMaterial.Get()) { Texts.Add(Physical->GetName()); }
	if (const UPrimitiveComponent* Component = Hit.GetComponent())
	{
		int32 Section = 0;
		const UMaterialInterface* Material = Hit.FaceIndex != INDEX_NONE ? Component->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section) : nullptr;
		if (!Material && Component->GetNumMaterials() > 0) { Material = Component->GetMaterial(0); }
		if (Material) { Texts.Add(Material->GetName()); }
		Texts.Add(Component->GetName());
		if (Component->GetOwner()) { Texts.Add(Component->GetOwner()->GetName()); }
	}
	for (const FString& Text : Texts)
	{
		for (const FName& Name : Data.SurfaceOrder)
		{
			for (const FString& Part : Data.Surfaces[Name].Match) { if (Text.Contains(Part)) { return Name; } }
		}
	}
	return TEXT("Asphalt");
}

void UHoamatSoundSubsystem::Send(const HoamatDsp::FShotParams& Params, const FVector& Where, float Strength, bool bFar)
{
	if (!bReady) { return; }
	const float Metres = static_cast<float>(FVector::Dist(Where, ListenerAt)) / 100;
	if (Metres > (bFar ? FarShots : NearShots)) { return; }
	const double Now = GetWorld()->GetTimeSeconds();
	const double Over = Now + Metres / HoamatDsp::SoundSpeed + HoamatDsp::FShotSynth(Params, Strength, 48000, 1).Seconds() + 0.2;

	// sounds at the same place share a voice, then free voices are used, then new ones, then the one that ends first
	TSharedPtr<FShotVoice> Voice;
	for (const TSharedPtr<FShotVoice>& One : Shots)
	{
		if (One->bFar == bFar && FVector::DistSquared(One->Where, Where) < 100 * 100) { Voice = One; break; }
	}
	if (!Voice)
	{
		for (const TSharedPtr<FShotVoice>& One : Shots) { if (One->bFar == bFar && One->FreeAt < Now) { Voice = One; break; } }
	}
	if (!Voice && Shots.Num() >= FHoamatSoundData::Get().MaxShots)
	{
		for (const TSharedPtr<FShotVoice>& One : Shots) { if (!Voice || One->FreeAt < Voice->FreeAt) { Voice = One; } }
		if (Voice->bFar != bFar) { return; }
	}
	if (!Voice)
	{
		Voice = MakeShared<FShotVoice>();
		Voice->bFar = bFar;
		UHoamatSynthComponent* Component = MakeSynth(GetHolder(), EHoamatSoundGroup::World, true);
		Component->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		Component->MakeVoice = [Link = Component->Link, Reach = bFar ? FarShots : NearShots](float Rate) { return MakeShared<FHoamatShotVoice, ESPMode::ThreadSafe>(Link, Rate, Reach); };
		Voice->Component = Component;
		Shots.Add(Voice);
	}
	UHoamatSynthComponent* Component = Voice->Component.Get();
	if (!Component) { return; }
	Voice->Where = Where;
	Voice->FreeAt = FMath::Max(Voice->FreeAt, Over);
	Component->SetWorldLocation(Where);
	FHoamatControl Control;
	Control.Space.Distance = Metres;
	Control.Gain = ShotGain(Metres, bFar);
	Component->Link->Send(Control);
	++Component->Link->ShotsAlive;
	Component->Link->Shots.Enqueue(FHoamatShotStart{ Params, Strength, ++Seed });
	if (!Component->IsActive()) { Component->Start(); }
}

void UHoamatSoundSubsystem::PlayShot(FName Shot, FVector Where, float Strength)
{
	if (const HoamatDsp::FShotParams* Params = FHoamatSoundData::Get().Shots.Find(Shot)) { Send(*Params, Where, Strength, false); }
	else if (!Missing.Contains(Shot))
	{
		Missing.Add(Shot);
		UE_LOG(LogHoamatSound, Warning, TEXT("No sound '%s' in shots.json"), *Shot.ToString());
	}
}

void UHoamatSoundSubsystem::PlayStep(FName Ground, FVector Where, float Speed, float Kilograms)
{
	// far steps are not worth a voice
	if (FVector::DistSquared(Where, ListenerAt) > 4500.0 * 4500.0) { return; }
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const bool bIndoors = Ground == TEXT("Wood") || Ground == TEXT("Metal");
	const FHoamatSurfaceSound* Surface = Data.Surfaces.Find(Conditions.Snow > 0.5f && !bIndoors ? FName(TEXT("Snow")) : Ground);
	if (!Surface) { Surface = Data.Surfaces.Find(TEXT("Asphalt")); }
	if (!Surface) { return; }
	const float Strength = FMath::Clamp(Speed / 450, 0.25f, 1.f) * FMath::Sqrt(FMath::Clamp(Kilograms / 75, 0.05f, 1.6f));
	PlayShot(Surface->Step, Where, Strength);
	if (Conditions.WetGround > 0.6f && !bIndoors && Conditions.Snow < 0.5f) { PlayShot(TEXT("StepWater"), Where, Strength * 0.35f); }
}

void UHoamatSoundSubsystem::PlayImpact(FName Material, FVector Where, float Strength)
{
	PlayShot(ShotOf(Material), Where, FMath::Clamp(Strength, 0.05f, 1.f));
}

void UHoamatSoundSubsystem::PlayExplosion(FVector Where, float Strength)
{
	if (const HoamatDsp::FShotParams* Params = FHoamatSoundData::Get().Shots.Find(TEXT("Explosion"))) { Send(*Params, Where, Strength, true); }
}

void UHoamatSoundSubsystem::PlayThunder(FVector Lightning)
{
	const FVector Way = Lightning - ListenerAt;
	const float Metres = static_cast<float>(Way.Size()) / 100;
	if (!bReady || Metres > 16000) { return; }
	// played near the listener when it arrives, so that no voice has to wait for it
	constexpr float PlayedAt = 60;
	const FName Shot = Metres < 1500 ? TEXT("ThunderNear") : TEXT("ThunderFar");
	const float Strength = FMath::Clamp(FMath::Pow(900 / FMath::Max(Metres, 300.f), 0.6f), 0.12f, 1.f);
	FTimerHandle Handle;
	GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Shot, Strength, To = Way.GetSafeNormal()]
	{
		if (const HoamatDsp::FShotParams* Params = FHoamatSoundData::Get().Shots.Find(Shot)) { Send(*Params, ListenerAt + To * PlayedAt * 100, Strength, true); }
	}), FMath::Max((Metres - PlayedAt) / HoamatDsp::SoundSpeed, 0.01f), false);
}

void UHoamatSoundSubsystem::PlayHorn(FName Tone, FVector Where, float Seconds)
{
	constexpr float Reach = 400, Loud = 0.35f, Release = 0.5f;
	const float Metres = static_cast<float>(FVector::Dist(Where, ListenerAt)) / 100;
	const HoamatDsp::FToneParams* Params = FHoamatSoundData::Get().Tones.Find(Tone);
	if (!bReady || !Params || Metres > Reach) { return; }
	UHoamatSynthComponent* Voice = MakeSynth(GetHolder(), EHoamatSoundGroup::World, true);
	Voice->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
	Voice->MakeVoice = [Link = Voice->Link, Copy = *Params](float Rate)
	{
		return MakeShared<FHoamatToneVoice, ESPMode::ThreadSafe>(Link, Rate, Copy, HoamatDsp::FCabin(), 400.f, 5);
	};
	FHoamatControl Held;
	Held.bHold = true;
	Held.Space.Distance = Metres;
	Held.Gain = Loud * FMath::Pow(10 / FMath::Max(Metres, 5.f), 0.85f) * (1 - FMath::SmoothStep(Reach * 0.7f, Reach, Metres));
	Voice->SetWorldLocation(Where);
	Voice->Link->Send(Held);
	Voice->Start();
	FTimerHandle Handle;
	GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Voice, [Voice, Held]() mutable
	{
		Held.bHold = false;
		Voice->Link->Send(Held);
	}), FMath::Max(Seconds, 0.1f), false);
	FTimerHandle End;
	GetWorld()->GetTimerManager().SetTimer(End, FTimerDelegate::CreateWeakLambda(Voice, [Voice] { Voice->Stop(); Voice->DestroyComponent(); }), FMath::Max(Seconds, 0.1f) + Release, false);
}

void UHoamatSoundSubsystem::SetLasting(FName Key, FName Bed, FVector Where, float Strength)
{
	if (!FHoamatSoundData::Get().Beds.Contains(Bed)) { UE_LOG(LogHoamatSound, Warning, TEXT("No bed '%s' in world.json"), *Bed.ToString()); return; }
	Lasting.Add(Key, { Bed, Where, Strength });
}

void UHoamatSoundSubsystem::EndLasting(FName Key)
{
	Lasting.Remove(Key);
}

void UHoamatSoundSubsystem::WantWorldVoice(FName Key, FName Sound, float Gain, float Strength, const FVector* Where)
{
	TSharedPtr<FWorldVoice>& Voice = WorldVoices.FindOrAdd(Key);
	if (Voice && (Voice->Sound != Sound || !Voice->Component.IsValid())) { Finish(Voice->Component); Voice.Reset(); }
	if (!Voice)
	{
		const FHoamatSoundData& Data = FHoamatSoundData::Get();
		Voice = MakeShared<FWorldVoice>();
		Voice->Sound = Sound;
		Voice->bAtPlace = Where != nullptr;
		UHoamatSynthComponent* Component = MakeSynth(GetHolder(), EHoamatSoundGroup::World, Voice->bAtPlace);
		Component->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		if (const FHoamatCall* Call = Data.Calls.Find(Sound))
		{
			Component->MakeVoice = [Link = Component->Link, Params = Call->Params, Id = ++Seed](float Rate) { return MakeShared<FHoamatCallVoice, ESPMode::ThreadSafe>(Link, Rate, Params, Id); };
		}
		else if (const FHoamatBed* Bed = Data.Beds.Find(Sound))
		{
			Component->MakeVoice = [Link = Component->Link, Params = Bed->Params, Channels = Where ? 1 : 2, Id = ++Seed](float Rate) { return MakeShared<FHoamatBedVoice, ESPMode::ThreadSafe>(Link, Rate, Params, Channels, Id); };
		}
		Voice->Component = Component;
	}
	Voice->bWanted = true;
	Voice->QuietSince = GetWorld()->GetTimeSeconds();
	Voice->Control.Celsius = Conditions.Celsius;
	Voice->Control.Wind = static_cast<float>(Conditions.Wind.Size());
	Voice->Control.Strength = Strength;
	Voice->Control.Gain = Gain;
	if (Where)
	{
		Voice->Where = *Where;
		Voice->Component->SetWorldLocation(*Where);
		Voice->Control.Space.Distance = static_cast<float>(FVector::Dist(*Where, ListenerAt)) / 100;
	}
	Voice->Component->Link->Send(Voice->Control);
	if (!Voice->Component->IsActive()) { Voice->Component->Start(); }
}

void UHoamatSoundSubsystem::UpdateWorld()
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const float Sun = Conditions.SunHeight <= 90 ? Conditions.SunHeight : FHoamatSoundData::SunHeight(Conditions.Time);
	const double Now = GetWorld()->GetTimeSeconds();
	for (auto& Pair : WorldVoices) { Pair.Value->bWanted = Pair.Value->bTone; }

	// in a tunnel or a house the world is far away, and snow swallows it
	const float Open = (1 - (Around.bRoof ? 0.85f * Around.Closed : 0)) * (1 - 0.4f * Conditions.Snow);

	TMap<FName, float> Levels;
	const FVector2D Here(ListenerAt);
	for (const FHoamatZone& Zone : Data.Zones)
	{
		const float Side = 1 - FMath::SmoothStep(Zone.Radius, Zone.Radius + Zone.Fade, static_cast<float>(FVector2D::Distance(Zone.At, Here)));
		const float Z = static_cast<float>(ListenerAt.Z);
		const float Height = FMath::SmoothStep(Zone.Low - Zone.HeightFade, Zone.Low, Z) * (1 - FMath::SmoothStep(Zone.High, Zone.High + Zone.HeightFade, Z));
		const float Part = Side * Height;
		if (Part < 0.01f) { continue; }
		for (const FName& Sound : Zone.Sounds)
		{
			float Level = 0;
			if (const FHoamatCall* Call = Data.Calls.Find(Sound)) { Level = Call->When.Weight(Conditions, Sun); }
			else if (const FHoamatBed* Bed = Data.Beds.Find(Sound))
			{
				Level = Bed->When.Weight(Conditions, Sun);
				if (Bed->bRain) { Level *= FMath::Sqrt(FMath::Clamp(Conditions.Rain, 0.f, 1.f)); }
				if (Bed->bTraffic)
				{
					// busy from 7 to 19, a third of it at night
					const float Hour = Conditions.Time.GetHour() + Conditions.Time.GetMinute() / 60.f;
					Level *= 0.3f + 0.7f * FMath::SmoothStep(5.f, 7.5f, Hour) * (1 - FMath::SmoothStep(18.5f, 23.f, Hour));
				}
			}
			float& Best = Levels.FindOrAdd(Sound);
			Best = FMath::Max(Best, Level * Part);
		}
	}
	Levels.ValueSort([](float A, float B) { return A > B; });
	int32 Count = 0;
	for (const auto& Pair : Levels)
	{
		if (Pair.Value < 0.03f || ++Count > Data.MaxBeds) { break; }
		WantWorldVoice(Pair.Key, Pair.Key, Pair.Value * Open, 1, nullptr);
	}

	// streams and fountains: the two nearest of each kind
	struct FNear { const FHoamatSoundLine* Line; FVector2D At; float Metres; };
	TArray<FNear> Nearest;
	for (const FHoamatSoundLine& Line : Data.Lines)
	{
		FNear Found{ &Line, FVector2D::ZeroVector, UE_BIG_NUMBER };
		for (int32 i = 0; i < Line.Line.Num(); ++i)
		{
			const FVector2D At = i == 0 ? Line.Line[0] : FMath::ClosestPointOnSegment2D(Here, Line.Line[i - 1], Line.Line[i]);
			const float Metres = static_cast<float>(FVector2D::Distance(At, Here)) / 100;
			if (Metres < Found.Metres) { Found.At = At; Found.Metres = Metres; }
		}
		if (Found.Metres < Line.Radius / 100) { Nearest.Add(Found); }
	}
	Nearest.Sort([](const FNear& A, const FNear& B) { return A.Metres < B.Metres; });
	TMap<FName, int32> OfKind;
	Count = 0;
	for (const FNear& One : Nearest)
	{
		int32& Same = OfKind.FindOrAdd(One.Line->Sound);
		if (Same >= 2 || Count >= Data.MaxPoints) { continue; }
		++Same;
		++Count;
		// the files know no height; a stream runs a little below the road
		const FVector At(One.At, ListenerAt.Z - 200);
		const float Reach = One.Line->Radius / 100;
		const float Gain = FMath::Min(6 / FMath::Max(One.Metres, 3.f), 1.5f) * (1 - FMath::SmoothStep(Reach * 0.6f, Reach, One.Metres)) * Open;
		WantWorldVoice(FName(One.Line->Sound, 100 + Same), One.Line->Sound, Gain, 1, &At);
	}

	for (auto It = WorldVoices.CreateIterator(); It; ++It)
	{
		FWorldVoice& Voice = *It.Value();
		if (Voice.bTone || Lasting.Contains(It.Key())) { continue; }
		if (Voice.bWanted) { continue; }
		Voice.Control.Gain = 0;
		if (Voice.Component.IsValid()) { Voice.Component->Link->Send(Voice.Control); }
		if (Now - Voice.QuietSince > 6) { Finish(Voice.Component); It.RemoveCurrent(); }
	}
}

void UHoamatSoundSubsystem::UpdateLasting()
{
	for (const auto& Pair : Lasting)
	{
		const float Metres = static_cast<float>(FVector::Dist(Pair.Value.Where, ListenerAt)) / 100;
		if (Metres > 240 && !WorldVoices.Contains(Pair.Key)) { continue; }
		const float Gain = FMath::Min(6 / FMath::Max(Metres, 2.f), 1.5f) * (1 - FMath::SmoothStep(160.f, 240.f, Metres));
		WantWorldVoice(Pair.Key, Pair.Value.Bed, Gain, Pair.Value.Strength, &Pair.Value.Where);
	}
	for (auto It = WorldVoices.CreateIterator(); It; ++It)
	{
		FWorldVoice& Voice = *It.Value();
		if (!Voice.bTone) { continue; }
		if (!Voice.Component.IsValid() || Voice.Component->Link->bDone) { Finish(Voice.Component); It.RemoveCurrent(); continue; }
		const float Metres = static_cast<float>(FVector::Dist(Voice.Where, ListenerAt)) / 100;
		Voice.Control.Space.Distance = Metres;
		Voice.Control.Space.Muffled = 0.25f;
		Voice.Control.Gain = 0.9f * FMath::Pow(40 / FMath::Max(Metres, 20.f), 0.8f) * (1 - FMath::SmoothStep(Voice.Reach * 0.7f, Voice.Reach, Metres));
		Voice.Component->Link->Send(Voice.Control);
	}
}

void UHoamatSoundSubsystem::StartRoofSiren(int32 Siren, FName Tone)
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const HoamatDsp::FToneParams* Params = Data.Tones.Find(Tone);
	const FName Key(TEXT("RoofSiren"), Siren + 1);
	if (!bReady || !Params || !Data.Sirens.IsValidIndex(Siren) || WorldVoices.Contains(Key)) { return; }
	const FHoamatRoofSiren& Roof = Data.Sirens[Siren];
	const TSharedPtr<FWorldVoice> Voice = MakeShared<FWorldVoice>();
	Voice->Sound = Tone;
	Voice->bTone = Voice->bAtPlace = true;
	Voice->Reach = Roof.Metres;
	// the height of the ground is not in the data
	FVector Where(Roof.At, ListenerAt.Z);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Roof.At, 300000), FVector(Roof.At, -100000), FCollisionObjectQueryParams(ECC_WorldStatic))) { Where.Z = Hit.Location.Z; }
	Where.Z += Roof.Tower;
	Voice->Where = Where;
	UHoamatSynthComponent* Component = MakeSynth(GetHolder(), EHoamatSoundGroup::World, true);
	Component->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
	Component->MakeVoice = [Link = Component->Link, Copy = *Params, Reach = Roof.Metres, Id = ++Seed](float Rate) { return MakeShared<FHoamatToneVoice, ESPMode::ThreadSafe>(Link, Rate, Copy, HoamatDsp::FCabin(), Reach, Id); };
	Component->SetWorldLocation(Where);
	Voice->Component = Component;
	Voice->Control.Space.Distance = static_cast<float>(FVector::Dist(Where, ListenerAt)) / 100;
	Component->Link->Send(Voice->Control);
	Component->Start();
	WorldVoices.Add(Key, Voice);
}

void UHoamatSoundSubsystem::CallFireBrigade(FName Place)
{
	const TArray<FHoamatRoofSiren>& Sirens = FHoamatSoundData::Get().Sirens;
	for (int32 i = 0; i < Sirens.Num(); ++i)
	{
		if (Place.IsNone() || Sirens[i].Name.Contains(Place.ToString())) { StartRoofSiren(i, TEXT("VillageSiren")); }
	}
}

void UHoamatSoundSubsystem::UpdateBells()
{
	const FHoamatSoundData& Data = FHoamatSoundData::Get();
	const double Now = GetWorld()->GetTimeSeconds();
	const FTimespan Passed = Conditions.Time - BellTime;
	if (Passed < FTimespan::Zero() || Passed > FTimespan::FromMinutes(5))
	{
		// a loaded game or a jump of the clock: nothing to catch up
		BellTime = Conditions.Time;
	}
	const auto MinuteOf = [](const FDateTime& Time) { return Time.GetTicks() / ETimespan::TicksPerMinute; };
	for (int64 Minute = MinuteOf(BellTime) + 1; Minute <= MinuteOf(Conditions.Time); ++Minute)
	{
		const FDateTime Time(Minute * ETimespan::TicksPerMinute);
		for (int32 i = 0; i < Data.Churches.Num(); ++i)
		{
			const FHoamatChurch& Church = Data.Churches[i];
			if (FVector2D::Distance(Church.At, FVector2D(ListenerAt)) / 100 > Church.Metres) { continue; }
			TArray<FHoamatBellHit> Hits;
			FHoamatSoundData::BellsAt(Church, Time, FMath::Clamp(1 / FMath::Max(Conditions.ClockSpeed, 0.1f), 0.2f, 1.f), Hits);
			// a fast clock: the last strokes come first
			double Start = Now;
			for (const FStrike& Waiting : Strikes) { if (Waiting.Church == i) { Start = FMath::Max(Start, Waiting.At + 3); } }
			if (Start > Now + 60) { continue; }
			for (const FHoamatBellHit& Hit : Hits) { Strikes.Add({ i, Hit.Bell, Start + Hit.After, Hit.Strength }); }
		}
		const bool bTest = (static_cast<int32>(Time.GetDayOfWeek()) + 1) % 7 == Data.SirenTestDay && Time.GetHour() * 60 + Time.GetMinute() == Data.SirenTestMinute;
		for (int32 i = 0; bTest && i < Data.Sirens.Num(); ++i) { StartRoofSiren(i, Data.SirenTestSound); }
	}
	BellTime = Conditions.Time;

	for (int32 i = Strikes.Num() - 1; i >= 0; --i)
	{
		if (Strikes[i].At > Now) { continue; }
		const FStrike Due = Strikes[i];
		Strikes.RemoveAtSwap(i);
		Strike(Due);
	}
}

void UHoamatSoundSubsystem::Strike(const FStrike& Now)
{
	const FHoamatChurch& Church = FHoamatSoundData::Get().Churches[Now.Church];
	const FVector Where(Church.At, Church.Ground + Church.Tower);
	const float Metres = static_cast<float>(FVector::Dist(Where, ListenerAt)) / 100;
	if (Metres > Church.Metres) { return; }
	TSharedPtr<FShotVoice>& Voice = Bells.FindOrAdd(Now.Church * 16 + Now.Bell);
	if (!Voice || !Voice->Component.IsValid())
	{
		Voice = MakeShared<FShotVoice>();
		Voice->bFar = true;
		Voice->Where = Where;
		UHoamatSynthComponent* Component = MakeSynth(GetHolder(), EHoamatSoundGroup::World, true);
		Component->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		Component->MakeVoice = [Link = Component->Link, Reach = Church.Metres](float Rate) { return MakeShared<FHoamatShotVoice, ESPMode::ThreadSafe>(Link, Rate, Reach); };
		Component->SetWorldLocation(Where);
		Voice->Component = Component;
	}
	const HoamatDsp::FShotParams Params = FHoamatSoundData::Get().Bell(Church.Bells[Now.Bell]);
	Voice->FreeAt = GetWorld()->GetTimeSeconds() + Metres / HoamatDsp::SoundSpeed + HoamatDsp::FShotSynth(Params, Now.Strength, 48000, 1).Seconds();
	FHoamatVoiceLink& Link = *Voice->Component->Link;
	FHoamatControl Control;
	Control.Space.Distance = Metres;
	Control.Gain = ShotGain(Metres, true);
	Link.Send(Control);
	++Link.ShotsAlive;
	Link.Shots.Enqueue(FHoamatShotStart{ Params, Now.Strength, ++Seed });
	if (!Voice->Component->IsActive()) { Voice->Component->Start(); }
}

FString UHoamatSoundSubsystem::Describe() const
{
	FString Out = FString::Printf(TEXT("%s  %.0f C  sun %.0f  closed %.2f%s  shots %d  bells %d  waiting strokes %d\n"),
		*Conditions.Time.ToString(TEXT("%a %d.%m. %H:%M")), Conditions.Celsius, FHoamatSoundData::SunHeight(Conditions.Time),
		Around.Closed, Around.bRoof ? TEXT(" roof") : TEXT(""), Shots.Num(), Bells.Num(), Strikes.Num());
	for (const TWeakObjectPtr<UHoamatVehicleSound>& Vehicle : Vehicles)
	{
		if (!Vehicle.IsValid() || Vehicle->GetDetail() == 0) { continue; }
		const FHoamatVehicleSoundState& State = Vehicle->GetState();
		Out += FString::Printf(TEXT("  vehicle %s: %d sources, %.0f rpm, load %.2f, gear %d\n"), *Vehicle->GetOwner()->GetName(), Vehicle->GetDetail(), State.Rpm, State.Load, State.Gear);
	}
	for (const auto& Pair : WorldVoices) { Out += FString::Printf(TEXT("  %s: %.2f\n"), *Pair.Key.ToString(), Pair.Value->Control.Gain); }
	return Out;
}

namespace
{
	UHoamatSoundSubsystem* Of(const UWorld* World) { return World ? World->GetSubsystem<UHoamatSoundSubsystem>() : nullptr; }

	FAutoConsoleCommandWithWorldAndArgs ListCommand(TEXT("Hoamat.Sound.List"), TEXT("What sounds right now"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (const UHoamatSoundSubsystem* Sound = Of(World)) { UE_LOG(LogHoamatSound, Display, TEXT("%s"), *Sound->Describe()); }
		}));

	FAutoConsoleCommandWithWorldAndArgs ShotCommand(TEXT("Hoamat.Sound.Shot"), TEXT("Plays a sound of shots.json 3 m in front of the listener: name, strength 0..1"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UHoamatSoundSubsystem* Sound = Of(World);
			if (Sound && Args.Num() > 0) { Sound->PlayShot(FName(*Args[0]), Sound->GetListener() + FVector(300, 0, 0), Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.8f); }
		}));

	FAutoConsoleCommandWithWorldAndArgs SirenCommand(TEXT("Hoamat.Sound.FireBrigade"), TEXT("The sirens on the roofs of the fire stations"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatSoundSubsystem* Sound = Of(World)) { Sound->CallFireBrigade(Args.Num() > 0 ? FName(*Args[0]) : FName()); }
		}));
}
