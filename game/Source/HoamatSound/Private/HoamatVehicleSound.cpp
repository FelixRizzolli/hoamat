#include "HoamatVehicleSound.h"

#include "ChaosWheeledVehicleMovementComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HoamatSoundSubsystem.h"
#include "HoamatSynthComponent.h"
#include "HoamatVoice.h"

namespace
{
	/** Metres at which the levels of the data are meant, and how fast vehicles get quieter with the distance */
	constexpr float NearMetres = 7.5f, Falloff = 0.9f, FarMetres = 480, SilentMetres = 600;
	constexpr float InsideGain = 1.5f;

	float DistanceGain(float Metres)
	{
		return FMath::Pow(NearMetres / FMath::Max(Metres, 3.f), Falloff) * (1 - FMath::SmoothStep(FarMetres, SilentMetres, Metres));
	}
}

UHoamatVehicleSound::UHoamatVehicleSound()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UHoamatVehicleSound::BeginPlay()
{
	Super::BeginPlay();
	MeasureBody();
	Subsystem = GetWorld()->GetSubsystem<UHoamatSoundSubsystem>();
	if (Subsystem) { Subsystem->AddVehicle(this); }
}

void UHoamatVehicleSound::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Subsystem) { Subsystem->RemoveVehicle(this); }
	RemoveParts();
	Super::EndPlay(Reason);
}

void UHoamatVehicleSound::RemoveParts()
{
	for (UHoamatSynthComponent* Part : Parts) { if (Part) { Part->Stop(); Part->DestroyComponent(); } }
	Parts.Reset();
	for (TObjectPtr<UHoamatSynthComponent>* One : { &Horn, &Siren, &Fire })
	{
		if (*One) { (*One)->Stop(); (*One)->DestroyComponent(); *One = nullptr; }
	}
}

void UHoamatVehicleSound::FindData()
{
	FName Name = !Sound.IsNone() ? Sound : State.Sound;
	if (Name.IsNone())
	{
		// AHoamatVehicle has a property Data that points to DA_<Name>
		const FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(GetOwner()->GetClass(), TEXT("Data"));
		const UObject* Asset = Property ? Property->GetObjectPropertyValue_InContainer(GetOwner()) : nullptr;
		if (Asset) { Name = FName(*Asset->GetName().Replace(TEXT("DA_"), TEXT(""))); }
	}
	if (Data && Name == DataName) { return; }

	const TMap<FName, TSharedPtr<const FHoamatVehicleSoundData>>& All = FHoamatSoundData::Get().Vehicles;
	const TSharedPtr<const FHoamatVehicleSoundData>* Found = All.Find(Name);
	if (!Found)
	{
		if (!bWarned) { UE_LOG(LogHoamatSound, Warning, TEXT("No sound for vehicle '%s' in vehicles.json, using CityCar"), *Name.ToString()); }
		bWarned = true;
		Found = All.Find(TEXT("CityCar"));
	}
	if (Data) { RemoveParts(); }
	Data = Found ? *Found : nullptr;
	DataName = Name;
}

void UHoamatVehicleSound::SetDetail(int32 To)
{
	if (To == Detail) { return; }
	Detail = To;
	RemoveParts();
}

void UHoamatVehicleSound::MeasureBody()
{
	Body = GetOwner()->CalculateComponentsBoundingBoxInLocalSpace(false);
	if (!Body.IsValid) { Body = FBox(FVector(-200, -80, 0), FVector(200, 80, 140)); }
}

FVector UHoamatVehicleSound::PlaceOf(const FVector& FromGround) const
{
	// the data counts from the ground, the actor from somewhere in its body
	return GetOwner()->GetActorTransform().TransformPositionNoScale(FromGround + FVector(0, 0, Body.Min.Z));
}

bool UHoamatVehicleSound::IsQuiet() const
{
	return !State.bEngineOn && !State.bStarter && !State.bHorn && !State.bIndicator && State.Siren.IsNone() && State.Fire <= 0.02f && State.Velocity.SizeSquared() < 400;
}

void UHoamatVehicleSound::ReadState(float DeltaTime)
{
	const AActor* Owner = GetOwner();
	if (Reader)
	{
		Reader(State);
	}
	else if (const IHoamatVehicleSoundSource* Source = Cast<IHoamatVehicleSoundSource>(Owner))
	{
		Source->GetVehicleSoundState(State);
	}
	else
	{
		ReadChaosVehicle(DeltaTime);
	}
	if (State.Surface.IsNone())
	{
		GroundLeft -= DeltaTime;
		if (GroundLeft <= 0)
		{
			GroundLeft = 0.15f;
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatSoundGround), true, Owner);
			Query.bReturnPhysicalMaterial = true;
			Query.bReturnFaceIndex = true;
			const FVector From = Owner->GetActorLocation();
			if (GetWorld()->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 400), ECC_Visibility, Query)) { Ground = Subsystem->GroundOf(Hit); }
		}
	}
	else
	{
		Ground = State.Surface;
	}
}

