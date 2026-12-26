#include "HoamatRadioSubsystem.h"

#include "AudioDevice.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatRadioProgramme.h"
#include "HoamatSoundSubsystem.h"
#include "HoamatSynthComponent.h"
#include "HoamatVehicleSound.h"
#include "HoamatVoice.h"

/** One radio in one vehicle */
struct UHoamatRadioSubsystem::FSet
{
	TWeakObjectPtr<AActor> Vehicle;
	TWeakObjectPtr<UHoamatVehicleSound> VehicleSound;
	TWeakObjectPtr<UHoamatSynthComponent> Component;
	TSharedPtr<FHoamatRadioLink, ESPMode::ThreadSafe> Link;
	int32 Station = 0;
	int32 Number = -1;
	double TunedAt = 0;

	void Finish() const
	{
		if (Component.IsValid()) { Component->Stop(); Component->DestroyComponent(); }
	}
};

namespace
{
	constexpr float RadioReach = 70;
	constexpr int32 MaxOtherRadios = 2;
}

bool UHoamatRadioSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatRadioSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatRadioSubsystem, STATGROUP_Tickables);
}

void UHoamatRadioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	Sound = InWorld.GetSubsystem<UHoamatSoundSubsystem>();
	Programme = MakeShared<FHoamatRadioProgramme>(static_cast<uint32>(FMath::Rand()));
	if (Programme->Stations.IsEmpty()) { Programme.Reset(); return; }
	if (Programme->Find(State.Station) == INDEX_NONE) { State.Station = Programme->Stations[0].Id; }
}

void UHoamatRadioSubsystem::SetState(const FHoamatRadioState& To)
{
	State = To;
	if (Programme && Programme->Find(State.Station) == INDEX_NONE) { State.Station = Programme->Stations[0].Id; }
	if (Own) { if (State.bOn) { SetStation(State.Station); } else { TurnOff(); } }
}

void UHoamatRadioSubsystem::AddEvent(FName What)
{
	if (!Sound) { return; }
	const FDateTime Now = Sound->GetConditions().Time;
	// the stations speak about a week at most
	State.Events.RemoveAll([&Now](const FHoamatRadioEvent& Event) { return Event.Time > Now || (Now - Event.Time).GetTotalDays() > 7; });
	if (State.Events.Num() >= 200) { State.Events.RemoveAt(0); }
	State.Events.Add({ What, Now });
}

TSharedPtr<UHoamatRadioSubsystem::FSet> UHoamatRadioSubsystem::MakeSet(AActor* Vehicle, FName Station)
{
	UHoamatVehicleSound* VehicleSound = Vehicle ? Vehicle->FindComponentByClass<UHoamatVehicleSound>() : nullptr;
	const TSharedPtr<const FHoamatVehicleSoundData> Data = VehicleSound ? VehicleSound->GetData() : nullptr;
	const int32 Index = Programme ? Programme->Find(Station) : INDEX_NONE;
	const FAudioDevice* Device = GetWorld()->GetAudioDeviceRaw();
	if (!Data || !Data->bRadio || Index == INDEX_NONE || !Device || !Sound || !Sound->GetGroup(EHoamatSoundGroup::Music)) { return nullptr; }

	const TSharedPtr<FSet> Set = MakeShared<FSet>();
	Set->Vehicle = Vehicle;
	Set->VehicleSound = VehicleSound;
	Set->Station = Index;
	Set->TunedAt = GetWorld()->GetTimeSeconds();
	Set->Link = MakeShared<FHoamatRadioLink, ESPMode::ThreadSafe>();
	UHoamatSynthComponent* Component = Sound->MakeSynth(Vehicle, EHoamatSoundGroup::Music, true, 2);
	Component->Link = Set->Link;
	Component->MakeVoice = [Link = Set->Link, Data](float Rate) { return MakeShared<FHoamatRadioVoice, ESPMode::ThreadSafe>(Link, Rate, Data->Speaker, Data->Cabin); };
	Set->Component = Component;
	return Set;
}

void UHoamatRadioSubsystem::TurnOn(AActor* Vehicle)
{
	State.bOn = true;
	if (Own && Own->Vehicle == Vehicle) { return; }
	if (Own) { Own->Finish(); }
	Own = MakeSet(Vehicle, State.Station);
}

void UHoamatRadioSubsystem::TurnOff()
{
	State.bOn = false;
	if (Own) { Own->Finish(); Own.Reset(); }
}

bool UHoamatRadioSubsystem::IsPlaying() const
{
	return Own.IsValid();
}

