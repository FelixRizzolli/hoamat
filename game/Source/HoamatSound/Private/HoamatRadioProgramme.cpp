#include "HoamatRadioProgramme.h"

#include "Dom/JsonObject.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <algorithm>
#include <initializer_list>

namespace
{
	TSharedRef<FJsonObject> ReadRadioFile(const TCHAR* Name, TArray<FString>& Problems)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Hoamat/Sound") / Name;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			Problems.Add(FString::Printf(TEXT("cannot read %s"), *Path));
			return MakeShared<FJsonObject>();
		}
		return Root.ToSharedRef();
	}

	int32 MinuteOf(const FString& Text)
	{
		FString Hours, Minutes;
		return Text.Split(TEXT(":"), &Hours, &Minutes) ? FCString::Atoi(*Hours) * 60 + FCString::Atoi(*Minutes) : 0;
	}

	/** Also over midnight */
	bool IsBetween(int32 Minute, const FIntPoint& Span)
	{
		return Span.X <= Span.Y ? Minute >= Span.X && Minute < Span.Y : Minute >= Span.X || Minute < Span.Y;
	}

	FName NameOf(const TSharedPtr<FJsonValue>& Value) { return FName(*Value->AsString()); }

	TArray<FName> NamesOf(const TSharedPtr<FJsonValue>& Value)
	{
		TArray<FName> Out;
		for (const TSharedPtr<FJsonValue>& One : Value->AsArray()) { Out.Add(NameOf(One)); }
		return Out;
	}

	FHoamatTexts TextsOf(const FJsonObject& From, const TCHAR* Key)
	{
		FHoamatTexts Out;
		const TSharedPtr<FJsonObject>* Found = nullptr;
		if (From.TryGetObjectField(Key, Found))
		{
			for (const auto& Pair : (*Found)->Values) { Out.Add(FName(*FString(Pair.Key)), Pair.Value->AsString()); }
		}
		return Out;
	}

	FHoamatRadioWhen ReadRadioWhen(const FJsonObject& From, const FString& Where, TArray<FString>& Problems)
	{
		FHoamatRadioWhen When;
		const TSharedPtr<FJsonObject>* Found = nullptr;
		if (!From.TryGetObjectField(TEXT("when"), Found)) { return When; }
		for (const auto& Pair : (*Found)->Values)
		{
			const FString Key(Pair.Key);
			const TSharedPtr<FJsonValue>& Value = Pair.Value;
			if (Key == TEXT("time"))
			{
				const TArray<TSharedPtr<FJsonValue>>& Span = Value->AsArray();
				if (Span.Num() == 2) { When.Minutes.Add(FIntPoint(MinuteOf(Span[0]->AsString()), MinuteOf(Span[1]->AsString()))); }
			}
			else if (Key == TEXT("season")) { When.Seasons = NamesOf(Value); }
			else if (Key == TEXT("weekday")) { When.Weekdays = NamesOf(Value); }
			else if (Key == TEXT("weather")) { When.Weathers = NamesOf(Value); }
			else if (Key == TEXT("temperature") || Key == TEXT("town_rep"))
			{
				const TArray<TSharedPtr<FJsonValue>>& Span = Value->AsArray();
				if (Span.Num() == 2) { (Key == TEXT("town_rep") ? When.Reputation : When.Celsius) = FVector2f(Span[0]->AsNumber(), Span[1]->AsNumber()); }
			}
			else if (Key == TEXT("hook"))
			{
				for (const auto& Hook : Value->AsObject()->Values) { When.Hooks.Add(FName(*FString(Hook.Key)), NamesOf(Hook.Value)); }
			}
			else if (Key == TEXT("event"))
			{
				When.Event = FName(*Value->AsObject()->GetStringField(TEXT("what")));
				When.EventDays = static_cast<float>(Value->AsObject()->GetNumberField(TEXT("days")));
			}
			else { Problems.Add(FString::Printf(TEXT("radio.json: %s: unknown condition %s"), *Where, *Key)); }
		}
		return When;
	}
}

