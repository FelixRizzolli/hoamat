#include "HoamatRepair.h"

#include "TaskJson.h"

using namespace TaskJson;

namespace
{
	/** Minutes of the game that are worked through at once */
	constexpr int32 Slice = 10;
	/** After a longer sleep than this nobody can tell the difference */
	constexpr int64 MostMinutes = 60 * 1440;
	/** Of the guilt when somebody finds the damage, but nobody saw who it was */
	constexpr float ComplaintPart = 0.3f;
}

bool FHoamatRepair::Read(const FString& Json, const FTaskData& InData, TArray<FString>& Problems)
{
	Data = &InData;
	const FObject Root = Parse(Json);
	if (!Root.IsValid())
	{
		Problems.Add(TEXT("repair: not readable as JSON"));
		return false;
	}
	Kinds.Reset();
	Crews.Reset();
	GuiltPerDay = Number(*Root, TEXT("guilt_per_day"), GuiltPerDay);
	JoinMetres = Number(*Root, TEXT("join_metres"), JoinMetres);
	PaidFactor = Number(*Root, TEXT("paid_factor"), PaidFactor);
	if (const FObject Found = Object(*Root, TEXT("crews")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FRepairCrew One;
			One.Id = FName(*Entry.Key);
			One.Name = Text(From);
			One.From = Time(String(From, TEXT("from")));
			One.To = Time(String(From, TEXT("to")));
			One.bWeekend = Bool(From, TEXT("weekend"));
			One.Teams = Int(From, TEXT("teams"), 1);
			One.Vehicle = Name(From, TEXT("vehicle"));
			One.Prop = Name(From, TEXT("prop"));
			if (One.From < 0 || One.To <= One.From || One.Teams < 1)
			{
				Problems.Add(TEXT("repair: working hours or teams of ") + One.Id.ToString());
			}
			Crews.Add(One.Id, One);
		}
	}
	if (const FObject Found = Object(*Root, TEXT("kinds")); Found.IsValid())
	{
		for (const auto& Entry : Found->Values)
		{
			const FJsonObject& From = *Entry.Value->AsObject();
			FRepairKind One;
			One.Id = FName(*Entry.Key);
			One.Name = Text(From);
			One.Crew = Name(From, TEXT("crew"));
			One.SecureHours = Number(From, TEXT("secure_hours"), One.SecureHours);
			One.WaitHours = Number(From, TEXT("wait_hours"), One.WaitHours);
			One.Minutes = FMath::Max(1, Int(From, TEXT("minutes"), One.Minutes));
			One.Cents = FMath::RoundToInt32(Number(From, TEXT("euro")) * 100);
			One.Guilt = Number(From, TEXT("guilt"), One.Guilt);
			One.Deed = Name(From, TEXT("deed"));
			if (!Crews.Contains(One.Crew))
			{
				Problems.Add(TEXT("repair: nobody mends ") + One.Id.ToString());
			}
			Kinds.Add(One.Id, One);
		}
	}
	return Problems.Num() == 0;
}

void FHoamatRepair::Reset(int64 Minute)
{
	Sites.Reset();
	Guilt.Reset();
	News.Reset();
	Done = Minute;
	LastId = 0;
}

FName FHoamatRepair::TownAt(const FVector2D& At) const
{
	FName Town;
	double Far = 1e12;
	for (const TPair<FName, FTaskPlace>& Place : Data->Places)
	{
		const double Metres = FVector2D::Distance(Place.Value.At, At);
		if (Metres < Far)
		{
			Far = Metres;
			Town = Place.Value.Town;
		}
	}
	return Town;
}

const FRepairSite* FHoamatRepair::Find(int32 Site) const
{
	for (const FRepairSite& One : Sites)
	{
		if (One.Id == Site)
		{
			return &One;
		}
	}
	return nullptr;
}

void FHoamatRepair::SetStage(FRepairSite& Site, ERepairStage Stage)
{
	if (Site.Stage == Stage)
	{
		return;
	}
	Site.Stage = Stage;
	FRepairNews& One = News.AddDefaulted_GetRef();
	One.Site = Site.Id;
	One.Stage = Stage;
	One.Kind = Site.Kind;
	One.At = Site.At;
	if (Stage == ERepairStage::Whole)
	{
		One.Things = Site.Things;
	}
}

