#include "HoamatPolice.h"

#include "HoamatMoney.h"
#include "TaskJson.h"

using namespace TaskJson;

namespace
{
	const FName Officer = TEXT("Officer");
	const FName PoliceCar = TEXT("Police");
	const FName SmallCar = TEXT("PoliceSmall");
	const FName CityCar = TEXT("PoliceCity");
	const FName FireEngine = TEXT("FireEngine");
	const FName Ambulance = TEXT("Ambulance");
	const FName FineForgiven = TEXT("fine_forgiven");

	/** An officer walks no further than this, else he takes the small car */
	constexpr float WalksUpTo = 600;
	constexpr float OrderSeconds = 2, SearchSeconds = 18;
	constexpr float SameSeconds = 45, SameMetres = 40;
	constexpr float BlockSeconds = 60, BlockNear = 150, BlockFar = 450;
	constexpr float HandsUpMetres = 45;
	constexpr float RunSpeed = 4;
	/** Between two calls of the loudspeaker */
	constexpr float CallSeconds = 25;
	constexpr float UnitMostSeconds = 240;
	constexpr int32 MostSent = 3;

	bool IsCar(FName Kind) { return Kind != Officer; }

	int32 Euro(const FJsonObject& From, const TCHAR* Field, float Default)
	{
		return FMath::RoundToInt32(Number(From, Field, Default) * 100);
	}
}

bool FHoamatPolice::Read(const FString& Json, const FTaskData& InData, TArray<FString>& Problems)
{
	Data = &InData;
	const FObject Root = Parse(Json);
	if (!Root.IsValid())
	{
		Problems.Add(TEXT("police: not readable as JSON"));
		return false;
	}
	Offences.Reset();
	Steps.Reset();
	Steps.AddDefaulted();
	if (const FObject Found = Object(*Root, TEXT("offences")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FOffence One;
			One.Id = FName(*Entry.Key);
			One.Name = Text(From);
			One.Points = Number(From, TEXT("points"), 0.5f);
			One.Most = Number(From, TEXT("most"), 5);
			One.Fine = Euro(From, TEXT("fine"), 0);
			Offences.Add(One.Id, One);
		}
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*Root, TEXT("steps")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FPoliceStep Step;
		Step.Officers = Int(From, TEXT("officers"));
		Step.Cars = Int(From, TEXT("cars"));
		Step.City = Int(From, TEXT("city"));
		Step.Blocks = Int(From, TEXT("blocks"));
		Step.bTractor = Bool(From, TEXT("tractor"));
		Step.bChase = Bool(From, TEXT("chase"));
		Step.bArrest = Bool(From, TEXT("arrest"));
		Step.bWarnFirst = Bool(From, TEXT("warn_first"));
		Step.FadeSeconds = Number(From, TEXT("fade_seconds"), 40);
		Step.Search = Number(From, TEXT("search"), 150);
		Step.CellMinutes = Int(From, TEXT("cell_minutes"));
		Steps.Add(Step);
	}
	if (Steps.Num() != 6)
	{
		Problems.Add(TEXT("police: there must be five steps"));
		Steps.SetNum(6);
	}
	CarBases = Names(*Root, TEXT("car_bases"));
	CityBases = Names(*Root, TEXT("city_bases"));
	FireBases = Names(*Root, TEXT("fire_bases"));
	AmbulanceBases = Names(*Root, TEXT("ambulance_bases"));
	QuietKinds = Names(*Root, TEXT("quiet_kinds"));
	Station = Name(*Root, TEXT("station"));
	Hospital = Name(*Root, TEXT("hospital"));
	for (const TArray<FName>* Bases : { &CarBases, &CityBases, &FireBases, &AmbulanceBases })
	{
		if (Bases->Num() == 0)
		{
			Problems.Add(TEXT("police: a list of bases is empty"));
		}
		for (const FName& Id : *Bases)
		{
			if (!InData.Place(Id))
			{
				Problems.Add(TEXT("police: unknown place ") + Id.ToString());
			}
		}
	}
	for (const FName& Id : { Station, Hospital })
	{
		if (!InData.Place(Id))
		{
			Problems.Add(TEXT("police: unknown place ") + Id.ToString());
		}
	}
	SightDay = Number(*Root, TEXT("sight_day"), SightDay);
	SightNight = Number(*Root, TEXT("sight_night"), SightNight);
	StopSpeed = Number(*Root, TEXT("stop_speed"), StopSpeed);
	StopSeconds = Number(*Root, TEXT("stop_seconds"), StopSeconds);
	CarReach = Number(*Root, TEXT("car_reach"), CarReach);
	OfficerReach = Number(*Root, TEXT("officer_reach"), OfficerReach);
	Narrow = Number(*Root, TEXT("narrow_road"), Narrow);
	SearchGrowth = Number(*Root, TEXT("search_growth"), SearchGrowth);
	SearchMost = Number(*Root, TEXT("search_most"), SearchMost);
	OutsideFactor = Number(*Root, TEXT("outside_factor"), OutsideFactor);
	LooksFactor = FMath::Max(0.1f, Number(*Root, TEXT("looks_factor"), LooksFactor));
	QuietRadius = Number(*Root, TEXT("quiet_radius"), QuietRadius);
	SurrenderPart = Number(*Root, TEXT("surrender_part"), SurrenderPart);
	ForgetDays = Number(*Root, TEXT("forget_days"), ForgetDays);
	UnitPatience = Number(*Root, TEXT("unit_patience"), UnitPatience);
	MostFine = Euro(*Root, TEXT("most_fine"), 1500);
	TowFee = Euro(*Root, TEXT("tow_fee"), 120);
	HospitalFee = Euro(*Root, TEXT("hospital_fee"), 25);
	HospitalMinutes = Int(*Root, TEXT("hospital_minutes"), HospitalMinutes);
	FireDelay = Number(*Root, TEXT("fire_delay"), FireDelay);
	HurtDelay = Number(*Root, TEXT("hurt_delay"), HurtDelay);
	UnnoticedFactor = Number(*Root, TEXT("unnoticed_factor"), UnnoticedFactor);
	FireWork = Number(*Root, TEXT("fire_work"), FireWork);
	HurtWork = Number(*Root, TEXT("hurt_work"), HurtWork);
	SceneDefault = Number(*Root, TEXT("scene_seconds"), SceneDefault);
	return Problems.Num() == 0;
}

