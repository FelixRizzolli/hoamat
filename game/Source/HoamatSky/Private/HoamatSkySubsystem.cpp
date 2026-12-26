#include "HoamatSkySubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HoamatClimate.h"
#include "HoamatSkyActor.h"
#include "HoamatSkyData.h"
#include "HoamatSkyLog.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

#define LOCTEXT_NAMESPACE "HoamatSky"

namespace
{
	/** The ground changes slowly, so it is enough to follow it in steps, in hours of the game */
	constexpr float GroundStep = 0.05f;
	/** In the user settings */
	const TCHAR* const SettingsSection = TEXT("HoamatSky");

	FAutoConsoleCommandWithWorldAndArgs TimeCommand(TEXT("Hoamat.Sky.Time"), TEXT("Sets the local time: 2026-10-17T18:05"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FDateTime Time;
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World); Sky && Args.Num() && HoamatAstronomy::ReadTime(Args[0], Time))
			{
				Sky->SetLocalTime(Time);
			}
		}));
	FAutoConsoleCommandWithWorldAndArgs ScaleCommand(TEXT("Hoamat.Sky.TimeScale"), TEXT("Game seconds per real second"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World); Sky && Args.Num())
			{
				Sky->SetTimeScale(FCString::Atof(*Args[0]));
			}
		}));
	FAutoConsoleCommandWithWorldAndArgs WeatherCommand(TEXT("Hoamat.Sky.Weather"), TEXT("Holds a weather, or follows the climate again without a name"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World))
			{
				if (Args.Num())
				{
					Sky->ForceWeather(*Args[0], Args.Num() > 1 ? FCString::Atof(*Args[1]) : 20);
				}
				else
				{
					Sky->ReleaseWeather();
				}
			}
		}));
	FAutoConsoleCommandWithWorldAndArgs PresetCommand(TEXT("Hoamat.Sky.Preset"), TEXT("Applies an entry of presets.json"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World); Sky && Args.Num())
			{
				Sky->ApplyPreset(*Args[0]);
			}
		}));
	FAutoConsoleCommandWithWorldAndArgs QualityCommand(TEXT("Hoamat.Sky.Quality"), TEXT("0 low to 3 epic, -1 as the graphics settings say"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UHoamatSkySubsystem* Sky = UHoamatSkySubsystem::Get(World); Sky && Args.Num())
			{
				Sky->SetQuality(FCString::Atoi(*Args[0]));
			}
		}));
}

UHoamatSkySubsystem::UHoamatSkySubsystem() = default;
UHoamatSkySubsystem::UHoamatSkySubsystem(FVTableHelper& Helper) : Super(Helper) {}
UHoamatSkySubsystem::~UHoamatSkySubsystem() = default;

UHoamatSkySubsystem* UHoamatSkySubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UHoamatSkySubsystem>() : nullptr;
}

bool UHoamatSkySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UHoamatSkySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHoamatSkySubsystem, STATGROUP_Tickables);
}

void UHoamatSkySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Climate = MakeUnique<FHoamatClimate>();
	Data = MakeUnique<FHoamatSkyData>();
	const FString Folder = FPaths::ProjectContentDir() / TEXT("Hoamat/Sky/Data");
	bLoaded = Climate->Load(Folder) && Data->Load(Folder);
	if (!bLoaded)
	{
		UE_LOG(LogHoamatSky, Error, TEXT("Sky data in %s is not valid, the map keeps its own light"), *Folder);
		return;
	}
	TimeScale = GetPreferredTimeScale();
	Seed = Climate->Data().Seed;
	FDateTime Start;
	if (!HoamatAstronomy::ReadTime(Climate->Data().StartTime, Start))
	{
		UE_LOG(LogHoamatSky, Error, TEXT("climate.json: StartTime is not a time"));
		Start = FDateTime(2026, 9, 12, 9);
	}
	SetLocalTime(Start);
}

void UHoamatSkySubsystem::Deinitialize()
{
	StopSky();
	Super::Deinitialize();
}

void UHoamatSkySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (TActorIterator<ASkyAtmosphere>(&InWorld))
	{
		StartSky();
	}
}

void UHoamatSkySubsystem::StartSky()
{
	if (Sky || !bLoaded)
	{
		return;
	}
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags |= RF_Transient;
	Sky = GetWorld()->SpawnActor<AHoamatSky>(Spawn);
	if (Sky)
	{
		Sky->LampShare = Data->Light.LampShare;
		Sky->TakeOver(true);
		SetQuality(Quality);
		Refresh(0, true);
	}
}