int32 FHoamatRepair::Broke(FName Kind, int64 Thing, const FVector2D& At, int64 Minute, bool bPlayerSeen, bool bByPlayer)
{
	const FRepairKind* Rule = Kinds.Find(Kind);
	if (!Rule)
	{
		return 0;
	}
	FRepairSite* Site = nullptr;
	for (FRepairSite& One : Sites)
	{
		if (Thing != 0 && One.Things.Contains(Thing))
		{
			return One.Id;
		}
		// not while they are already working there: they finish what they came for
		if (One.Kind == Kind && One.Stage != ERepairStage::Working && FVector2D::Distance(One.At, At) < JoinMetres)
		{
			Site = &One;
		}
	}
	if (!Site)
	{
		Site = &Sites.AddDefaulted_GetRef();
		Site->Id = ++LastId;
		Site->Kind = Kind;
		Site->Town = TownAt(At);
		Site->At = At;
		Site->Broke = Minute;
		SetStage(*Site, ERepairStage::Broken);
	}
	if (Thing != 0)
	{
		Site->Things.Add(Thing);
	}
	Site->Count += 1;
	// ten posts in a row are not ten times the work
	Site->Left += float(Rule->Minutes) * (Site->Count > 1 ? 0.35f : 1);
	const float More = Rule->Guilt * (Site->Count > 1 ? 0.35f : 1);
	if (bPlayerSeen)
	{
		Site->Guilt += More;
		float& Town = Guilt.FindOrAdd(Site->Town);
		Town = FMath::Min(100.f, Town + More);
	}
	else if (bByPlayer)
	{
		Site->Hidden += More;
	}
	return Site->Id;
}

TArray<int32> FHoamatRepair::Witnessed(const FVector2D& At, float Metres, int64 Minute, int32 Minutes, float Certainty)
{
	TArray<int32> Out;
	for (FRepairSite& One : Sites)
	{
		if (One.Hidden > 0 && Minute - One.Broke <= Minutes && FVector2D::Distance(One.At, At) <= Metres)
		{
			if (One.Guilt == 0)
			{
				Out.Add(One.Id);
			}
			Blame(One, FMath::Clamp(Certainty, 0.3f, 1.f));
		}
	}
	return Out;
}

void FHoamatRepair::Blame(FRepairSite& Site, float Part)
{
	if (Site.Hidden <= 0)
	{
		return;
	}
	const float More = Site.Hidden * Part;
	Site.Hidden = 0;
	Site.Guilt += More;
	float& Town = Guilt.FindOrAdd(Site.Town);
	Town = FMath::Min(100.f, Town + More);
}

int32 FHoamatRepair::CostOf(int32 Site) const
{
	const FRepairSite* One = Find(Site);
	return One && !One->bPaid ? FMath::RoundToInt32(float(Kinds.Find(One->Kind)->Cents) * (1 + 0.35f * float(One->Count - 1))) : 0;
}

void FHoamatRepair::SetPaid(int32 Site)
{
	for (FRepairSite& One : Sites)
	{
		if (One.Id == Site && !One.bPaid)
		{
			One.bPaid = true;
			Forgive(One.Town, One.Guilt);
			One.Guilt = 0;
		}
	}
}

void FHoamatRepair::Help(int32 Site, float Minutes)
{
	for (FRepairSite& One : Sites)
	{
		if (One.Id == Site)
		{
			One.Left -= Minutes;
			Forgive(One.Town, 0.02f * Minutes);
		}
	}
}

void FHoamatRepair::Forgive(FName Town, float Points)
{
	if (float* Now = Guilt.Find(Town))
	{
		*Now = FMath::Max(0.f, *Now - Points);
	}
}

float FHoamatRepair::KnownAt(const FVector2D& At) const
{
	return GuiltOf(TownAt(At)) / 100;
}

void FHoamatRepair::Advance(const FTaskMoment& Moment)
{
	if (Moment.Minute < Done)
	{
		// the clock was turned back
		Done = Moment.Minute;
		return;
	}
	Done = FMath::Max(Done, Moment.Minute - MostMinutes);
	TMap<FName, int32> Free;
	for (; Done + Slice <= Moment.Minute; Done += Slice)
	{
		for (TPair<FName, float>& Town : Guilt)
		{
			Town.Value = FMath::Max(0.f, Town.Value - GuiltPerDay * float(Slice) / 1440);
		}
		if (Sites.Num() == 0)
		{
			continue;
		}
		FTaskMoment Then;
		Then.Minute = Done;
		const int32 Clock = Then.MinuteOfDay();
		for (const TPair<FName, FRepairCrew>& Crew : Crews)
		{
			// holidays are only known for today; a crew that works on one is no harm
			const bool bToday = Then.Day() == Moment.Day();
			const bool bFree = !Crew.Value.bWeekend && (Then.Weekday() >= 5 || (bToday && Moment.bHoliday));
			Free.Add(Crew.Key, !bFree && Clock >= Crew.Value.From && Clock < Crew.Value.To ? Crew.Value.Teams : 0);
		}
		// those who have begun go on first, then the oldest
		for (const bool bBegun : { true, false })
		{
			for (FRepairSite& Site : Sites)
			{
				if ((Site.Stage == ERepairStage::Working) != bBegun || Site.Stage == ERepairStage::Whole)
				{
					continue;
				}
				const FRepairKind& Rule = *Kinds.Find(Site.Kind);
				const float Hours = float(Done - Site.Broke) / 60 / (Site.bPaid ? PaidFactor : 1);
				int32& Teams = *Free.Find(Rule.Crew);
				if (Teams > 0 && Hours >= Rule.WaitHours)
				{
					Teams -= 1;
					SetStage(Site, ERepairStage::Working);
					Site.Left -= Slice;
					if (Site.Left <= 0)
					{
						Forgive(Site.Town, 0.5f * Site.Guilt);
						SetStage(Site, ERepairStage::Whole);
					}
				}
				else if (Site.Stage == ERepairStage::Working || (Site.Stage == ERepairStage::Broken && Hours >= Rule.SecureHours))
				{
					// in the evening they leave the cones
					const bool bComplaint = Site.Hidden > 0;
					Blame(Site, ComplaintPart);
					SetStage(Site, ERepairStage::Secured);
					News.Last().bComplaint = bComplaint;
				}
			}
		}
		for (int32 i = Sites.Num() - 1; i >= 0; --i)
		{
			if (Sites[i].Stage == ERepairStage::Whole)
			{
				Sites.RemoveAt(i);
			}
		}
	}
}

