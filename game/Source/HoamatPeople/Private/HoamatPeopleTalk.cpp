#include "HoamatPeopleSettings.h"
#include "HoamatPeopleSim.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"

// Dialogues with the player and remarks in passing

namespace
{
	constexpr float M = 100;
	constexpr float SecondsPerLetter = 0.06f;
	constexpr float SilenceBetweenRemarks = 4;
	constexpr int32 MostOffers = 3;

	/** Remarks that nobody holds back because he said something a moment ago */
	bool IsUrgent(FName Event)
	{
		static const TSet<FName> Urgent = { TEXT("near_miss"), TEXT("hit"), TEXT("panic"), TEXT("crash_help"), TEXT("give_in"), TEXT("robbed"),
			TEXT("fight_back"), TEXT("revenge"), TEXT("call_police"), TEXT("chat_reply"), TEXT("farewell"), TEXT("lost_patience") };
		return Urgent.Contains(Event);
	}

	/** Never said by children */
	bool IsForGrownUps(FName Event)
	{
		static const TSet<FName> GrownUps = { TEXT("give_in"), TEXT("robbed"), TEXT("fight_back"), TEXT("hit"), TEXT("revenge"), TEXT("threatened") };
		return GrownUps.Contains(Event);
	}
}

FPeopleContext FPeopleSim::ContextOf(int32 Person, FName Partner) const
{
	FPeopleContext C;
	Data->SetDay(C, FMath::FloorToInt32(Now / PeopleCalendar::MinutesPerDay));
	C.Person = &Data->Persons[Person];
	C.PersonIndex = Person;
	C.Minute = int32(Now) % PeopleCalendar::MinutesPerDay;
	C.Weather = World->WeatherAt(int32(Now));
	C.Place = PlaceOf(Person);
	C.Activity = ActivityOf(Person);
	C.Partner = Partner;
	C.Mind = &Mind;
	return C;
}

FPeopleLine FPeopleSim::MakeLine(int32 Person, const FPeopleText& Text) const
{
	const FPeoplePerson& P = Data->Persons[Person];
	static const TCHAR* Names[] = { TEXT("de"), TEXT("it"), TEXT("en"), TEXT("lld") };

	// in the language of the player if the person speaks it well, otherwise in the own one
	const FString Player = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
	int32 Language = 0;
	for (int32 i = 0; i < int32(EPeopleLanguage::Count); ++i)
	{
		Language = P.Languages[i] > P.Languages[Language] ? i : Language;
	}
	for (int32 i = 0; i < int32(EPeopleLanguage::Count); ++i)
	{
		Language = Player == Names[i] && P.Languages[i] >= 2 ? i : Language;
	}

	FPeopleLine Line;
	Line.Person = Person;
	Line.Language = Names[Language];
	Line.Spoken = Text.Spoken[Language].IsEmpty() ? Text.Spoken[0] : Text.Spoken[Language];
	if (Language == int32(EPeopleLanguage::De) && P.bDialect && !Text.Dialect.IsEmpty())
	{
		Line.Spoken = Text.Dialect;
	}
	Line.Text = Text.Text;
	if (Text.Spoken[0].Contains(TEXT("{")))
	{
		const int32 Place = PlaceOf(Person);
		const FDateTime Date = PeopleCalendar::DateOf(0) + FTimespan::FromMinutes(Now);
		const FString* PlayerName = Mind.Flags.Find(TEXT("player_name"));
		FFormatNamedArguments Values;
		Values.Add(TEXT("player"), FText::FromString(PlayerName ? *PlayerName : FString()));
		Values.Add(TEXT("name"), FText::FromString(P.First));
		Values.Add(TEXT("place"), Place >= 0 ? Data->Places[Place].Name.Text : FText::GetEmpty());
		Values.Add(TEXT("time"), FText::AsTime(Date, EDateTimeStyle::Short, FText::GetInvariantTimeZone()));
		Values.Add(TEXT("day"), FText::AsDate(Date, EDateTimeStyle::Long, FText::GetInvariantTimeZone()));
		Line.Text = FText::Format(Line.Text, Values);
		Line.Spoken = FText::Format(FText::FromString(Line.Spoken), Values).ToString();
	}
	Line.Seconds = FMath::Max(1.5f, Line.Text.ToString().Len() * SecondsPerLetter);
	return Line;
}