void UHoamatSkySubsystem::StopSky()
{
	if (Sky)
	{
		Sky->Destroy();
		Sky = nullptr;
	}
}

// ---- time ----

FDateTime UHoamatSkySubsystem::GetLocalTime() const
{
	return HoamatAstronomy::ToLocal(Utc);
}

void UHoamatSkySubsystem::SetLocalTime(FDateTime Local)
{
	if (!bLoaded)
	{
		return;
	}
	Utc = HoamatAstronomy::ToUtc(Local);
	Ground = Climate->GroundFor(Utc, Seed);
	GroundHours = 0;
	LastHour = Local.GetHour();
	Refresh(0, true);
}

void UHoamatSkySubsystem::SkipHours(float Hours)
{
	if (!bLoaded || Hours <= 0)
	{
		return;
	}
	// a forced weather goes on meanwhile, so the ground has to be followed step by step
	const FDateTime End = Utc + FTimespan::FromHours(Hours);
	while (Utc < End)
	{
		const float Step = FMath::Min(0.25, (End - Utc).GetTotalHours());
		const FHoamatWeatherLook Now = Forced.IsNone() ? Climate->At(Utc, Seed).Look : Look;
		const FHoamatSkyBodies Then = HoamatAstronomy::Compute(Utc, Climate->Data().Latitude, Climate->Data().Longitude);
		Climate->StepGround(Ground, Step, Now, Climate->ValleyTemperature(Utc, Seed, Now), Then.Sun.Elevation);
		Utc += FTimespan::FromHours(Step);
	}
	Refresh(0, true);
}

void UHoamatSkySubsystem::SetTimeScale(float Scale)
{
	TimeScale = FMath::Clamp(Scale, 0.f, 20000.f);
}

TArray<float> UHoamatSkySubsystem::GetTimeScaleChoices() const
{
	return bLoaded ? Climate->Data().TimeScales : TArray<float>();
}

float UHoamatSkySubsystem::GetPreferredTimeScale() const
{
	if (!bLoaded)
	{
		return TimeScale;
	}
	float Scale = 0;
	const bool bChosen = GConfig && GConfig->GetFloat(SettingsSection, TEXT("TimeScale"), Scale, GGameUserSettingsIni);
	return bChosen && Climate->Data().TimeScales.Contains(Scale) ? Scale : Climate->Data().TimeScale;
}