void UHoamatRadioSubsystem::SetStation(FName Station)
{
	const int32 Index = Programme ? Programme->Find(Station) : INDEX_NONE;
	if (Index == INDEX_NONE) { return; }
	State.Station = Station;
	if (Own && Own->Station != Index)
	{
		Own->Station = Index;
		Own->Number = -1;
		Own->TunedAt = GetWorld()->GetTimeSeconds();
	}
}

void UHoamatRadioSubsystem::Step(int32 Direction)
{
	if (!Programme || !Sound) { return; }
	const int32 Num = Programme->Stations.Num();
	const int32 From = FMath::Max(Programme->Find(State.Station), 0);
	for (int32 i = 1; i <= Num; ++i)
	{
		const int32 Try = ((From + i * Direction) % Num + Num) % Num;
		if (Programme->IsOnAir(Try, Sound->GetConditions().Time)) { SetStation(Programme->Stations[Try].Id); return; }
	}
}

TArray<FHoamatRadioStationInfo> UHoamatRadioSubsystem::GetStations() const
{
	TArray<FHoamatRadioStationInfo> Out;
	if (!Programme || !Sound) { return Out; }
	for (int32 i = 0; i < Programme->Stations.Num(); ++i)
	{
		const FHoamatRadioStation& Station = Programme->Stations[i];
		FHoamatRadioStationInfo& Info = Out.AddDefaulted_GetRef();
		Info.Id = Station.Id;
		Info.Frequency = Station.Frequency;
		Info.Name = FText::FromString(Station.Name);
		Info.About = FText::FromString(FHoamatRadioProgramme::Pick(Station.About));
		Info.bOnAir = Programme->IsOnAir(i, Sound->GetConditions().Time);
	}
	return Out;
}

void UHoamatRadioSubsystem::SetVehicleRadio(AActor* Vehicle, FName Station)
{
	Others.RemoveAll([Vehicle](const TSharedPtr<FSet>& Set) { if (Set->Vehicle != Vehicle) { return false; } Set->Finish(); return true; });
	if (Station.IsNone() || Others.Num() >= MaxOtherRadios) { return; }
	if (const TSharedPtr<FSet> Set = MakeSet(Vehicle, Station)) { Others.Add(Set); }
}

void UHoamatRadioSubsystem::FindVehicle()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Pawn == LastPawn && (bHasSound || Now < LookAgain)) { return; }
	LookAgain = Now + 0.25;
	const UHoamatVehicleSound* VehicleSound = Pawn ? Pawn->FindComponentByClass<UHoamatVehicleSound>() : nullptr;
	// the sound may be added to a vehicle after the player got in, and its data is known one frame later
	bHasSound = VehicleSound && VehicleSound->GetData();
	LastPawn = Pawn;
	if (bHasSound && State.bOn) { TurnOn(Pawn); }
}

void UHoamatRadioSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!Programme || !Sound) { return; }
	FindVehicle();
	// somebody may turn it off when the subtitle comes
	const TSharedPtr<FSet> Playing = Own;
	if (Playing && !Update(*Playing, true) && Own == Playing) { Own->Finish(); Own.Reset(); }
	Others.RemoveAll([this](const TSharedPtr<FSet>& Set) { if (Update(*Set, false)) { return false; } Set->Finish(); return true; });
}