void FHoamatPolice::Init(IPoliceUnits& InUnits, FHoamatMoney& InMoney)
{
	Units = &InUnits;
	Money = &InMoney;
}

void FHoamatPolice::Reset()
{
	DismissAll();
	RemoveBlocks();
	for (const FIncident& One : Incidents)
	{
		if (One.Unit > 0)
		{
			Units->Dismiss(One.Unit);
		}
	}
	Incidents.Reset();
	Charges.Reset();
	Recent.Reset();
	Scenes.Reset();
	News.Reset();
	Attention = 0;
	Phase = EPolicePhase::Calm;
	HiddenFor = FadeTime = StopTime = SceneLeft = 0;
	bSurrendered = bLooksChanged = bWarned = false;
	ArrestCount = HospitalCount = 0;
}

float FHoamatPolice::Random()
{
	Dice ^= Dice << 13;
	Dice ^= Dice >> 17;
	Dice ^= Dice << 5;
	return float(Dice % 10000u) / 10000.f;
}

// --- attention

void FHoamatPolice::SetAttention(float Level)
{
	const int32 Old = Step();
	Attention = FMath::Clamp(Level, 0.f, 5.f);
	const int32 New = Step();
	if (New == Old)
	{
		return;
	}
	FadeTime = 0;
	FPoliceNews& One = News.AddDefaulted_GetRef();
	One.Kind = EPoliceNews::Step;
	One.Step = New;
	One.OldStep = Old;
	if (New > Old && New == 3)
	{
		SayDeed(TEXT("chase"));
	}
	if (New == 0 && Phase != EPolicePhase::Held)
	{
		DismissAll();
		RemoveBlocks();
		bSurrendered = false;
		bLooksChanged = false;
		SetPhase(EPolicePhase::Calm);
	}
	else if (Old == 0 && Phase == EPolicePhase::Calm)
	{
		SetPhase(EPolicePhase::Search);
	}
}

void FHoamatPolice::SetPhase(EPolicePhase NewPhase)
{
	if (Phase == NewPhase)
	{
		return;
	}
	Phase = NewPhase;
	StopTime = 0;
	FPoliceNews& One = News.AddDefaulted_GetRef();
	One.Kind = EPoliceNews::Phase;
	One.Phase = NewPhase;
	One.Step = Step();
}

void FHoamatPolice::SayDeed(const TCHAR* What)
{
	FPoliceNews& One = News.AddDefaulted_GetRef();
	One.Kind = EPoliceNews::Deed;
	One.Scene = FName(What);
	One.At = Player;
}