void UHoamatSkySubsystem::SetPreferredTimeScale(float Scale)
{
	if (!bLoaded || !Climate->Data().TimeScales.Contains(Scale))
	{
		UE_LOG(LogHoamatSky, Warning, TEXT("%g is no speed of the clock for the settings"), Scale);
		return;
	}
	SetTimeScale(Scale);
	if (GConfig)
	{
		GConfig->SetFloat(SettingsSection, TEXT("TimeScale"), Scale, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

EHoamatSeason UHoamatSkySubsystem::GetSeason() const
{
	return static_cast<EHoamatSeason>(GetLocalTime().GetMonth() % 12 / 3);
}

bool UHoamatSkySubsystem::IsSunOverMountains() const
{
	return Data && Bodies.Sun.Elevation > Data->HorizonAt(Bodies.Sun.Azimuth);
}

// ---- weather ----

FName UHoamatSkySubsystem::GetWeather() const
{
	return Shown;
}

FText UHoamatSkySubsystem::GetWeatherTitle(FName Weather)
{
	static const TMap<FName, FText> Titles = {
		{ TEXT("Clear"), LOCTEXT("Clear", "Clear") },
		{ TEXT("Fair"), LOCTEXT("Fair", "Fair") },
		{ TEXT("Cloudy"), LOCTEXT("Cloudy", "Cloudy") },
		{ TEXT("Overcast"), LOCTEXT("Overcast", "Overcast") },
		{ TEXT("Rain"), LOCTEXT("Rain", "Rain") },
		{ TEXT("Thunderstorm"), LOCTEXT("Thunderstorm", "Thunderstorm") },
		{ TEXT("ValleyFog"), LOCTEXT("ValleyFog", "Fog in the valley") },
		{ TEXT("Inversion"), LOCTEXT("Inversion", "Haze in the valley") },
		{ TEXT("Snow"), LOCTEXT("Snow", "Snowfall") } };
	const FText* Title = Titles.Find(Weather);
	return Title ? *Title : FText::FromName(Weather);
}

FText UHoamatSkySubsystem::GetPresetTitle(FName Preset)
{
	static const TMap<FName, FText> Titles = {
		{ TEXT("MorningShade"), LOCTEXT("MorningShade", "Morning shade") },
		{ TEXT("SummerNoon"), LOCTEXT("SummerNoon", "Summer noon") },
		{ TEXT("OraAfternoon"), LOCTEXT("OraAfternoon", "Afternoon with the Ora") },
		{ TEXT("GoldenHour"), LOCTEXT("GoldenHour", "Golden hour") },
		{ TEXT("BlueHour"), LOCTEXT("BlueHour", "Blue hour") },
		{ TEXT("FullMoon"), LOCTEXT("FullMoon", "Full moon") },
		{ TEXT("StarryNight"), LOCTEXT("StarryNight", "Starry night") },
		{ TEXT("SteadyRain"), LOCTEXT("SteadyRain", "Steady rain") },
		{ TEXT("SummerStorm"), LOCTEXT("SummerStorm", "Summer thunderstorm") },
		{ TEXT("AfterRain"), LOCTEXT("AfterRain", "After the rain") },
		{ TEXT("SeaOfFog"), LOCTEXT("SeaOfFog", "Sea of fog") },
		{ TEXT("AutumnHaze"), LOCTEXT("AutumnHaze", "Autumn haze") },
		{ TEXT("FirstSnow"), LOCTEXT("FirstSnow", "First snow") },
		{ TEXT("WinterSun"), LOCTEXT("WinterSun", "Winter sun") } };
	const FText* Title = Titles.Find(Preset);
	return Title ? *Title : FText::FromName(Preset);
}

TArray<FName> UHoamatSkySubsystem::GetWeatherNames() const
{
	TArray<FName> Names;
	for (const FHoamatWeatherType& Type : Climate->Types())
	{
		Names.Add(Type.Name);
	}
	return Names;
}

bool UHoamatSkySubsystem::ForceWeather(FName Weather, float Seconds)
{
	if (!bLoaded || Climate->FindType(Weather) == INDEX_NONE)
	{
		UE_LOG(LogHoamatSky, Warning, TEXT("No weather %s"), *Weather.ToString());
		return false;
	}
	ChangeFrom = Look;
	ChangeSeconds = Seconds;
	ChangeTime = 0;
	Forced = Weather;
	Refresh(0, Seconds <= 0);
	return true;
}

void UHoamatSkySubsystem::ReleaseWeather(float Seconds)
{
	if (!Forced.IsNone())
	{
		ChangeFrom = Look;
		ChangeSeconds = Seconds;
		ChangeTime = 0;
		Forced = NAME_None;
		Refresh(0, Seconds <= 0);
	}
}

TArray<FHoamatForecast> UHoamatSkySubsystem::GetForecast(float Hours)
{
	TArray<FHoamatForecast> Out;
	if (!bLoaded)
	{
		return Out;
	}
	const FDateTime End = Utc + FTimespan::FromHours(FMath::Clamp(Hours, 0.f, 24.f * 14));
	for (FDateTime Time = Utc; Time < End;)
	{
		FDateTime From, Until;
		const FHoamatSpell Spell = Climate->SpellAt(Time, Seed, From, Until);
		const FHoamatWeatherNow Middle = Climate->At(From + (Until - From) * 0.5, Seed);
		FHoamatForecast& Entry = Out.AddDefaulted_GetRef();
		Entry.Weather = Climate->Types()[Spell.Type].Name;
		Entry.Title = GetWeatherTitle(Entry.Weather);
		Entry.From = HoamatAstronomy::ToLocal(From);
		Entry.Until = HoamatAstronomy::ToLocal(Until);
		Entry.Temperature = Middle.Temperature;
		Entry.Precipitation = Middle.Look.Precipitation;
		Time = Until + FTimespan::FromSeconds(1);
	}
	return Out;
}

void UHoamatSkySubsystem::Strike(FVector Location, float Strength)
{
	FHoamatLightning Lightning;
	Lightning.Location = Location;
	Lightning.Strength = Strength;
	Lightning.Distance = FVector::Dist(Location, ViewPoint()) / 100;
	Lightning.ThunderDelay = Lightning.Distance / 340;
	if (Sky)
	{
		Sky->Flash(Location, Strength);
	}
	OnLightning.Broadcast(Lightning);
}

// ---- at a point ----

float UHoamatSkySubsystem::GetTemperature(FVector Location) const
{
	return bLoaded ? Climate->TemperatureAt(Location.Z / 100, ValleyTemperature, Look.Inversion) : 15;
}

float UHoamatSkySubsystem::GetSnowLine() const
{
	return bLoaded ? Climate->SnowLine(ValleyTemperature, Look.Inversion) : 5000;
}

FVector UHoamatSkySubsystem::GetMeanWind(FVector Location) const
{
	if (!bLoaded)
	{
		return FVector::ZeroVector;
	}
	const double Height = FMath::Max(0.0, Location.Z / 100 - Climate->Data().ValleyFloor);
	return FVector(Climate->MeanWind(Utc, Look) * (1 + Height / 1200) * 100, 0);
}

FVector UHoamatSkySubsystem::GetWind(FVector Location) const
{
	if (!bLoaded)
	{
		return FVector::ZeroVector;
	}
	const FVector2D Mean = Climate->MeanWind(Utc, Look);
	const double Height = FMath::Max(0.0, Location.Z / 100 - Climate->Data().ValleyFloor);
	// gusts travel with the wind, so neighbouring points feel them one after the other
	const double Along = (Location.X * Mean.X + Location.Y * Mean.Y) / 100 / FMath::Max(1.0, Mean.SizeSquared());
	const float Slow = FMath::PerlinNoise1D((WindTime - Along) / 7) + 0.5f * FMath::PerlinNoise1D((WindTime - Along) / 2.3 + 40);
	const float Turn = FMath::PerlinNoise1D((WindTime - Along) / 11 + 90) * 25;
	const double Strength = FMath::Max(0.0, 1 + Slow * 2 * Look.Gusts) * (1 + Height / 1200);
	const FVector2D Now = Mean.GetRotated(Turn) * Strength * 100;
	return FVector(Now.X, Now.Y, 0);
}

bool UHoamatSkySubsystem::IsSheltered(FVector Location) const
{
	FHitResult Hit;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatRoof), true);
	return GetWorld()->LineTraceSingleByChannel(Hit, Location + FVector(0, 0, 30), Location + FVector(0, 0, 3000), ECC_Visibility, Query);
}

bool UHoamatSkySubsystem::IsIndoors(FVector Location) const
{
	// a room has walls: a bridge, a canopy or a tree has not. Doors and windows may stand open. The player's own vehicle is no room.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HoamatRoom), true);
	if (const APlayerController* Player = GetWorld()->GetFirstPlayerController())
	{
		Query.AddIgnoredActor(Player->GetPawn());
		Query.AddIgnoredActor(Player->GetViewTarget());
	}
	FHitResult Roof;
	if (!GetWorld()->LineTraceSingleByChannel(Roof, Location + FVector(0, 0, 30), Location + FVector(0, 0, 3000), ECC_Visibility, Query))
	{
		return false;
	}
	int32 Walls = 0;
	for (int32 i = 0; i < 8; i++)
	{
		FHitResult Hit;
		Walls += GetWorld()->LineTraceSingleByChannel(Hit, Location, Location + FRotator(0, i * 45 + 11, 0).Vector() * 2000, ECC_Visibility, Query) ? 1 : 0;
	}
	return Walls >= 6;
}

FHoamatSurfaceState UHoamatSkySubsystem::GetSurface(FVector Location, bool bFindRoof) const
{
	FHoamatSurfaceState Out;
	if (!bLoaded)
	{
		return Out;
	}
	Out.Precipitation = Look.Precipitation;
	const float Temperature = GetTemperature(Location);
	if (bFindRoof && IsSheltered(Location))
	{
		Climate->Surface(FHoamatSkyGround(), Location.Z / 100, Temperature, Out);
		Out.Precipitation = 0;
		Out.bSheltered = true;
		return Out;
	}
	Climate->Surface(Ground, Location.Z / 100, Temperature, Out);
	return Out;
}

FHoamatFireWeather UHoamatSkySubsystem::GetFireWeather(FVector Location) const
{
	FHoamatFireWeather Out;
	if (!bLoaded)
	{
		return Out;
	}
	const FHoamatSurfaceState Surface = GetSurface(Location, true);
	const FHoamatClimateData& Set = Climate->Data();
	Out.bSheltered = Surface.bSheltered;
	Out.Wetness = FMath::Max(Surface.Wetness, FMath::Min(1.f, Surface.SnowDepth / 2));
	Out.Wind = GetWind(Location) * (Surface.bSheltered ? 0.3 : 1);
	Out.Damping = Surface.Precipitation * Set.FireLossByRain;
	const float Wind = Out.Wind.Size() / 100;
	Out.Spread = 1 + Wind * Set.FireSpreadByWind;
	const float Dry = FMath::GetMappedRangeValueClamped(FVector2f(0.9f, 0.3f), FVector2f(0.7f, 1.3f), Look.Humidity);
	Out.Ignition = (1 - 0.9f * Out.Wetness) * Dry * (Surface.Precipitation > 0.2f ? 0.4f : 1) * (1 + FMath::Min(Wind, 8.f) * 0.02f);
	return Out;
}

// ---- presets, quality, saving ----

bool UHoamatSkySubsystem::ApplyPreset(FName Name)
{
	const FHoamatSkyPreset* Preset = bLoaded ? Data->Presets.FindByPredicate([Name](const FHoamatSkyPreset& Each) { return Each.Name == Name; }) : nullptr;
	FDateTime Time;
	if (!Preset || !HoamatAstronomy::ReadTime(Preset->Time, Time))
	{
		UE_LOG(LogHoamatSky, Warning, TEXT("No preset %s, or its time is not valid"), *Name.ToString());
		return false;
	}
	Forced = NAME_None;
	ChangeSeconds = 0;
	SetLocalTime(Time);
	for (int32 i = 0; i < FHoamatSkyGround::Bands; i++)
	{
		if (Preset->SnowDepth >= 0)
		{
			const float Height = FHoamatSkyGround::Lowest + i * FHoamatSkyGround::Step;
			const float Depth = Preset->SnowDepth * FMath::SmoothStep(Preset->SnowAbove - 150, Preset->SnowAbove + 250, Height);
			Ground.SnowDepth[i] = Depth;
			Ground.SnowWater[i] = Depth * 1.5f;
		}
		if (Preset->Wetness >= 0)
		{
			Ground.Film[i] = Preset->Wetness * Climate->Data().FilmFull;
		}
		if (Preset->Puddles >= 0)
		{
			Ground.Pool[i] = Preset->Puddles * Climate->Data().PoolFull;
		}
	}
	if (!Preset->Weather.IsNone())
	{
		return ForceWeather(Preset->Weather, 0);
	}
	Refresh(0, true);
	return true;
}

TArray<FName> UHoamatSkySubsystem::GetPresetNames() const
{
	TArray<FName> Names;
	for (const FHoamatSkyPreset& Preset : Data->Presets)
	{
		Names.Add(Preset.Name);
	}
	return Names;
}

void UHoamatSkySubsystem::SetQuality(int32 Level)
{
	if (bLoaded)
	{
		Quality = Level;
		Effects = Shadows = -1;
		FollowQuality();
	}
}

void UHoamatSkySubsystem::FollowQuality()
{
	const auto Read = [this](const TCHAR* Group)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Group);
		return FMath::Clamp(Quality >= 0 || !Variable ? FMath::Max(Quality, 0) : Variable->GetInt(), 0, Data->Qualities.Num() - 1);
	};
	const int32 NewEffects = Read(TEXT("sg.EffectsQuality"));
	const int32 NewShadows = Read(TEXT("sg.ShadowQuality"));
	if (!Sky || (NewEffects == Effects && NewShadows == Shadows))
	{
		return;
	}
	Effects = NewEffects;
	Shadows = NewShadows;
	// the engine counts fog among the shadows, and so do the shadows of the clouds
	const TCHAR* ShadowSize = TEXT("r.VolumetricCloud.ShadowMap.MaxResolution");
	FHoamatSkyQuality Level = Data->Qualities[Effects];
	const FHoamatSkyQuality& Shade = Data->Qualities[Shadows];
	Level.CloudShadowMap = Shade.CloudShadowMap;
	Level.bVolumetricFog = Shade.bVolumetricFog;
	Level.FogReach = Shade.FogReach;
	if (const FString* Size = Shade.Console.Find(ShadowSize))
	{
		Level.Console.Add(ShadowSize, *Size);
	}
	Sky->SetQuality(Level);
	UE_LOG(LogHoamatSky, Display, TEXT("HOAMAT sky quality: effects %d, shadows %d"), Effects, Shadows);
}