FHoamatRadioProgramme::FHoamatRadioProgramme(uint32 Seed) : Random(Seed)
{
	const TSharedRef<FJsonObject> InstrumentFile = ReadRadioFile(TEXT("instruments.json"), Problems);
	const TSharedRef<FJsonObject> MusicFile = ReadRadioFile(TEXT("music.json"), Problems);
	const TSharedRef<FJsonObject> RadioFile = ReadRadioFile(TEXT("radio.json"), Problems);

	TMap<FName, HoamatDsp::FInstrumentParams> Instruments;
	for (const auto& Pair : InstrumentFile->Values)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!Pair.Value->TryGetObject(O)) { continue; }
		HoamatDsp::FInstrumentParams& Params = Instruments.Add(FName(*FString(Pair.Key)));
		for (const auto& Field : (*O)->Values)
		{
			TArray<float> Values;
			if (Field.Value->Type == EJson::Array) { for (const TSharedPtr<FJsonValue>& One : Field.Value->AsArray()) { Values.Add(static_cast<float>(One->AsNumber())); } }
			else { Values.Add(static_cast<float>(Field.Value->AsNumber())); }
			const FString Key(Field.Key);
			if (!HoamatDsp::SetParam(Params, HoamatDsp::InstrumentParamTable, TCHAR_TO_ANSI(*Key), Values.GetData(), Values.Num())) { Problems.Add(FString::Printf(TEXT("instruments.json: unknown value %s"), *Key)); }
		}
	}

	TMap<FName, std::shared_ptr<const HoamatDsp::FSong>> Scores;
	for (const auto& Pair : MusicFile->Values)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!Pair.Value->TryGetObject(O)) { continue; }
		const auto Number = [O](const TCHAR* Key) { return static_cast<float>((*O)->GetNumberField(Key)); };
		const std::shared_ptr<HoamatDsp::FSong> Song = std::make_shared<HoamatDsp::FSong>();
		Song->Bpm = Number(TEXT("bpm"));
		Song->Level = Number(TEXT("level"));
		Song->RoomSeconds = Number(TEXT("room"));
		Song->EchoBeats = Number(TEXT("echoBeats"));
		Song->Echo = Number(TEXT("echo"));
		Song->Wobble = Number(TEXT("wobble"));
		Song->Ticks = FMath::RoundToInt(Number(TEXT("ticks")));
		for (const TSharedPtr<FJsonValue>& Item : (*O)->GetArrayField(TEXT("tracks")))
		{
			const TSharedPtr<FJsonObject> T = Item->AsObject();
			const FName Instrument(*T->GetStringField(TEXT("instrument")));
			if (!Instruments.Contains(Instrument)) { Problems.Add(FString::Printf(TEXT("music.json: unknown instrument %s"), *Instrument.ToString())); continue; }
			HoamatDsp::FTrack Track;
			Track.Instrument = Instruments[Instrument];
			Track.Gain = static_cast<float>(T->GetNumberField(TEXT("gain")));
			Track.Pan = static_cast<float>(T->GetNumberField(TEXT("pan")));
			Track.Room = static_cast<float>(T->GetNumberField(TEXT("room")));
			Song->Tracks.push_back(Track);
			const TArray<TSharedPtr<FJsonValue>>& N = T->GetArrayField(TEXT("notes"));
			for (int32 i = 0; i + 3 < N.Num(); i += 4)
			{
				HoamatDsp::FNote Note;
				Note.Tick = static_cast<int32>(N[i]->AsNumber());
				Note.Length = static_cast<int32>(N[i + 1]->AsNumber());
				Note.Pitch = static_cast<uint8>(N[i + 2]->AsNumber());
				Note.Force = static_cast<uint8>(N[i + 3]->AsNumber());
				Note.Track = static_cast<uint8>(Song->Tracks.size() - 1);
				Song->Notes.push_back(Note);
			}
		}
		std::stable_sort(Song->Notes.begin(), Song->Notes.end(), [](const HoamatDsp::FNote& A, const HoamatDsp::FNote& B) { return A.Tick < B.Tick; });
		Scores.Add(FName(*FString(Pair.Key)), Song);
	}
	const auto ScoreNamed = [&](const FString& Id)
	{
		const std::shared_ptr<const HoamatDsp::FSong>* Found = Scores.Find(FName(*Id));
		if (!Found) { Problems.Add(FString::Printf(TEXT("music.json: no score %s"), *Id)); }
		return Found ? *Found : nullptr;
	};

	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (RadioFile->TryGetArrayField(TEXT("stations"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> O = Value->AsObject();
			FHoamatRadioStation& Station = Stations.AddDefaulted_GetRef();
			const FString Id = O->GetStringField(TEXT("id"));
			Station.Id = FName(*Id);
			Station.Frequency = static_cast<float>(O->GetNumberField(TEXT("frequency")));
			Station.Name = O->GetStringField(TEXT("name"));
			Station.About = TextsOf(*O, TEXT("type"));
			Station.Claim = TextsOf(*O, TEXT("claim"));
			O->TryGetStringField(TEXT("spoken"), Station.Spoken);
			const TArray<TSharedPtr<FJsonValue>>& Hours = O->GetArrayField(TEXT("hours"));
			if (Hours.Num() == 2) { Station.Hours = FIntPoint(MinuteOf(Hours[0]->AsString()), MinuteOf(Hours[1]->AsString())); }
			for (const TSharedPtr<FJsonValue>& Voice : O->GetArrayField(TEXT("voices"))) { Station.Voices.Add(FName(*Voice->AsObject()->GetStringField(TEXT("id"))), Voice->AsObject()->GetStringField(TEXT("name"))); }
			Station.Jingle = ScoreNamed(TEXT("jingle_") + Id);
			Station.Bed = ScoreNamed(TEXT("bed_") + Id);
		}
	}
	Stations.Sort([](const FHoamatRadioStation& A, const FHoamatRadioStation& B) { return A.Frequency < B.Frequency; });
	if (RadioFile->TryGetArrayField(TEXT("music"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> O = Value->AsObject();
			const FString Id = O->GetStringField(TEXT("id"));
			const int32 Station = Find(FName(*O->GetStringField(TEXT("station"))));
			const std::shared_ptr<const HoamatDsp::FSong> Score = ScoreNamed(Id);
			if (Station == INDEX_NONE) { Problems.Add(FString::Printf(TEXT("radio.json: %s: unknown station"), *Id)); }
			else if (Score) { Stations[Station].Songs.Add({ FName(*Id), TextsOf(*O, TEXT("title")), ReadRadioWhen(*O, Id, Problems), Score }); }
		}
	}
	if (RadioFile->TryGetArrayField(TEXT("items"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> O = Value->AsObject();
			const FString Id = O->GetStringField(TEXT("id"));
			FHoamatRadioItem Item;
			Item.Id = FName(*Id);
			Item.Kind = FName(*O->GetStringField(TEXT("kind")));
			Item.Voice = FName(*O->GetStringField(TEXT("voice")));
			Item.When = ReadRadioWhen(*O, Id, Problems);
			Item.Priority = static_cast<int32>(O->GetNumberField(TEXT("priority")));
			double Number = 6;
			if (O->TryGetNumberField(TEXT("again_after_hours"), Number)) { Item.AgainHours = static_cast<float>(Number); }
			if (O->TryGetNumberField(TEXT("delay_minutes"), Number)) { Item.DelayMinutes = static_cast<float>(Number); }
			Item.Text = TextsOf(*O, TEXT("text"));
			for (const TSharedPtr<FJsonValue>& On : O->GetArrayField(TEXT("stations")))
			{
				const int32 Station = Find(NameOf(On));
				if (Station == INDEX_NONE) { Problems.Add(FString::Printf(TEXT("radio.json: %s: unknown station"), *Id)); }
				else { Stations[Station].Items.Add(Item); }
			}
		}
	}
	Runs.SetNum(Stations.Num());
	for (const FString& Problem : Problems) { UE_LOG(LogHoamatSound, Error, TEXT("%s"), *Problem); }
}

bool FHoamatRadioProgramme::IsOnAir(int32 Station, const FDateTime& Time) const
{
	return IsBetween(Time.GetHour() * 60 + Time.GetMinute(), Stations[Station].Hours);
}

bool FHoamatRadioProgramme::Fits(const FHoamatRadioWhen& When, const FHoamatRadioNow& Now, float DelayMinutes)
{
	const int32 Minute = Now.Time.GetHour() * 60 + Now.Time.GetMinute();
	if (!When.Minutes.IsEmpty() && !When.Minutes.ContainsByPredicate([Minute](const FIntPoint& Span) { return IsBetween(Minute, Span); })) { return false; }
	static const FName Seasons[] = { TEXT("winter"), TEXT("spring"), TEXT("summer"), TEXT("autumn") };
	static const FName Days[] = { TEXT("mon"), TEXT("tue"), TEXT("wed"), TEXT("thu"), TEXT("fri"), TEXT("sat"), TEXT("sun") };
	if (!When.Seasons.IsEmpty() && !When.Seasons.Contains(Seasons[Now.Time.GetMonth() % 12 / 3])) { return false; }
	if (!When.Weekdays.IsEmpty() && !When.Weekdays.Contains(Days[static_cast<int32>(Now.Time.GetDayOfWeek())])) { return false; }
	if (!When.Weathers.IsEmpty() && !When.Weathers.Contains(Now.World->Weather)) { return false; }
	if (Now.Celsius < When.Celsius.X || Now.Celsius > When.Celsius.Y) { return false; }
	if (Now.World->TownReputation < When.Reputation.X || Now.World->TownReputation > When.Reputation.Y) { return false; }
	for (const auto& Pair : When.Hooks)
	{
		const FName* Stage = Now.World->Hooks.Find(Pair.Key);
		if (!Pair.Value.Contains(Stage ? *Stage : FName(TEXT("none")))) { return false; }
	}
	if (When.Event.IsNone()) { return true; }
	return Now.State->Events.ContainsByPredicate([&](const FHoamatRadioEvent& Event)
	{
		const double Minutes = (Now.Time - Event.Time).GetTotalMinutes();
		return Event.What == When.Event && Minutes >= DelayMinutes && Minutes <= When.EventDays * 1440;
	});
}

FString FHoamatRadioProgramme::Pick(const FHoamatTexts& Texts, const FString& First)
{
	if (const FString* Found = First.IsEmpty() ? nullptr : Texts.Find(FName(*First))) { return *Found; }
	const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
	for (const FName& Try : { FName(*Language), FName(TEXT("en")), FName(TEXT("de")) }) { if (const FString* Found = Texts.Find(Try)) { return *Found; } }
	return FString();
}

int32 FHoamatRadioProgramme::ChooseItem(int32 Station, const FHoamatRadioNow& Now, const TMap<FName, FDateTime>& Heard) const
{
	int32 Best = INDEX_NONE;
	FDateTime BestHeard;
	const TArray<FHoamatRadioItem>& Items = Stations[Station].Items;
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		const FHoamatRadioItem& Item = Items[i];
		const FDateTime* Last = Heard.Find(Item.Id);
		// a clock that was set back must not silence an item for years
		if (Last && *Last <= Now.Time && (Now.Time - *Last).GetTotalHours() < Item.AgainHours) { continue; }
		if (!Fits(Item.When, Now, Item.DelayMinutes)) { continue; }
		// the more important one, then the one not heard for longest
		const FDateTime Before = Last ? *Last : FDateTime(1);
		if (Best == INDEX_NONE || Item.Priority > Items[Best].Priority || (Item.Priority == Items[Best].Priority && Before < BestHeard)) { Best = i; BestHeard = Before; }
	}
	return Best;
}

int32 FHoamatRadioProgramme::ChooseSong(int32 Station, const FHoamatRadioNow& Now)
{
	const TArray<FHoamatRadioSong>& Songs = Stations[Station].Songs;
	TArray<int32> Bag;
	for (int32 i = 0; i < Songs.Num(); ++i)
	{
		if (i == Runs[Station].LastSong || !Fits(Songs[i].When, Now)) { continue; }
		Bag.Add(i);
		// a song for rain is played when it rains
		if (!Songs[i].When.IsAny()) { Bag.Add(i); }
	}
	return Bag.IsEmpty() ? FMath::Max(Runs[Station].LastSong, 0) : Bag[Random.RandHelper(Bag.Num())];
}

void FHoamatRadioProgramme::Plan(int32 Station, const FHoamatRadioNow& Now, TMap<FName, FDateTime>& Heard)
{
	FRun& Run = Runs[Station];
	const FHoamatRadioStation& Data = Stations[Station];
	const auto Add = [&Run](FHoamatRadioEntry::EKind Kind, int32 Index, float Seconds)
	{
		FHoamatRadioEntry& Entry = Run.Coming.AddDefaulted_GetRef();
		Entry.Kind = Kind;
		Entry.Index = Index;
		Entry.Seconds = Seconds;
		Entry.Number = ++Run.Number;
	};
	const int32 First = ChooseItem(Station, Now, Heard);
	const bool bNews = First != INDEX_NONE && !Data.Items[First].When.Event.IsNone();
	if (First != INDEX_NONE && Run.SongsSinceTalk >= (bNews ? 1 : 2))
	{
		Run.SongsSinceTalk = 0;
		if (Data.Jingle) { Add(FHoamatRadioEntry::EKind::Jingle, 0, Data.Jingle->Seconds()); }
		int32 Item = First;
		for (int32 Count = 0; Count < 2 && Item != INDEX_NONE; ++Count)
		{
			// slow enough to read
			Add(FHoamatRadioEntry::EKind::Item, Item, 2 + Pick(Data.Items[Item].Text).Len() / 13.f);
			Heard.Add(Data.Items[Item].Id, Now.Time);
			Item = Random.FRand() < 0.5f ? ChooseItem(Station, Now, Heard) : INDEX_NONE;
		}
	}
	if (!Data.Songs.IsEmpty())
	{
		const int32 Song = ChooseSong(Station, Now);
		Run.LastSong = Song;
		++Run.SongsSinceTalk;
		Add(FHoamatRadioEntry::EKind::Song, Song, Data.Songs[Song].Score->Seconds());
	}
	if (Run.Coming.IsEmpty()) { Add(FHoamatRadioEntry::EKind::Jingle, 0, 10); }
}

const FHoamatRadioEntry& FHoamatRadioProgramme::At(int32 Station, double Seconds, const FHoamatRadioNow& Now, TMap<FName, FDateTime>& Heard)
{
	FRun& Run = Runs[Station];
	if (!Run.bStarted || Seconds > Run.Current.Start + Run.Current.Seconds + 5)
	{
		// nobody listened for a while: the station is somewhere in a song
		Run.bStarted = true;
		Run.Coming.Reset();
		if (!Stations[Station].Songs.IsEmpty())
		{
			Run.LastSong = ChooseSong(Station, Now);
			Run.SongsSinceTalk = Random.RandRange(1, 2);
			Run.Current = FHoamatRadioEntry();
			Run.Current.Index = Run.LastSong;
			Run.Current.Seconds = Stations[Station].Songs[Run.LastSong].Score->Seconds();
			Run.Current.Number = ++Run.Number;
			Run.Current.Start = Seconds - Random.FRandRange(0.05f, 0.7f) * Run.Current.Seconds;
			return Run.Current;
		}
	}
	while (Seconds >= Run.Current.Start + Run.Current.Seconds)
	{
		const double Start = Run.Current.Start + Run.Current.Seconds;
		if (Run.Coming.IsEmpty()) { Plan(Station, Now, Heard); }
		Run.Current = Run.Coming[0];
		Run.Current.Start = Start;
		Run.Coming.RemoveAt(0);
	}
	return Run.Current;
}

std::shared_ptr<const HoamatDsp::FSong> FHoamatRadioProgramme::ScoreOf(int32 Station, const FHoamatRadioEntry& Entry) const
{
	const FHoamatRadioStation& Data = Stations[Station];
	switch (Entry.Kind)
	{
	case FHoamatRadioEntry::EKind::Song: return Data.Songs[Entry.Index].Score;
	case FHoamatRadioEntry::EKind::Jingle: return Data.Jingle;
	default: return Data.Bed;
	}
}