void FHoamatPolice::PlayScene(const TCHAR* Scene)
{
	FPoliceNews& One = News.AddDefaulted_GetRef();
	One.Kind = EPoliceNews::Scene;
	One.Scene = FName(Scene);
	One.Step = Step();
	One.Seconds = SceneDefault;
}

bool FHoamatPolice::Report(const FPoliceReport& In, int64 Minute)
{
	const FOffence* Found = Offences.Find(In.Offence);
	const bool bOfficer = In.bOfficerSaw || (SeesPlayer() && FVector2D::Distance(In.At, Player) < SightDay);
	if (!Found || Phase == EPolicePhase::Held || (!In.bCalled && !bOfficer))
	{
		return false;
	}
	Now = Minute;
	const float Certainty = bOfficer ? 1.f : FMath::Clamp(In.Certainty, 0.f, 1.f);
	float Gain = Found->Points * (0.4f + 0.12f * FMath::Clamp(In.Severity, 0.f, 10.f)) * (0.35f + 0.65f * Certainty) * (1 + 0.5f * Known);

	// several callers for one deed count once
	FRecent* Same = nullptr;
	for (FRecent& One : Recent)
	{
		if (One.Offence == In.Offence && One.Age < SameSeconds && FVector2D::Distance(One.At, In.At) < SameMetres)
		{
			Same = &One;
		}
	}
	if (Same)
	{
		const float More = FMath::Max(0.f, Gain - Same->Given);
		Same->Given += More;
		Gain = More;
	}
	else
	{
		FRecent One;
		One.Offence = In.Offence;
		One.At = In.At;
		One.Given = Gain;
		Recent.Add(One);
		Charge(In.Offence);
	}

	// "somebody in a car" is enough for a look, not for a hunt
	const float Most = Certainty < 0.3f ? FMath::Min(2.f, Found->Most) : Found->Most;
	const float Before = Attention;
	float Level = Attention < Most ? FMath::Min(Most, Attention + Gain) : Attention + 0.25f * Gain * (Attention < 5 ? 1 : 0);
	if (In.bCalled || bOfficer)
	{
		Level = FMath::Max(1.f, Level);
	}
	if (Before < 1 || bOfficer || Certainty > 0.5f)
	{
		Seen = In.At;
		FadeTime = 0;
		if (!bOfficer)
		{
			HiddenFor = FMath::Max(HiddenFor, 0.1f);
		}
	}
	if (bOfficer)
	{
		bLooksChanged = false;
	}
	SetAttention(Level);
	return true;
}

void FHoamatPolice::Charge(FName Offence)
{
	for (FCharge& One : Charges)
	{
		if (One.Offence == Offence)
		{
			One.Count += 1;
			One.Minute = Now;
			return;
		}
	}
	FCharge One;
	One.Offence = Offence;
	One.Count = 1;
	One.Minute = Now;
	Charges.Add(One);
}

int32 FHoamatPolice::FineNow() const
{
	float Sum = 0;
	for (const FCharge& One : Charges)
	{
		const FOffence* Found = Offences.Find(One.Offence);
		// the second time costs half, so that a long evening does not ruin anybody
		for (int32 i = 0; Found && i < FMath::Min(One.Count, 6); ++i)
		{
			Sum += float(Found->Fine) * FMath::Pow(0.5f, float(i));
		}
	}
	return FMath::Min(MostFine, FMath::RoundToInt32(Sum * (bSurrendered ? SurrenderPart : 1)));
}

void FHoamatPolice::ForgetOld()
{
	for (int32 i = Charges.Num() - 1; i >= 0; --i)
	{
		if (Now - Charges[i].Minute > int64(ForgetDays * 1440))
		{
			Charges.RemoveAt(i);
		}
	}
}

void FHoamatPolice::Surrender()
{
	if (Step() > 0 && Phase != EPolicePhase::Held && Phase != EPolicePhase::Stop)
	{
		bSurrendered = true;
	}
}

void FHoamatPolice::ChangeLooks()
{
	if (HiddenFor > 0)
	{
		bLooksChanged = true;
	}
}

float FHoamatPolice::SearchRadius() const
{
	return Step() == 0 ? 0 : FMath::Min(SearchMost, StepRule(Step()).Search + SearchGrowth * HiddenFor);
}