FHoamatSkySave UHoamatSkySubsystem::GetSave() const
{
	FHoamatSkySave Save;
	Save.Utc = Utc;
	Save.Seed = Seed;
	Save.Forced = Forced;
	Save.Ground = Ground;
	return Save;
}

void UHoamatSkySubsystem::SetSave(const FHoamatSkySave& Save)
{
	if (!bLoaded || Save.Version != 1 || Save.Utc.GetTicks() == 0)
	{
		UE_LOG(LogHoamatSky, Warning, TEXT("Saved sky is not usable"));
		return;
	}
	Utc = Save.Utc;
	SetTimeScale(GetPreferredTimeScale());
	Seed = Save.Seed;
	Ground = Save.Ground;
	GroundHours = 0;
	Forced = Climate->FindType(Save.Forced) != INDEX_NONE ? Save.Forced : NAME_None;
	ChangeSeconds = 0;
	LastHour = GetLocalTime().GetHour();
	Refresh(0, true);
}

TArray<uint8> UHoamatSkySubsystem::GetSaveBytes() const
{
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, true);
	FObjectAndNameAsStringProxyArchive Archive(Writer, false);
	FHoamatSkySave Save = GetSave();
	FHoamatSkySave::StaticStruct()->SerializeItem(Archive, &Save, nullptr);
	return Bytes;
}