bool UHoamatRadioSubsystem::Update(FSet& Set, bool bOwn)
{
	UHoamatSynthComponent* Component = Set.Component.Get();
	const UHoamatVehicleSound* VehicleSound = Set.VehicleSound.Get();
	if (!Component || !VehicleSound || !VehicleSound->GetData()) { return false; }
	const FHoamatVehicleSoundData& Data = *VehicleSound->GetData();
	const double Now = GetWorld()->GetTimeSeconds();
	const FHoamatSoundConditions& Conditions = Sound->GetConditions();

	FHoamatRadioNow Know;
	Know.Time = Conditions.Time;
	Know.Celsius = Conditions.Celsius;
	Know.World = &World;
	Know.State = &State;

	// on the dashboard
	const FVector Place = Set.Vehicle->GetActorTransform().TransformPosition(FVector(60, 0, 50));
	const float Metres = static_cast<float>(FVector::Dist(Place, Sound->GetListener())) / 100;
	if (Metres >= RadioReach) { if (Component->IsActive()) { Component->Stop(); } return true; }
	// a new voice knows no music yet
	if (!Component->IsActive()) { Component->Start(); Set.Number = -1; }

	const bool bOnAir = Programme->IsOnAir(Set.Station, Conditions.Time);
	if (!bOnAir) { Set.Number = -1; }
	if (bOnAir)
	{
		const FHoamatRadioEntry& Entry = Programme->At(Set.Station, Now, Know, State.Heard);
		if (Entry.Number != Set.Number)
		{
			Set.Number = Entry.Number;
			const float Late = static_cast<float>(Now - Entry.Start);
			if (const std::shared_ptr<const HoamatDsp::FSong> Score = Programme->ScoreOf(Set.Station, Entry))
			{
				const float Rate = GetWorld()->GetAudioDeviceRaw() ? static_cast<float>(GetWorld()->GetAudioDeviceRaw()->SampleRate) : 48000;
				Set.Link->Pieces.Enqueue(MakeUnique<HoamatDsp::FMusicSynth>(Score, Rate, FMath::Max(Late, 0.f), static_cast<uint32>(Entry.Number)));
			}
			if (bOwn) { Announce(Entry, Late); }
		}
	}

	const float Inside = FMath::Clamp(VehicleSound->GetState().Inside, 0.f, 1.f);
	const FHoamatSurroundings& Around = Sound->GetSurroundings();
	FHoamatControl Control;
	Control.Space.Distance = Metres;
	// the cabin of the engine sound the other way round: here the music is shut in
	Control.Space.Inside = (1 - Inside) * Data.Closed;
	Control.Reception = !bOnAir || Now - Set.TunedAt < 0.45 ? 0.f : (Around.bRoof && Around.Closed > 0.55f ? 0.3f : 1.f);
	const float Volume = bOwn ? State.Volume * State.Volume : 0.8f;
	Control.Gain = Volume * FMath::Lerp(1.2f * 3 / FMath::Max(Metres, 3.f) * (1 - FMath::SmoothStep(RadioReach * 0.6f, RadioReach, Metres)), 1.f, Inside);
	Component->SetWorldLocation(Place);
	Set.Link->Send(Control);
	return true;
}

void UHoamatRadioSubsystem::Announce(const FHoamatRadioEntry& Entry, float Late)
{
	const FHoamatRadioStation& Station = Programme->Stations[Own->Station];
	const FString First = bAsSpoken ? Station.Spoken : FString();
	if (Entry.Kind == FHoamatRadioEntry::EKind::Song)
	{
		OnNowPlaying.Broadcast(FText::FromString(Station.Name), FText::FromString(FHoamatRadioProgramme::Pick(Station.Songs[Entry.Index].Title)));
	}
	else if (Entry.Kind == FHoamatRadioEntry::EKind::Jingle)
	{
		OnSubtitle.Broadcast(FText::FromString(Station.Name), FText::FromString(FHoamatRadioProgramme::Pick(Station.Claim, First)), Entry.Seconds);
	}
	else if (Entry.Kind == FHoamatRadioEntry::EKind::Item)
	{
		const FHoamatRadioItem& Item = Station.Items[Entry.Index];
		const FString* Voice = Station.Voices.Find(Item.Voice);
		OnSubtitle.Broadcast(FText::FromString(Voice ? *Voice : Station.Name), FText::FromString(FHoamatRadioProgramme::Pick(Item.Text, First)), Entry.Seconds - FMath::Max(Late, 0.f));
	}
}

FString UHoamatRadioSubsystem::Describe() const
{
	if (!Own || !Programme) { return TEXT("radio off"); }
	return FString::Printf(TEXT("radio on: %s, entry %d, %d other radios, %d events"), *State.Station.ToString(), Own->Number, Others.Num(), State.Events.Num());
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs RadioCommand(TEXT("Hoamat.Radio"), TEXT("next, off, on, a station such as pergola, or event <name>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UHoamatRadioSubsystem* Radio = World ? World->GetSubsystem<UHoamatRadioSubsystem>() : nullptr;
			if (!Radio) { return; }
			const FString What = Args.Num() > 0 ? Args[0] : FString();
			if (What == TEXT("next")) { Radio->NextStation(); }
			else if (What == TEXT("off")) { Radio->TurnOff(); }
			else if (What == TEXT("on")) { const APlayerController* Player = World->GetFirstPlayerController(); Radio->TurnOn(Player ? Player->GetPawn() : nullptr); }
			else if (What == TEXT("event") && Args.Num() > 1) { Radio->AddEvent(FName(*Args[1])); }
			else if (!What.IsEmpty()) { Radio->SetStation(FName(*What)); }
			UE_LOG(LogHoamatSound, Display, TEXT("%s"), *Radio->Describe());
		}));
}