bool FPeopleSim::Remark(int32 Person, FName Event, FName Partner)
{
	FLive* L = FindLive(Person);
	const TArray<int32>* Known = RemarksByEvent.Find(Event);
	if (!L || !Known || !L->bNear || (IsChild(*L) && IsForGrownUps(Event)) || (L->SilentFor > 0 && !IsUrgent(Event)))
	{
		return false;
	}
	const FPeopleContext C = ContextOf(Person, Partner);
	TArray<int32, TInlineAllocator<16>> Best;
	int32 Priority = MIN_int32;
	for (const int32 Index : *Known)
	{
		const FPeopleRemark& R = Data->Remarks[Index];
		if (R.Priority < Priority || R.Texts.Num() == 0)
		{
			continue;
		}
		const double* Until = Cooldowns.Find(uint64(Person) << 32 | Index);
		if ((Until && Now < *Until) || !R.Who.Test(C) || !R.When.Test(C))
		{
			continue;
		}
		if (R.Priority > Priority)
		{
			Best.Reset();
			Priority = R.Priority;
		}
		Best.Add(Index);
	}
	if (Best.Num() == 0)
	{
		return false;
	}
	const int32 Index = Best[Random.RandHelper(Best.Num())];
	const FPeopleRemark& R = Data->Remarks[Index];
	Cooldowns.Add(uint64(Person) << 32 | Index, Now + R.Cooldown);
	FPeopleLine Line = MakeLine(Person, R.Texts[Random.RandHelper(R.Texts.Num())]);
	Line.Gesture = R.Gesture;
	if (!R.Gesture.IsNone())
	{
		SetGesture(*L, R.Gesture);
	}
	L->SilentFor = Line.Seconds + SilenceBetweenRemarks;
	Bodies->Say(Person, Line);
	OnSaid.Broadcast(Line);
	return true;
}

int32 FPeopleSim::FindPartner(const FVector& From, const FVector& Direction) const
{
	int32 Best = INDEX_NONE;
	float BestScore = 0;
	for (const FLive& L : Live)
	{
		const FVector To = L.Pos - From;
		const float Distance = To.Size2D();
		if (Distance > Settings->TalkDistance * M || L.bInVehicle || L.React.Kind >= EHoamatReaction::Talk
			|| (L.Doing == EDoing::AtSpot && !L.bAtDoor && L.Activity == Data->Sleep))
		{
			continue;
		}
		const float Facing = To.GetSafeNormal2D() | Direction.GetSafeNormal2D();
		const float Score = Facing + 1 - Distance / (Settings->TalkDistance * M);
		if (Facing > 0.4f && Score > BestScore)
		{
			Best = L.Person;
			BestScore = Score;
		}
	}
	return Best;
}