bool UHoamatSkySubsystem::SetSaveBytes(const TArray<uint8>& Bytes)
{
	FMemoryReader Reader(Bytes, true);
	FObjectAndNameAsStringProxyArchive Archive(Reader, false);
	FHoamatSkySave Save;
	FHoamatSkySave::StaticStruct()->SerializeItem(Archive, &Save, nullptr);
	if (Archive.IsError() || Save.Utc.GetTicks() == 0)
	{
		return false;
	}
	SetSave(Save);
	return true;
}

// ---- every frame ----

FVector UHoamatSkySubsystem::ViewPoint() const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	return Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
}

void UHoamatSkySubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bLoaded)
	{
		return;
	}
	FollowQuality();
	const bool bPaused = GetWorld()->IsPaused();
	const float Seconds = bPaused ? 0 : DeltaTime;
	WindTime += Seconds;
	const float GameSeconds = Seconds * TimeScale;
	Utc += FTimespan::FromSeconds(GameSeconds);
	GroundHours += GameSeconds / 3600;
	if (GroundHours >= GroundStep)
	{
		Climate->StepGround(Ground, GroundHours, Look, ValleyTemperature, IsSunOverMountains() ? Bodies.Sun.Elevation : 0);
		GroundHours = 0;
	}
	// a change of weather in photo mode has to go on while the game is paused
	ChangeTime += DeltaTime;
	Refresh(Seconds, false);
	if (!bPaused)
	{
		UpdateLightning(Seconds);
	}

	const int32 Hour = GetLocalTime().GetHour();
	if (Hour != LastHour)
	{
		LastHour = Hour;
		OnHour.Broadcast(Hour);
	}
}