float FHoamatPolice::Fading() const
{
	return Step() == 0 ? 0 : FMath::Clamp(FadeTime / StepRule(Step()).FadeSeconds, 0.f, 1.f);
}

// --- units

bool FHoamatPolice::IsQuiet(const FVector2D& At) const
{
	for (const TPair<FName, FTaskPlace>& Place : Data->Places)
	{
		if (QuietKinds.Contains(Place.Value.Kind) && FVector2D::Distance(Place.Value.At, At) < QuietRadius)
		{
			return true;
		}
	}
	return false;
}

FVector2D FHoamatPolice::Nearest(const TArray<FName>& Bases, const FVector2D& To) const
{
	FVector2D Best = To;
	double Far = 1e12;
	for (const FName& Id : Bases)
	{
		const FTaskPlace* Place = Data->Place(Id);
		if (Place && FVector2D::Distance(Place->At, To) < Far)
		{
			Far = FVector2D::Distance(Place->At, To);
			Best = Place->At;
		}
	}
	return Best;
}

void FHoamatPolice::DismissAll()
{
	for (const FUnit& One : Out)
	{
		Units->Dismiss(One.Id);
	}
	Out.Reset();
}

void FHoamatPolice::RemoveBlocks()
{
	for (const FBlock& One : Blocks)
	{
		Units->SetBlock(One.At, One.What, false);
	}
	Blocks.Reset();
}

void FHoamatPolice::ArrangeUnits(const FPoliceView& View)
{
	const FPoliceStep& Rule = StepRule(Step());
	const float Width = Units->RoadWidth(Seen);
	const bool bOffRoad = Width <= 0;

	TMap<FName, int32> Wanted;
	Wanted.Add(CityCar, Rule.City);
	const FVector2D Base = Nearest(CarBases, Seen);
	// the village policeman comes on foot, if it is not far; a second one gets out where no car can go
	const bool bWalks = FVector2D::Distance(Base, Seen) < WalksUpTo;
	Wanted.Add(Officer, (bWalks ? Rule.Officers : 0) + (bOffRoad && Step() >= 2 ? 1 : 0));
	const int32 Cars = Rule.Cars + (bWalks ? 0 : Rule.Officers);
	const bool bSmall = bOffRoad || Width < Narrow || Step() == 1;
	// what is on its way stays, whatever its size
	int32 Small = 0, Large = 0;
	for (const FUnit& One : Out)
	{
		Small += One.Kind == SmallCar ? 1 : 0;
		Large += One.Kind == PoliceCar ? 1 : 0;
	}
	Wanted.Add(SmallCar, bSmall ? FMath::Max(0, Cars - Large) : FMath::Min(Small, Cars));
	Wanted.Add(PoliceCar, bSmall ? FMath::Min(Large, Cars) : FMath::Max(0, Cars - Small));

	for (const TPair<FName, int32>& Kind : Wanted)
	{
		int32 There = 0;
		for (int32 i = Out.Num() - 1; i >= 0; --i)
		{
			if (Out[i].Kind == Kind.Key && ++There > Kind.Value)
			{
				Units->Dismiss(Out[i].Id);
				Out.RemoveAt(i);
			}
		}
		for (; There < Kind.Value; ++There)
		{
			FUnitOrder Order;
			Order.Kind = Kind.Key;
			Order.To = Seen;
			Order.bBlueLight = Step() >= 2;
			// out of a car that is already there, else from the station
			Order.From = Kind.Key == CityCar ? Nearest(CityBases, Seen) : Base;
			if (Kind.Key == Officer && !bWalks)
			{
				bool bCarThere = false;
				for (const FUnit& One : Out)
				{
					const FUnitSeen Car = Units->Get(One.Id);
					if (IsCar(One.Kind) && !Car.bLost && FVector2D::Distance(Car.At, Seen) < 120)
					{
						Order.From = Car.At;
						bCarThere = true;
					}
				}
				if (!bCarThere)
				{
					break;
				}
			}
			FUnit One;
			One.Id = Units->Send(Order);
			One.Kind = Kind.Key;
			if (One.Id <= 0)
			{
				break;
			}
			Out.Add(One);
		}
	}
}