void UHoamatVehicleSound::ReadChaosVehicle(float DeltaTime)
{
	const AActor* Owner = GetOwner();
	State.Velocity = Owner->GetVelocity();
	// a camera in the middle of the body looks out of the cabin
	const FVector Ear = Owner->GetActorTransform().InverseTransformPositionNoScale(Subsystem->GetListener()) - Body.GetCenter();
	const FVector Half = Body.GetExtent();
	State.Inside = FMath::Abs(Ear.X) < Half.X * 0.4 && FMath::Abs(Ear.Y) < Half.Y && FMath::Abs(Ear.Z) < Half.Z ? 1.f : 0.f;
	UChaosWheeledVehicleMovementComponent* Movement = Owner->FindComponentByClass<UChaosWheeledVehicleMovementComponent>();
	if (!Movement || !Movement->IsRegistered() || !Movement->PhysicsVehicleOutput()) { return; }

	State.Rpm = Movement->GetEngineRotationSpeed();
	State.Gear = Movement->GetCurrentGear();
	const float Speed = Movement->GetForwardSpeed();
	// the engine brakes with a closed throttle; at a stand it burns just enough to turn
	const bool bChanging = Movement->GetTargetGear() != Movement->GetCurrentGear();
	const float Pedal = State.Gear < 0 ? Movement->GetBrakeInput() : Movement->GetThrottleInput();
	const float Wanted = bChanging ? 0 : FMath::Max(Pedal, FMath::Abs(Speed) < 100 ? 0.1f : 0.f);
	SmoothLoad += (Wanted - SmoothLoad) * (1 - FMath::Exp(-DeltaTime / 0.05f));
	State.Load = SmoothLoad;
	State.bHandbrake = Movement->GetHandbrakeInput() && FMath::Abs(Speed) > 60;

	const int32 Num = Movement->Wheels.Num();
	LastSprings.SetNumZeroed(Num);
	int32 Down = 0;
	float Slip = 0, Hit = 0, Turns = 0;
	for (int32 i = 0; i < Num; ++i)
	{
		const FWheelStatus& Wheel = Movement->GetWheelState(i);
		if (const UChaosVehicleWheel* Part = Movement->Wheels[i]) { Turns = FMath::Max(Turns, FMath::Abs(Part->GetWheelAngularVelocity())); }
		if (!Wheel.bInContact) { LastSprings[i] = 1; continue; }
		++Down;
		Slip = FMath::Max3(Slip, Wheel.bIsSlipping ? Wheel.SlipMagnitude : 0.f, Wheel.bIsSkidding ? Wheel.SkidMagnitude : 0.f);
		const float Pressed = (LastSprings[i] - Wheel.NormalizedSuspensionLength) / FMath::Max(DeltaTime, 0.005f);
		LastSprings[i] = Wheel.NormalizedSuspensionLength;
		if (!bFirst && Pressed > 5) { Hit = FMath::Max(Hit, FMath::Clamp((Pressed - 4) / 14, 0.f, 1.f)); }
	}
	State.Contact = Num > 0 ? static_cast<float>(Down) / Num : 0;
	State.Slip = FMath::Min(Slip, 2500.f);
	State.SuspensionHit = Hit;
	State.ShaftRpm = Turns * 60 / (2 * UE_PI) * Movement->TransmissionSetup.FinalRatio;
}

UHoamatSynthComponent* UHoamatVehicleSound::MakePart(uint8 Which, const FVector& Place)
{
	UHoamatSynthComponent* Part = Subsystem->MakeSynth(GetOwner(), EHoamatSoundGroup::Engine, true);
	Part->SetWorldLocation(Place);
	Part->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
	Part->MakeVoice = [Link = Part->Link, Sounds = Data, Which, Seed = GetOwner()->GetUniqueID()](float Rate)
	{
		return MakeShared<FHoamatVehicleVoice, ESPMode::ThreadSafe>(Link, Rate, *Sounds, static_cast<EHoamatParts>(Which), Seed);
	};
	return Part;
}

void UHoamatVehicleSound::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Subsystem || DeltaTime <= 0) { return; }
	ReadState(DeltaTime);
	FindData();
	if (Data) { Update(DeltaTime); }
	bFirst = false;
}