void UHoamatSkySubsystem::Refresh(float RealSeconds, bool bJump)
{
	if (!bLoaded)
	{
		return;
	}
	const FHoamatClimateData& Place = Climate->Data();
	Bodies = HoamatAstronomy::Compute(Utc, Place.Latitude, Place.Longitude);

	FHoamatWeatherNow Now = Climate->At(Utc, Seed);
	if (!Forced.IsNone())
	{
		Now.Type = Climate->FindType(Forced);
		Now.Look = Climate->Types()[Now.Type].Look;
	}
	const float Alpha = ChangeSeconds > 0 ? FMath::SmoothStep(0.f, ChangeSeconds, ChangeTime) : 1;
	Look = Alpha < 1 ? FHoamatWeatherLook::Mix(ChangeFrom, Now.Look, Alpha) : Now.Look;
	ValleyTemperature = Climate->ValleyTemperature(Utc, Seed, Look);
	const FName Name = Climate->Types()[Now.Type].Name;
	if (Name != Shown)
	{
		const FName Before = Shown;
		Shown = Name;
		OnWeatherChanged.Broadcast(Before, Name);
	}

	// behind the mountains only the light of the sky is left
	const float Shade = Bodies.Sun.Elevation > 0 && !IsSunOverMountains() ? 0.22f : 1;
	Lux = HoamatAstronomy::DaylightLux(Bodies.Sun.Elevation) * FMath::Min(Shade, FMath::Lerp(0.16f, 1.f, Look.Sunshine))
		+ HoamatAstronomy::MoonlightLux(Bodies.Moon.Elevation, Bodies.MoonLit) * Look.Sunshine;
	UpdateLamps(RealSeconds, bJump);
	if (!Sky)
	{
		return;
	}

	FHoamatSkyFrame Frame;
	Frame.Bodies = &Bodies;
	Frame.Look = &Look;
	Frame.Ground = &Ground;
	Frame.Light = &Data->Light;
	Frame.Camera = ViewPoint();
	Frame.Lux = Lux;
	Frame.Temperature = GetTemperature(Frame.Camera);
	Frame.SnowShare = Climate->SnowShare(Frame.Temperature);
	Frame.Wind = GetWind(Frame.Camera) / 100;
	// high up blows the wind of the weather, not the wind of the valley
	const FVector2D Aloft = FVector2D(FMath::Sin(FMath::DegreesToRadians(Place.WindTo)), -FMath::Cos(FMath::DegreesToRadians(Place.WindTo))) * (3 + Look.Wind * 2);
	Frame.WindAloft = FVector(Aloft.X, Aloft.Y, 0);
	Frame.LampGlow = LampGlow;
	RoomAge += RealSeconds;
	if (bJump || RoomAge > 0.25f)
	{
		RoomAge = 0;
		bInRoom = IsIndoors(Frame.Camera);
	}
	Indoors = bJump ? (bInRoom ? 1.f : 0.f) : FMath::FInterpConstantTo(Indoors, bInRoom ? 1.f : 0.f, RealSeconds, 1.5f);
	Frame.Indoors = Indoors;
	Frame.YearTime = GetLocalTime().GetDayOfYear() / 365.25f;
	Frame.RealSeconds = RealSeconds;
	Frame.TimeScale = TimeScale;
	Frame.bJump = bJump;
	Sky->Show(Frame);
}