void FHoamatPolice::WatchUnits(float Seconds, const FPoliceView& View)
{
	const float Speed = float(View.Velocity.Size());
	const float Sight = View.bDark ? SightNight : SightDay;
	bool bSeen = false, bReached = false, bCanTalk = false;
	for (int32 i = Out.Num() - 1; i >= 0; --i)
	{
		FUnit& One = Out[i];
		const FUnitSeen Now_ = Units->Get(One.Id);
		One.Age += Seconds;
		One.SinceOrder += Seconds;
		One.Lost = Now_.bLost ? One.Lost + Seconds : 0;
		if (One.Lost > UnitPatience)
		{
			// wrecked or stuck: another one is sent by ArrangeUnits
			Units->Dismiss(One.Id);
			Out.RemoveAt(i);
			continue;
		}
		const float Far = float(FVector2D::Distance(Now_.At, View.Player));
		const bool bSees = !Now_.bLost && Now_.bSeesPlayer && Far < Sight;
		bSeen |= bSees;
		bReached |= bSees && Far < (IsCar(One.Kind) ? CarReach : OfficerReach);
		bCanTalk |= bSees && Far < HandsUpMetres;

		const bool bFollow = Phase == EPolicePhase::Chase;
		const bool bNewPoint = Phase == EPolicePhase::Search && (One.SinceOrder > SearchSeconds || (Now_.bThere && One.SinceOrder > 4));
		if (One.SinceOrder > OrderSeconds && ((bFollow != One.bFollows && Phase != EPolicePhase::Stop) || bNewPoint))
		{
			FUnitOrder Order;
			Order.Kind = One.Kind;
			Order.bFollow = bFollow;
			Order.bBlueLight = Step() >= 2 && !IsQuiet(View.Player);
			const float Angle = 2 * UE_PI * Random();
			const float Reach = One.Age < SearchSeconds ? 0 : SearchRadius() * FMath::Sqrt(Random());
			Order.To = Seen + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Reach;
			Units->Change(One.Id, Order);
			One.bFollows = bFollow;
			One.SinceOrder = 0;
		}
	}

	if (bSeen)
	{
		Seen = View.Player;
		HiddenFor = 0;
		FadeTime = 0;
		bLooksChanged = false;
		SetPhase(Phase == EPolicePhase::Stop ? EPolicePhase::Stop : EPolicePhase::Chase);
		SinceCall += Seconds;
		if (Phase == EPolicePhase::Chase && Step() >= 2 && Speed > RunSpeed && SinceCall > CallSeconds)
		{
			SinceCall = 0;
			PlayScene(TEXT("pursuit"));
		}
	}
	else
	{
		HiddenFor += Seconds;
		if (Phase == EPolicePhase::Chase && HiddenFor > 4)
		{
			SetPhase(EPolicePhase::Search);
			PlayScene(TEXT("lost_sight"));
		}
	}

	if (Phase == EPolicePhase::Stop)
	{
		StopTime -= Seconds;
		if (Speed > RunSpeed && StopTime > 0.5f)
		{
			PlayScene(TEXT("resist"));
			Report({ TEXT("Escape"), View.Player, 5, 1, false, true }, View.Minute);
			SetPhase(EPolicePhase::Chase);
		}
		else if (StopTime <= 0)
		{
			Talk();
		}
		return;
	}
	if ((bReached && Speed < StopSpeed) || (bSurrendered && bCanTalk && Speed < StopSpeed))
	{
		StopTime += Seconds;
	}
	else
	{
		StopTime = FMath::Max(0.f, StopTime - Seconds);
	}
	if (StopTime < (bSurrendered ? 0.5f : StopSeconds))
	{
		return;
	}
	if (StepRule(Step()).bArrest)
	{
		Arrest(View);
	}
	else
	{
		SetPhase(EPolicePhase::Stop);
		PlayScene(Step() >= 2 ? TEXT("stop") : TEXT("warn"));
		StopTime = News.Last().Seconds;
	}
}

void FHoamatPolice::ArrangeBlocks(const FPoliceView& View)
{
	const FPoliceStep& Rule = StepRule(Step());
	for (int32 i = Blocks.Num() - 1; i >= 0; --i)
	{
		// behind the player it is of no use any more
		if (Blocks[i].Age > BlockSeconds && FVector2D::Distance(Blocks[i].At, View.Player) > BlockFar)
		{
			Units->SetBlock(Blocks[i].At, Blocks[i].What, false);
			Blocks.RemoveAt(i);
		}
	}
	if (Phase != EPolicePhase::Chase || View.Vehicle.IsNone() || Blocks.Num() >= Rule.Blocks)
	{
		return;
	}
	FBlock One;
	if (!Units->FindBlock(View.Player, View.Velocity, BlockNear, BlockFar, One.At) || IsQuiet(One.At))
	{
		return;
	}
	for (const FBlock& Other : Blocks)
	{
		if (FVector2D::Distance(Other.At, One.At) < 80)
		{
			return;
		}
	}
	// in a narrow lane a farmer helps with his tractor
	One.What = Rule.bTractor && Units->RoadWidth(One.At) < 1.6f * Narrow ? FName(TEXT("Tractor")) : PoliceCar;
	Units->SetBlock(One.At, One.What, true);
	Blocks.Add(One);
	PlayScene(TEXT("roadblock"));
}