bool FPeopleSim::StartTalk(int32 Person)
{
	FLive* L = FindLive(Person);
	if (!L || Talking.IsOpen() || FVector::Dist2D(L->Pos, View.Player) > Settings->TalkBreakDistance * M)
	{
		return false;
	}
	const FPeopleContext C = ContextOf(Person);
	TArray<int32, TInlineAllocator<16>> Best;
	int32 Priority = MIN_int32;
	for (int32 i = 0; i < Data->Dialogues.Num(); ++i)
	{
		const FPeopleDialogue& G = Data->Dialogues[i];
		if (G.Priority < Priority || G.Nodes.Num() == 0 || !G.Who.Test(C) || !G.When.Test(C))
		{
			continue;
		}
		const int32 Last = G.Repeat == EPeopleRepeat::Always ? INDEX_NONE : Mind.LastTalk(Person, G.Id);
		if (Last >= 0 && (G.Repeat == EPeopleRepeat::Once || Last == C.Day))
		{
			continue;
		}
		if (G.Priority > Priority)
		{
			Best.Reset();
			Priority = G.Priority;
		}
		Best.Add(i);
	}
	if (Best.Num() == 0 || !Begin(*L, EHoamatReaction::Talk, 1e6f, View.Player, true))
	{
		return false;
	}
	Talking = FPeopleTalk();
	Talking.Person = Person;
	Talking.Dialogue = Best[TalkCount++ % Best.Num()];
	Mind.NoteTalk(Person, Data->Dialogues[Talking.Dialogue].Id, C.Day);
	Mind.Remember(Person, TEXT("talked"), int32(Now));
	OfferNode = INDEX_NONE;
	ShowNode(Data->Dialogues[Talking.Dialogue].Start);
	// after the first node, so that "met" still tells strangers apart in it
	Mind.Meet(Person);
	return true;
}

void FPeopleSim::ShowNode(int32 Node)
{
	const FPeopleDialogue& G = Data->Dialogues[Talking.Dialogue];
	const FPeopleNode& N = G.Nodes[Node];
	const int32 Person = Talking.Person;
	Talking.Node = Node;
	Talking.Options.Reset();
	Apply(N.Effects);
	if (N.Texts.Num() > 0)
	{
		Talking.Line = MakeLine(Person, N.Texts[Random.RandHelper(N.Texts.Num())]);
	}
	Talking.Line.Gesture = N.Gesture;
	Talking.Line.Mood = N.Mood;
	Talking.Line.Voice = N.Voice;

	const FPeopleContext C = ContextOf(Person);
	for (int32 i = 0; i < N.Choices.Num(); ++i)
	{
		if (N.Choices[i].When.Test(C))
		{
			Talking.Options.Add({ MakeLine(Person, N.Choices[i].Text).Text, i });
		}
	}
	// jobs come with the first question of a talk, or at its end if it has none
	if (Offers && OfferNode < 0 && (Talking.Options.Num() > 0 || N.Next < 0))
	{
		OfferNode = Node;
	}
	if (Offers && OfferNode == Node)
	{
		const TArray<FPeopleOffer> Jobs = Offers->Offers(Data->Persons[Person].Id);
		const bool bEnd = Talking.Options.Num() == 0;
		for (int32 i = 0; i < FMath::Min(Jobs.Num(), MostOffers); ++i)
		{
			Talking.Options.Add({ Jobs[i].Title, INDEX_NONE, EPeopleAnswer::AskOffer, Jobs[i] });
		}
		if (bEnd && Jobs.Num() > 0)
		{
			Talking.Options.Add({ Data->Leave.Text, INDEX_NONE, EPeopleAnswer::Leave });
		}
	}
	if (FLive* L = FindLive(Person))
	{
		SetGesture(*L, N.Gesture.IsNone() ? FName(TEXT("talk")) : N.Gesture);
	}
	Talking.Line.bInTalk = true;
	Bodies->Say(Person, Talking.Line);
	OnTalk.Broadcast(Talking);
}