void UHoamatVehicleSound::Update(float DeltaTime)
{
	const FVector Listener = Subsystem->GetListener();
	const AActor* Owner = GetOwner();

	// hits are heard even from vehicles whose engine is not
	ImpactPause -= DeltaTime;
	const IHoamatVehicleSoundSource* Source = Cast<IHoamatVehicleSoundSource>(Owner);
	if (!bFirst && ImpactPause <= 0 && !bImpactsReported && !(Source && Source->ReportsImpacts()))
	{
		const float Jump = static_cast<float>((State.Velocity - LastVelocity).Size()) - 1500 * DeltaTime;
		// a vehicle that is put somewhere else stops at once, but does not crash
		const bool bStopped = State.Velocity.IsNearlyZero(1);
		if (Jump > 300 && !bStopped)
		{
			Impact(TEXT("Metal"), FMath::Clamp(Jump / 1600, 0.15f, 1.f), Owner->GetActorLocation());
		}
	}
	LastVelocity = State.Velocity;

	if (Detail == 0) { LastGear = State.Gear; bLastHandbrake = State.bHandbrake; return; }

	if (Parts.Num() == 0)
	{
		if (Detail >= 2)
		{
			Parts.Add(MakePart(static_cast<uint8>(EHoamatParts::Engine | EHoamatParts::Tyres | EHoamatParts::Wind | EHoamatParts::Body), PlaceOf(Data->EngineAt)));
			Parts.Add(MakePart(static_cast<uint8>(EHoamatParts::Exhaust), PlaceOf(Data->ExhaustAt)));
		}
		else
		{
			Parts.Add(MakePart(static_cast<uint8>(EHoamatParts::All), PlaceOf((Data->EngineAt + Data->ExhaustAt) / 2)));
		}
	}

	const FHoamatSoundConditions& Now = Subsystem->GetConditions();
	const FHoamatSurroundings& Around = Subsystem->GetSurroundings();
	const float Inside = FMath::Clamp(State.Inside, 0.f, 1.f) * Data->Closed;

	FHoamatControl Control;
	Control.Engine = { State.Rpm, State.Load, State.ShaftRpm, State.bEngineOn ? 1.f : 0.f, State.bStarter ? 1.f : 0.f, State.Damage };
	Control.Road.Speed = static_cast<float>(State.Velocity.Size()) / 100;
	Control.Road.AirSpeed = static_cast<float>((State.Velocity / 100 - Now.Wind).Size());
	Control.Road.Slip = State.Slip / 100;
	Control.Road.Contact = State.Contact;
	Control.Road.Wet = Now.WetGround;
	Control.Road.Flat = State.FlatTyre;
	const FName Under = Now.Snow > 0.5f && Ground != TEXT("Wood") && Ground != TEXT("Metal") ? FName(TEXT("Snow")) : Ground;
	const FHoamatSurfaceSound* Surface = FHoamatSoundData::Get().Surfaces.Find(Under);
	if (!Surface) { Surface = FHoamatSoundData::Get().Surfaces.Find(TEXT("Asphalt")); }
	if (Surface) { Control.Surface = Surface->Params; }
	Control.Space.Inside = Inside;

	const auto Send = [&](UHoamatSynthComponent* Part, const FVector& Place, float Extra)
	{
		Part->SetWorldLocation(Place);
		const float Metres = static_cast<float>(FVector::Dist(Place, Listener)) / 100;
		Control.Space.Distance = Metres;
		// walls beside the listener throw the sound back, if the vehicle is between them too
		const float Among = 1 - FMath::SmoothStep(25.f, 60.f, Metres);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Wall = Around.Wall[Side];
			Control.Space.EchoMetres[Side] = 2 * Wall;
			Control.Space.EchoGain[Side] = Wall > 0 ? Among * (1 - Inside * 0.7f) * (Around.bRoof ? 0.6f : 0.45f) * FMath::Clamp(1 - Wall / 28, 0.f, 1.f) : 0;
		}
		Control.Gain = Extra * FMath::Lerp(DistanceGain(Metres), InsideGain, Inside);
		Part->Link->Send(Control);
		if (!Part->IsActive()) { Part->Start(); }
	};
	if (Parts.Num() == 2)
	{
		Send(Parts[0], PlaceOf(Data->EngineAt), 1);
		Send(Parts[1], PlaceOf(Data->ExhaustAt), 1);
	}
	else
	{
		Send(Parts[0], PlaceOf((Data->EngineAt + Data->ExhaustAt) / 2), 1);
	}

	// what the driver does
	if (!bFirst && State.Gear != LastGear) { PlayBody(TEXT("GearChange"), 0.6f); }
	if (!bFirst && State.bHandbrake != bLastHandbrake) { PlayBody(State.bHandbrake ? TEXT("Handbrake") : TEXT("HandbrakeOff"), 0.6f); }
	LastGear = State.Gear;
	bLastHandbrake = State.bHandbrake;
	SpringPause -= DeltaTime;
	if (State.SuspensionHit > 0.1f && SpringPause <= 0)
	{
		PlayBody(TEXT("Suspension"), State.SuspensionHit);
		SpringPause = 0.12f;
	}
	IndicatorLeft -= DeltaTime;
	if (State.bIndicator && IndicatorLeft <= 0)
	{
		// 85 flashes per minute, on and off sound a little different
		IndicatorLeft = 0.353f;
		bIndicatorTick = !bIndicatorTick;
		PlayBody(Data->Indicator, bIndicatorTick ? 0.8f : 0.6f);
	}

	const auto Hold = [&](TObjectPtr<UHoamatSynthComponent>& Which, bool bOn, FName Tone, EHoamatSoundGroup Group, float Metres, float Loud, const FVector& Place)
	{
		if (!Which)
		{
			const HoamatDsp::FToneParams* Params = bOn ? FHoamatSoundData::Get().Tones.Find(Tone) : nullptr;
			if (!Params) { return; }
			Which = Subsystem->MakeSynth(GetOwner(), Group, true);
			Which->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
			Which->MakeVoice = [Link = Which->Link, Copy = *Params, Cabin = Data->Cabin, Metres](float Rate)
			{
				return MakeShared<FHoamatToneVoice, ESPMode::ThreadSafe>(Link, Rate, Copy, Cabin, Metres, 5);
			};
		}
		FHoamatControl Held;
		Held.bHold = bOn;
		Held.Space.Distance = static_cast<float>(FVector::Dist(Place, Listener)) / 100;
		Held.Space.Inside = Inside;
		Held.Gain = Loud * FMath::Pow(10 / FMath::Max(Held.Space.Distance, 5.f), 0.85f) * (1 - FMath::SmoothStep(Metres * 0.7f, Metres, Held.Space.Distance));
		Which->SetWorldLocation(Place);
		Which->Link->Send(Held);
		if (!Which->IsActive()) { Which->Start(); }
		if (!bOn && Which->Link->bDone) { Which->Stop(); Which->DestroyComponent(); Which = nullptr; }
	};
	Hold(Horn, State.bHorn, Data->Horn, EHoamatSoundGroup::Engine, 600, 0.35f, PlaceOf(Data->EngineAt * FVector(1.1f, 1, 1)));
	if (State.Siren != SirenName && Siren) { Siren->Stop(); Siren->DestroyComponent(); Siren = nullptr; }
	SirenName = State.Siren;
	Hold(Siren, !State.Siren.IsNone(), State.Siren, EHoamatSoundGroup::Engine, 1800, 0.7f, PlaceOf(FVector(0, 0, 190)));

	const FHoamatBed* Burning = FHoamatSoundData::Get().Beds.Find(TEXT("Fire"));
	if (State.Fire > 0.02f && Burning && !Fire)
	{
		Fire = Subsystem->MakeSynth(GetOwner(), EHoamatSoundGroup::World, true);
		Fire->Link = MakeShared<FHoamatVoiceLink, ESPMode::ThreadSafe>();
		Fire->MakeVoice = [Link = Fire->Link, Copy = Burning->Params](float Rate) { return MakeShared<FHoamatBedVoice, ESPMode::ThreadSafe>(Link, Rate, Copy, 1, 11); };
	}
	if (Fire)
	{
		FHoamatControl Burn;
		const FVector Place = PlaceOf(Data->EngineAt);
		Burn.Space.Distance = static_cast<float>(FVector::Dist(Place, Listener)) / 100;
		Burn.Strength = State.Fire;
		Burn.Gain = State.Fire > 0.02f ? 1.1f * FMath::Min(6 / FMath::Max(Burn.Space.Distance, 2.f), 1.5f) : 0;
		Fire->SetWorldLocation(Place);
		Fire->Link->Send(Burn);
		if (!Fire->IsActive()) { Fire->Start(); }
	}
}

void UHoamatVehicleSound::PlayBody(FName Shot, float Strength)
{
	const HoamatDsp::FShotParams* Params = FHoamatSoundData::Get().Shots.Find(Shot);
	if (!Params) { return; }
	if (Parts.Num() == 0)
	{
		// parked: the door or the boot is a sound at a place
		if (Subsystem) { Subsystem->PlayShot(Shot, GetOwner()->GetActorLocation(), Strength); }
		return;
	}
	const TSharedPtr<FHoamatVoiceLink, ESPMode::ThreadSafe>& Link = Parts[0]->Link;
	++Link->ShotsAlive;
	Link->Shots.Enqueue(FHoamatShotStart{ *Params, Strength, static_cast<uint32>(FMath::Rand()) });
}

void UHoamatVehicleSound::PlayDoor(bool bOpen, float Strength)
{
	if (Data && !Data->Door.IsNone()) { PlayBody(bOpen ? FName(TEXT("DoorOpen")) : Data->Door, Strength); }
}

void UHoamatVehicleSound::Impact(FName Material, float Strength, FVector Where)
{
	if (!Subsystem) { return; }
	ImpactPause = 0.15f;
	Subsystem->PlayImpact(Material, Where, Strength);
}