// --- talk, arrest, hospital

void FHoamatPolice::Talk()
{
	const FPoliceStep& Rule = StepRule(Step());
	if (Rule.bWarnFirst && !bWarned)
	{
		bWarned = true;
	}
	else
	{
		const int32 Fine = Money->UsePerk(FineForgiven) ? 0 : FineNow();
		Money->Charge(TEXT("fine"), Fine);
		PlayScene(TEXT("fine"));
		News.Last().Cents = Fine;
	}
	Charges.Reset();
	HiddenFor = 0;
	SetAttention(0);
}

FPoliceNews& FHoamatPolice::Queue(EPoliceNews Kind, const TCHAR* Scene)
{
	FPoliceNews& One = Scenes.AddDefaulted_GetRef();
	One.Kind = Kind;
	One.Step = Step();
	if (Scene)
	{
		One.Scene = FName(Scene);
		One.Seconds = Kind == EPoliceNews::Scene ? SceneDefault : 0;
	}
	return One;
}

void FHoamatPolice::Arrest(const FPoliceView& View)
{
	const int32 Fine = FineNow();
	const int32 Cell = StepRule(Step()).CellMinutes;
	ArrestCount += 1;
	Scenes.Reset();
	SetPhase(EPolicePhase::Held);
	if (bSurrendered)
	{
		Queue(EPoliceNews::Scene, TEXT("surrender"));
	}
	Queue(EPoliceNews::Scene, TEXT("arrest"));
	Queue(EPoliceNews::Scene, TEXT("search"));
	Queue(EPoliceNews::Confiscate, TEXT("forbidden"));
	Queue(EPoliceNews::Move).Place = Station;
	Queue(EPoliceNews::Scene, TEXT("station"));
	Queue(EPoliceNews::Scene, TEXT("cell"));
	Queue(EPoliceNews::Skip).Minutes = Cell;
	Queue(EPoliceNews::Scene, TEXT("fine")).Cents = Fine;
	if (!View.Vehicle.IsNone())
	{
		Queue(EPoliceNews::Scene, TEXT("car_back")).Cents = TowFee;
		FPoliceNews& Towed = Queue(EPoliceNews::Towed);
		Towed.Place = Station;
		Towed.Scene = View.Vehicle;
	}
	Queue(EPoliceNews::Scene, ArrestCount >= 3 ? TEXT("release_again") : TEXT("release"));
	Queue(EPoliceNews::Released).Place = Station;
	Queue(EPoliceNews::Scene, TEXT("radio_after")).Seconds = 0;
	SceneLeft = 0;
	DismissAll();
	RemoveBlocks();
	SayDeed(TEXT("police"));
}

void FHoamatPolice::KnockedOut(const FVector2D& At)
{
	if (Phase == EPolicePhase::Held)
	{
		return;
	}
	HospitalCount += 1;
	Scenes.Reset();
	SetPhase(EPolicePhase::Held);
	Queue(EPoliceNews::Scene, TEXT("ambulance"));
	Queue(EPoliceNews::Move).Place = Hospital;
	Queue(EPoliceNews::Skip).Minutes = HospitalMinutes;
	Queue(EPoliceNews::Scene, TEXT("hospital_wake"));
	Queue(EPoliceNews::Scene, HospitalCount >= 3 ? TEXT("hospital_again") : TEXT("hospital_doctor"));
	Queue(EPoliceNews::Scene, TEXT("hospital_bill")).Cents = HospitalFee;
	Queue(EPoliceNews::Scene, TEXT("hospital_release"));
	Queue(EPoliceNews::Released).Place = Hospital;
	SceneLeft = 0;
	DismissAll();
	RemoveBlocks();
}