void FPeopleSim::Choose(int32 Option)
{
	if (!Talking.IsOpen() || !Talking.Options.IsValidIndex(Option))
	{
		return;
	}
	const FPeopleOption Answer = Talking.Options[Option];
	if (Answer.Kind != EPeopleAnswer::Choice)
	{
		FText Said = Answer.Offer.Pitch;
		if (Answer.Kind == EPeopleAnswer::Leave || !Offers || (Answer.Kind == EPeopleAnswer::Accept && Offers->Accept(Answer.Offer.Id, Said)))
		{
			EndTalk();
			return;
		}
		Talking.Line.Text = Said;
		Talking.Line.Spoken = Said.ToString();
		Talking.Line.Voice = NAME_None;
		Talking.Line.Seconds = FMath::Max(1.5f, Talking.Line.Spoken.Len() * SecondsPerLetter);
		Talking.Options.Reset();
		if (Answer.Kind == EPeopleAnswer::AskOffer)
		{
			Talking.Options.Add({ Data->Accept.Text, INDEX_NONE, EPeopleAnswer::Accept, Answer.Offer });
			Talking.Options.Add({ Data->Refuse.Text, INDEX_NONE, EPeopleAnswer::Leave });
		}
		else
		{
			Talking.Options.Add({ Data->Leave.Text, INDEX_NONE, EPeopleAnswer::Leave });
		}
		Talking.Line.bInTalk = true;
		Bodies->Say(Talking.Person, Talking.Line);
		OnTalk.Broadcast(Talking);
		return;
	}
	const FPeopleChoice& Choice = Data->Dialogues[Talking.Dialogue].Nodes[Talking.Node].Choices[Talking.Options[Option].Choice];
	Apply(Choice.Effects);
	if (Choice.Next >= 0)
	{
		ShowNode(Choice.Next);
	}
	else
	{
		EndTalk();
	}
}

void FPeopleSim::Continue()
{
	if (!Talking.IsOpen() || Talking.Options.Num() > 0)
	{
		return;
	}
	const int32 Next = Data->Dialogues[Talking.Dialogue].Nodes[Talking.Node].Next;
	if (Next >= 0)
	{
		ShowNode(Next);
	}
	else
	{
		EndTalk();
	}
}

void FPeopleSim::EndTalk()
{
	if (!Talking.IsOpen())
	{
		return;
	}
	const int32 Person = Talking.Person;
	const int32 Lead = LeadPlace;
	Talking = FPeopleTalk();
	LeadPlace = INDEX_NONE;
	FLive* L = FindLive(Person);
	if (L && L->React.Kind == EHoamatReaction::Talk)
	{
		End(*L);
		if (Lead >= 0 && Begin(*L, EHoamatReaction::Lead, 600, View.Player))
		{
			LeaveSpot(*L);
			FPeopleTrip Trip;
			Trip.Person = Person;
			Trip.From = L->Pos;
			const FVector2D To = Data->EntranceOf(Lead);
			Trip.To = FVector(To, World->Ground(To, Data->Places[Lead].Path.Num() > 0 ? Data->Places[Lead].Path[0].Z : L->Pos.Z));
			Trip.WalkSpeed = Settings->WalkSpeed;
			if (!Movement->Start(Trip))
			{
				Walk(*L, Trip.To, Settings->WalkSpeed * M);
			}
		}
	}
	OnTalk.Broadcast(Talking);
}

void FPeopleSim::Apply(const TArray<FPeopleEffect>& Effects)
{
	const int32 Person = Talking.Person;
	for (const FPeopleEffect& E : Effects)
	{
		switch (E.Kind)
		{
		case EPeopleEffect::Opinion: Mind.Judge(Person, E.Number); break;
		case EPeopleEffect::TownOpinion: Mind.JudgeTown(Data->Persons[Person].Town, E.Number); break;
		case EPeopleEffect::OpinionOf:
			if (const int32 Other = Data->FindPerson(E.Name); Other >= 0)
			{
				Mind.Judge(Other, E.Number);
			}
			break;
		case EPeopleEffect::Flag: Mind.Flags.Add(E.Name, E.Value); break;
		case EPeopleEffect::Remember:
			Mind.Remember(Person, E.Name, int32(Now));
			Mind.NoteDeed(E.Name, PositionOf(Person), Data->Persons[Person].Id, int32(Now), true);
			break;
		case EPeopleEffect::Hook: Mind.SetHook(E.Name, FName(*E.Value)); break;
		case EPeopleEffect::Gesture:
			if (FLive* L = FindLive(Person))
			{
				SetGesture(*L, E.Name);
			}
			break;
		case EPeopleEffect::LeadTo: LeadPlace = Data->FindPlace(E.Name); break;
		case EPeopleEffect::Event: OnEvent.Broadcast(Person, E.Name, E.Value); break;
		}
	}
}