void FHoamatRepair::Save(FJsonObject& Out) const
{
	FValues List;
	for (const FRepairSite& Site : Sites)
	{
		const FObject To = MakeShared<FJsonObject>();
		To->SetNumberField(TEXT("id"), Site.Id);
		SetName(*To, TEXT("kind"), Site.Kind);
		SetName(*To, TEXT("town"), Site.Town);
		To->SetArrayField(TEXT("at"), Values(Site.At));
		To->SetNumberField(TEXT("count"), Site.Count);
		To->SetNumberField(TEXT("broke"), double(Site.Broke));
		To->SetNumberField(TEXT("left"), Site.Left);
		To->SetNumberField(TEXT("stage"), int32(Site.Stage));
		To->SetBoolField(TEXT("paid"), Site.bPaid);
		To->SetNumberField(TEXT("guilt"), Site.Guilt);
		To->SetNumberField(TEXT("hidden"), Site.Hidden);
		// as text: a number of JSON is too short for 64 bits
		FValues Things;
		for (const int64 Thing : Site.Things)
		{
			Things.Add(Value(LexToString(Thing)));
		}
		To->SetArrayField(TEXT("things"), Things);
		List.Add(Value(To));
	}
	const FObject Towns = MakeShared<FJsonObject>();
	for (const TPair<FName, float>& Town : Guilt)
	{
		Towns->SetNumberField(Town.Key.ToString(), Town.Value);
	}
	Out.SetArrayField(TEXT("sites"), List);
	Out.SetObjectField(TEXT("guilt"), Towns);
	Out.SetNumberField(TEXT("done"), double(Done));
	Out.SetNumberField(TEXT("last"), LastId);
}

void FHoamatRepair::Load(const FJsonObject* In, int64 Minute)
{
	Reset(Minute);
	if (!In)
	{
		return;
	}
	Done = int64(Double(*In, TEXT("done"), double(Minute)));
	LastId = Int(*In, TEXT("last"));
	if (const FObject Towns = Object(*In, TEXT("guilt")); Towns.IsValid())
	{
		for (const auto& Town : Towns->Values)
		{
			Guilt.Add(FName(*Town.Key), float(Town.Value->AsNumber()));
		}
	}
	for (const TSharedPtr<FJsonValue>& Entry : Array(*In, TEXT("sites")))
	{
		const FJsonObject& From = *Entry->AsObject();
		FRepairSite Site;
		Site.Id = Int(From, TEXT("id"));
		Site.Kind = Name(From, TEXT("kind"));
		Site.Town = Name(From, TEXT("town"));
		Site.At = Point(Array(From, TEXT("at")));
		Site.Count = Int(From, TEXT("count"), 1);
		Site.Broke = int64(Double(From, TEXT("broke")));
		Site.Left = Number(From, TEXT("left"));
		Site.Stage = ERepairStage(FMath::Clamp(Int(From, TEXT("stage")), 0, 2));
		Site.bPaid = Bool(From, TEXT("paid"));
		Site.Guilt = Number(From, TEXT("guilt"));
		Site.Hidden = Number(From, TEXT("hidden"));
		for (const TSharedPtr<FJsonValue>& Thing : Array(From, TEXT("things")))
		{
			Site.Things.Add(FCString::Atoi64(*Thing->AsString()));
		}
		if (Kinds.Contains(Site.Kind))
		{
			Sites.Add(Site);
		}
	}
}