void FHoamatPolice::TickScenes(float Seconds)
{
	SceneLeft -= Seconds;
	while (SceneLeft <= 0 && Scenes.Num() > 0)
	{
		FPoliceNews One = Scenes[0];
		Scenes.RemoveAt(0);
		SceneLeft = One.Seconds;
		if (One.Cents > 0)
		{
			const bool bForgiven = One.Scene == TEXT("fine") && Money->UsePerk(FineForgiven);
			One.Cents = bForgiven ? 0 : One.Cents;
			Money->Charge(One.Scene == TEXT("fine") ? TEXT("fine") : One.Scene == TEXT("car_back") ? TEXT("towing") : TEXT("hospital"), One.Cents);
		}
		if (One.Kind == EPoliceNews::Released)
		{
			// what the hospital does not know stays open with the police until it is forgotten
			if (One.Place == Station)
			{
				Charges.Reset();
			}
			bSurrendered = false;
			bLooksChanged = false;
			Recent.Reset();
			HiddenFor = 0;
			Phase = EPolicePhase::Search;
			SetAttention(0);
			SetPhase(EPolicePhase::Calm);
			SinceCall = 1000;
		}
		News.Add(One);
	}
}

// --- fire brigade and ambulance

void FHoamatPolice::ReportFire(int32 Id, const FVector2D& At, float Size, bool bNoticed)
{
	for (FIncident& One : Incidents)
	{
		if (One.bFire && (One.Id == Id || FVector2D::Distance(One.At, At) < SameMetres))
		{
			// one engine for all that burns there
			One.Work = FMath::Min(4 * FireWork, One.Work + 0.2f * FireWork * Size);
			One.Wait = bNoticed ? FMath::Min(One.Wait, FireDelay) : One.Wait;
			return;
		}
	}
	FIncident One;
	One.Id = Id;
	One.bFire = true;
	One.At = At;
	One.Wait = FireDelay * (bNoticed ? 1 : UnnoticedFactor);
	One.Work = FireWork * FMath::Clamp(Size, 0.3f, 4.f);
	Incidents.Add(One);
}

bool FHoamatPolice::ReportHurt(int32 Id, const FVector2D& At, bool bChild, bool bNoticed)
{
	if (bChild)
	{
		return false;
	}
	for (const FIncident& One : Incidents)
	{
		if (!One.bFire && One.Id == Id)
		{
			return true;
		}
	}
	FIncident One;
	One.Id = Id;
	One.At = At;
	One.Wait = HurtDelay * (bNoticed ? 1 : UnnoticedFactor);
	One.Work = HurtWork;
	Incidents.Add(One);
	return true;
}

void FHoamatPolice::TickIncidents(float Seconds)
{
	for (int32 i = Incidents.Num() - 1; i >= 0; --i)
	{
		FIncident& One = Incidents[i];
		bool bDone = false;
		if (One.Unit <= 0)
		{
			One.Wait -= Seconds;
			if (One.Wait > 0)
			{
				continue;
			}
			if (One.Sent >= MostSent)
			{
				// no way for the engine: neighbours with buckets, or the helpers come on foot
				bDone = true;
			}
			else
			{
				FUnitOrder Order;
				Order.Kind = One.bFire ? FireEngine : Ambulance;
				Order.To = One.At;
				Order.From = Nearest(One.bFire ? FireBases : AmbulanceBases, One.At);
				One.Unit = Units->Send(Order);
				One.Sent += 1;
				One.Lost = 0;
				One.Wait = One.Unit > 0 ? UnitMostSeconds : UnitPatience;
			}
		}
		else
		{
			const FUnitSeen Now_ = Units->Get(One.Unit);
			if (Now_.bFinished)
			{
				bDone = true;
			}
			else if (Now_.bThere)
			{
				// a crew that really works says itself when it is done; the crew has a time limit of its own
				One.Work -= Now_.bWorking ? 0 : Seconds;
				bDone = One.Work <= 0;
			}
			else
			{
				One.Wait -= Seconds;
				One.Lost = Now_.bLost ? One.Lost + Seconds : 0;
				if (One.Lost > UnitPatience || One.Wait <= 0)
				{
					Units->Dismiss(One.Unit);
					One.Unit = 0;
					One.Wait = 5;
				}
			}
		}
		if (bDone)
		{
			FPoliceNews& Said = News.AddDefaulted_GetRef();
			Said.Kind = One.bFire ? EPoliceNews::FireOut : EPoliceNews::PickedUp;
			Said.Id = One.Id;
			Said.At = One.At;
			if (One.Unit > 0)
			{
				Units->Dismiss(One.Unit);
			}
			Incidents.RemoveAt(i);
		}
	}
}