void UHoamatSkySubsystem::UpdateLamps(float RealSeconds, bool bJump)
{
	const FHoamatSkyLight& Set = Data->Light;
	const bool bWanted = bLampsOn && !bJump ? Lux < Set.LampsOffLux : Lux < Set.LampsOnLux;
	if (bWanted != bLampsOn)
	{
		bLampsOn = bWanted;
		OnLampsSwitched.Broadcast(bLampsOn);
	}
	if (bJump)
	{
		LampGlow = bLampsOn ? 1 : 0;
	}
	else
	{
		LampGlow = bLampsOn ? FMath::Min(1.f, LampGlow + RealSeconds / Set.LampWarmUp) : FMath::Max(0.f, LampGlow - RealSeconds * 3);
	}
	if (Sky)
	{
		Sky->ShowLamps(LampGlow > 0);
	}
}

void UHoamatSkySubsystem::UpdateLightning(float RealSeconds)
{
	if (Look.LightningPerMinute < 0.05f)
	{
		NextStrike = -1;
		return;
	}
	if (NextStrike < 0)
	{
		NextStrike = -FMath::Loge(FMath::Max(0.001f, Random.FRand())) * 60 / Look.LightningPerMinute;
	}
	NextStrike -= RealSeconds;
	if (NextStrike >= 0)
	{
		return;
	}
	NextStrike = -1;
	const FVector Camera = ViewPoint();
	const float Distance = FMath::Lerp(60000.f, 800000.f, FMath::Square(Random.FRand()));
	FVector Point = Camera + FRotator(0, Random.FRand() * 360, 0).Vector() * Distance;
	FHitResult Hit;
	Point.Z = Climate->Data().ValleyFloor * 100;
	if (GetWorld()->LineTraceSingleByChannel(Hit, FVector(Point.X, Point.Y, 400000), FVector(Point.X, Point.Y, 0), ECC_Visibility))
	{
		Point = Hit.ImpactPoint;
	}
	Strike(Point, Random.FRandRange(0.5f, 1.4f));
}

#undef LOCTEXT_NAMESPACE