// --- every frame

void FHoamatPolice::Tick(float Seconds, const FPoliceView& View)
{
	Now = View.Minute;
	Player = View.Player;
	Vehicle = View.Vehicle;
	TickIncidents(Seconds);
	for (int32 i = Recent.Num() - 1; i >= 0; --i)
	{
		Recent[i].Age += Seconds;
		if (Recent[i].Age > SameSeconds)
		{
			Recent.RemoveAt(i);
		}
	}
	if (Phase == EPolicePhase::Held)
	{
		TickScenes(Seconds);
		return;
	}
	if (Step() == 0)
	{
		Attention = FMath::Max(0.f, Attention - Seconds / 60);
		if (Charges.Num() > 0)
		{
			ForgetOld();
		}
		return;
	}
	Clock += Seconds;
	for (FBlock& One : Blocks)
	{
		One.Age += Seconds;
	}
	if (Clock > 1)
	{
		Clock = 0;
		ArrangeUnits(View);
		ArrangeBlocks(View);
	}
	WatchUnits(Seconds, View);
	if (Phase != EPolicePhase::Search || HiddenFor < 3)
	{
		return;
	}
	const bool bOutside = FVector2D::Distance(View.Player, Seen) > SearchRadius();
	FadeTime += Seconds * (bOutside ? OutsideFactor : 1) / (bLooksChanged ? LooksFactor : 1);
	if (FadeTime > StepRule(Step()).FadeSeconds)
	{
		SetAttention(float(Step() - 1));
	}
}

// --- save

void FHoamatPolice::Save(FJsonObject& To) const
{
	// an arrest is not saved in the middle: afterwards he is free and has paid
	const bool bHeld = Phase == EPolicePhase::Held;
	To.SetNumberField(TEXT("attention"), bHeld ? 0 : Attention);
	To.SetNumberField(TEXT("hidden"), FMath::Max(0.1f, HiddenFor));
	To.SetNumberField(TEXT("fade"), FadeTime);
	To.SetArrayField(TEXT("seen"), Values(Seen));
	To.SetNumberField(TEXT("arrests"), ArrestCount);
	To.SetNumberField(TEXT("hospital"), HospitalCount);
	To.SetBoolField(TEXT("warned"), bWarned);
	FValues Lines, Open;
	for (const FCharge& One : Charges)
	{
		const FObject Line = MakeShared<FJsonObject>();
		SetName(*Line, TEXT("offence"), One.Offence);
		Line->SetNumberField(TEXT("count"), One.Count);
		Line->SetNumberField(TEXT("minute"), double(One.Minute));
		Lines.Add(Value(Line));
	}
	for (const FIncident& One : Incidents)
	{
		const FObject Line = MakeShared<FJsonObject>();
		Line->SetNumberField(TEXT("id"), One.Id);
		Line->SetBoolField(TEXT("fire"), One.bFire);
		Line->SetArrayField(TEXT("at"), Values(One.At));
		Line->SetNumberField(TEXT("work"), One.Work);
		Open.Add(Value(Line));
	}
	To.SetArrayField(TEXT("charges"), Lines);
	To.SetArrayField(TEXT("incidents"), Open);
}

void FHoamatPolice::Load(const FJsonObject* In)
{
	Reset();
	if (!In)
	{
		return;
	}
	Attention = FMath::Clamp(Number(*In, TEXT("attention")), 0.f, 5.f);
	HiddenFor = FMath::Max(0.1f, Number(*In, TEXT("hidden")));
	FadeTime = Number(*In, TEXT("fade"));
	Seen = Point(Array(*In, TEXT("seen")));
	ArrestCount = Int(*In, TEXT("arrests"));
	HospitalCount = Int(*In, TEXT("hospital"));
	bWarned = Bool(*In, TEXT("warned"));
	Phase = Step() > 0 ? EPolicePhase::Search : EPolicePhase::Calm;
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("charges")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FCharge One;
		One.Offence = Name(From, TEXT("offence"));
		One.Count = Int(From, TEXT("count"));
		One.Minute = int64(Double(From, TEXT("minute")));
		Charges.Add(One);
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("incidents")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FIncident One;
		One.Id = Int(From, TEXT("id"));
		One.bFire = Bool(From, TEXT("fire"));
		One.At = Point(Array(From, TEXT("at")));
		One.Work = Number(From, TEXT("work"));
		One.Wait = 5;
		Incidents.Add(One);
	}
}
