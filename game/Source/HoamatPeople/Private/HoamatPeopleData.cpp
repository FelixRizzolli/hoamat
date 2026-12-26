#include "HoamatPeopleData.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HoamatPeopleMath.h"
#include "Internationalization/PolyglotTextData.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY(LogHoamatPeople);

namespace
{
	const TCHAR* TraitWords[] = { TEXT("friendly"), TEXT("sociable"), TEXT("patient"), TEXT("brave"), TEXT("helpful"), TEXT("humor"), TEXT("pious"), TEXT("diligent"),
		TEXT("temper"), TEXT("forgiving"), TEXT("law_abiding") };
	const TCHAR* NeedWords[] = { TEXT("hunger"), TEXT("rest"), TEXT("social"), TEXT("fun"), TEXT("faith"), TEXT("outdoors"), TEXT("shopping") };
	const TCHAR* SpotWords[] = { TEXT("sleep"), TEXT("sit"), TEXT("sit_table"), TEXT("stand"), TEXT("stand_bar"), TEXT("chat"), TEXT("counter"), TEXT("desk"),
		TEXT("work_field"), TEXT("work_bench"), TEXT("work_site"), TEXT("kneel"), TEXT("sweep"), TEXT("tractor"), TEXT("load"), TEXT("shop"), TEXT("pray"),
		TEXT("wait_bus"), TEXT("play"), TEXT("teach"), TEXT("pupil"), TEXT("cook"), TEXT("garden"), TEXT("lean"), TEXT("walk") };
	const TCHAR* DayWords[] = { TEXT("mon"), TEXT("tue"), TEXT("wed"), TEXT("thu"), TEXT("fri"), TEXT("sat"), TEXT("sun") };
	const TCHAR* SeasonWords[] = { TEXT("spring"), TEXT("summer"), TEXT("autumn"), TEXT("winter") };
	const TCHAR* WeatherWords[] = { TEXT("clear"), TEXT("cloudy"), TEXT("fog"), TEXT("rain"), TEXT("storm"), TEXT("snow") };
	const TCHAR* LanguageWords[] = { TEXT("de"), TEXT("it"), TEXT("en"), TEXT("lld") };
	static_assert(UE_ARRAY_COUNT(TraitWords) == PeopleWords::MaxTraits && UE_ARRAY_COUNT(NeedWords) == PeopleWords::MaxNeeds);
	static_assert(UE_ARRAY_COUNT(SpotWords) <= 32 && UE_ARRAY_COUNT(LanguageWords) == int32(EPeopleLanguage::Count));

	template <int32 Count>
	int32 WordIndex(const TCHAR* const (&Words)[Count], const FString& Word)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			if (Word == Words[i])
			{
				return i;
			}
		}
		return INDEX_NONE;
	}

	constexpr float MetresToUnits = 100;
	constexpr float AutoSpacing = 150;

	/** "HH:MM" as minutes */
	int32 ReadTime(const FString& Text, int32 Default)
	{
		FString Hours, Minutes;
		return Text.Split(TEXT(":"), &Hours, &Minutes) ? FCString::Atoi(*Hours) * 60 + FCString::Atoi(*Minutes) : Default;
	}

	/** "MM-DD" as month * 100 + day */
	int32 ReadDate(const FString& Text)
	{
		FString Month, Day;
		return Text.Split(TEXT("-"), &Month, &Day) ? FCString::Atoi(*Month) * 100 + FCString::Atoi(*Day) : 101;
	}

	TArray<FName> ReadNames(const TSharedPtr<FJsonObject>& From, const TCHAR* Field)
	{
		TArray<FName> Result;
		TArray<FString> Strings;
		if (From->TryGetStringArrayField(Field, Strings))
		{
			for (const FString& Text : Strings)
			{
				Result.Add(FName(*Text));
			}
		}
		return Result;
	}

	FName ReadName(const TSharedPtr<FJsonObject>& From, const TCHAR* Field)
	{
		FString Text;
		return From->TryGetStringField(Field, Text) ? FName(*Text) : FName();
	}

	float ReadNumber(const TSharedPtr<FJsonObject>& From, const TCHAR* Field, float Default)
	{
		double Number;
		return From->TryGetNumberField(Field, Number) ? Number : Default;
	}

	bool ReadBool(const TSharedPtr<FJsonObject>& From, const TCHAR* Field, bool Default)
	{
		bool Value;
		return From->TryGetBoolField(Field, Value) ? Value : Default;
	}

	TSharedPtr<FJsonObject> ReadObject(const TSharedPtr<FJsonObject>& From, const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Object;
		return From->TryGetObjectField(Field, Object) ? *Object : nullptr;
	}

	TArray<TSharedPtr<FJsonObject>> ReadObjects(const TSharedPtr<FJsonObject>& From, const TCHAR* Field)
	{
		TArray<TSharedPtr<FJsonObject>> Result;
		const TArray<TSharedPtr<FJsonValue>>* Values;
		if (From->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				const TSharedPtr<FJsonObject>* Object;
				if (Value->TryGetObject(Object))
				{
					Result.Add(*Object);
				}
			}
		}
		return Result;
	}

	FVector2D ReadPoint(const TSharedPtr<FJsonObject>& From, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values;
		return From->TryGetArrayField(Field, Values) && Values->Num() == 2
			? FVector2D((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber()) * MetresToUnits : FVector2D::ZeroVector;
	}

	bool ReadInterval(const TSharedPtr<FJsonValue>& From, FFloatInterval& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values;
		if (!From || !From->TryGetArray(Values) || Values->Num() != 2)
		{
			return false;
		}
		Out = FFloatInterval((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber());
		return true;
	}

	FString ValueText(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value)
		{
			return FString();
		}
		bool bValue;
		if (Value->Type == EJson::Boolean && Value->TryGetBool(bValue))
		{
			return bValue ? TEXT("true") : TEXT("false");
		}
		double Number;
		if (Value->Type == EJson::Number && Value->TryGetNumber(Number))
		{
			return FString::SanitizeFloat(Number, 0);
		}
		FString Text;
		Value->TryGetString(Text);
		return Text;
	}
}

int32 PeopleWords::Trait(const FString& Word) { return WordIndex(TraitWords, Word); }
int32 PeopleWords::Need(const FString& Word) { return WordIndex(NeedWords, Word); }
int32 PeopleWords::SpotKind(const FString& Word) { return WordIndex(SpotWords, Word); }
FName PeopleWords::SpotWord(int32 Kind) { return Kind >= 0 && Kind < UE_ARRAY_COUNT(SpotWords) ? FName(SpotWords[Kind]) : FName(); }

int32 PeopleCalendar::DayOf(const FDateTime& Date)
{
	return FMath::FloorToInt32((Date - FDateTime(2000, 1, 1)).GetTotalDays());
}

FDateTime PeopleCalendar::DateOf(int32 Day)
{
	return FDateTime(2000, 1, 1) + FTimespan::FromDays(Day);
}

int32 PeopleCalendar::Weekday(int32 Day)
{
	// 1 January 2000 was a Saturday
	return ((Day + 5) % 7 + 7) % 7;
}

int32 PeopleCalendar::Season(const FDateTime& Date)
{
	return ((Date.GetMonth() + 9) % 12) / 3;
}

FDateTime PeopleCalendar::Easter(int32 Year)
{
	// Gauss' rule for the Gregorian calendar, in the form of Meeus, Jones and Butcher
	const int32 A = Year % 19, B = Year / 100, C = Year % 100;
	const int32 D = B / 4, E = B % 4, F = (B + 8) / 25, G = (B - F + 1) / 3;
	const int32 H = (19 * A + B - D - G + 15) % 30;
	const int32 I = C / 4, K = C % 4, L = (32 + 2 * E + 2 * I - H - K) % 7;
	const int32 M = (A + 11 * H + 22 * L) / 451;
	const int32 N = H + L - 7 * M + 114;
	return FDateTime(Year, N / 31, N % 31 + 1);
}

int32 FPeoplePerson::AgeOn(const FDateTime& Date) const
{
	const bool bHadBirthday = Date.GetMonth() * 100 + Date.GetDay() >= Born.GetMonth() * 100 + Born.GetDay();
	return Date.GetYear() - Born.GetYear() - (bHadBirthday ? 0 : 1);
}

const FPeopleRelation* FPeoplePerson::RelationTo(int32 Other) const
{
	return Relations.FindByPredicate([Other](const FPeopleRelation& R) { return R.Other == Other; });
}

void FPeopleData::SetDay(FPeopleContext& Context, int32 Day) const
{
	Context.Data = this;
	Context.Day = Day;
	Context.Date = PeopleCalendar::DateOf(Day);
	Context.Weekday = PeopleCalendar::Weekday(Day);
	Context.Season = PeopleCalendar::Season(Context.Date);
	Context.MonthDay = Context.Date.GetMonth() * 100 + Context.Date.GetDay();
	Context.bPublicHoliday = false;
	Context.Holidays.Reset();
	const int32 AfterEaster = Day - PeopleCalendar::DayOf(PeopleCalendar::Easter(Context.Date.GetYear()));
	for (const FPeopleHoliday& Holiday : Calendar)
	{
		const bool bToday = Holiday.bEaster ? AfterEaster == Holiday.From
			: Holiday.From <= Holiday.To ? Context.MonthDay >= Holiday.From && Context.MonthDay <= Holiday.To
			: Context.MonthDay >= Holiday.From || Context.MonthDay <= Holiday.To;
		if (bToday)
		{
			Context.Holidays.Add(Holiday.Id);
			Context.bPublicHoliday |= Holiday.bPublic;
		}
	}
}

/** Turns the joined lists of all files into the data. Wrong items are reported and left out. */
class FPeopleReader
{
public:
	FPeopleReader(FPeopleData& InData, TArray<FString>& InProblems) : Data(InData), Problems(InProblems) {}

	bool ReadFiles(const FString& Folder)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Folder, TEXT("*.json"), true, false);
		// the same order on every PC, because everything after it depends on it
		Files.Sort();
		for (const FString& File : Files)
		{
			FString Text;
			TSharedPtr<FJsonObject> Root;
			if (!FFileHelper::LoadFileToString(Text, *File)
				|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
			{
				Problem(FPaths::GetCleanFilename(File), TEXT("cannot be read"));
				continue;
			}
			for (const TCHAR* Name : { TEXT("calendar"), TEXT("towns"), TEXT("jobs"), TEXT("places"), TEXT("activities"), TEXT("plans"),
				TEXT("persons"), TEXT("relations"), TEXT("dialogues"), TEXT("remarks"), TEXT("hooks") })
			{
				Lists.FindOrAdd(Name).Append(ReadObjects(Root, Name));
			}
		}
		return Files.Num() > 0;
	}

	void Read()
	{
		// ids first, so that the order of files and lists does not matter
		Number(TEXT("towns"), Data.TownById);
		Number(TEXT("jobs"), Data.JobById);
		Number(TEXT("places"), Data.PlaceById);
		Number(TEXT("activities"), Data.ActivityById);
		Number(TEXT("plans"), Data.PlanById);
		Number(TEXT("persons"), Data.PersonById);
		Number(TEXT("hooks"), Data.HookById);
		AddBuiltIn(TEXT("sleep"), Data.Sleep, { TEXT("sleep") });
		AddBuiltIn(TEXT("stay_home"), Data.StayHome, { TEXT("sit"), TEXT("sit_table"), TEXT("stand"), TEXT("garden") });
		AddBuiltIn(TEXT("shelter"), Data.Shelter, { TEXT("stand"), TEXT("lean"), TEXT("sit"), TEXT("stand_bar"), TEXT("wait_bus") });

		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("calendar")]) { ReadHoliday(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("towns")])
		{
			Data.Towns.Add(ReadName(O, TEXT("id")));
			Data.TownCentres.Add(ReadPoint(O, TEXT("centre")));
		}
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("jobs")]) { ReadJob(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("places")]) { ReadPlace(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("activities")]) { ReadActivity(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("plans")]) { ReadPlan(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("persons")]) { ReadPerson(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("relations")]) { ReadRelation(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("dialogues")]) { ReadDialogue(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("remarks")]) { ReadRemark(O); }
		for (const TSharedPtr<FJsonObject>& O : Lists[TEXT("hooks")]) { ReadHook(O); }
		Data.Accept = Phrase(TEXT("accept"), Data.Accept, TEXT("Mach ich."), TEXT("Ci penso io."), TEXT("I'll do it."));
		Data.Refuse = Phrase(TEXT("refuse"), Data.Refuse, TEXT("Jetzt nicht."), TEXT("Non adesso."), TEXT("Not now."));
		Data.Leave = Phrase(TEXT("leave"), Data.Leave, TEXT("Auf Wiedersehen."), TEXT("Arrivederci."), TEXT("Goodbye."));
		FindPlacesOfActivities();
		GiveBeds();
		RegisterTexts();
	}

private:
	FPeopleData& Data;
	TArray<FString>& Problems;
	TMap<FString, TArray<TSharedPtr<FJsonObject>>> Lists;
	TArray<FPolyglotTextData> Polyglots;
	/** Where each registered text goes. Filled last, when the arrays no longer move. */
	TArray<TPair<FString, TFunction<FPeopleText*()>>> Targets;

	void Problem(const FString& Where, const FString& What)
	{
		Problems.Add(Where + TEXT(": ") + What);
		UE_LOG(LogHoamatPeople, Warning, TEXT("%s: %s"), *Where, *What);
	}

	void Number(const TCHAR* List, TMap<FName, int32>& Ids)
	{
		TArray<TSharedPtr<FJsonObject>>& Items = Lists[List];
		for (int32 i = 0; i < Items.Num();)
		{
			const FName Id = ReadName(Items[i], TEXT("id"));
			if (Id.IsNone() || Ids.Contains(Id))
			{
				Problem(FString(List) + TEXT(" ") + Id.ToString(), TEXT("id missing or used twice, left out"));
				Items.RemoveAt(i);
				continue;
			}
			Ids.Add(Id, i++);
		}
	}

	/** Appends an activity the code needs if the files do not have it */
	void AddBuiltIn(const TCHAR* Id, int32& Index, std::initializer_list<const TCHAR*> SpotKinds)
	{
		if (const int32* Known = Data.ActivityById.Find(Id))
		{
			Index = *Known;
			return;
		}
		TSharedPtr<FJsonObject> Made = MakeShared<FJsonObject>();
		Made->SetStringField(TEXT("id"), Id);
		TArray<TSharedPtr<FJsonValue>> Kinds;
		for (const TCHAR* Kind : SpotKinds)
		{
			Kinds.Add(MakeShared<FJsonValueString>(Kind));
		}
		Made->SetArrayField(TEXT("spot"), Kinds);
		Index = Lists[TEXT("activities")].Add(Made);
		Data.ActivityById.Add(Id, Index);
	}

	int32 Reference(const TMap<FName, int32>& Ids, const TSharedPtr<FJsonObject>& From, const TCHAR* Field, const FString& Where)
	{
		const FName Id = ReadName(From, Field);
		if (Id.IsNone())
		{
			return INDEX_NONE;
		}
		const int32* Index = Ids.Find(Id);
		if (!Index)
		{
			Problem(Where, FString::Printf(TEXT("%s \"%s\" is unknown"), Field, *Id.ToString()));
		}
		return Index ? *Index : INDEX_NONE;
	}

	/** Reads the languages. The FText follows in RegisterTexts; Target finds the text again then. */
	FPeopleText ReadText(const TSharedPtr<FJsonObject>& From, const FString& Key, TFunction<FPeopleText*()> Target)
	{
		FPeopleText Result;
		if (!From)
		{
			return Result;
		}
		for (int32 i = 0; i < int32(EPeopleLanguage::Count); ++i)
		{
			From->TryGetStringField(LanguageWords[i], Result.Spoken[i]);
		}
		From->TryGetStringField(TEXT("dialect"), Result.Dialect);
		const FString& Native = Result.Spoken[0];
		if (!Native.IsEmpty())
		{
			FPolyglotTextData Text(ELocalizedTextSourceCategory::Game, TEXT("HoamatPeople"), Key, Native, TEXT("de"));
			for (int32 i = 1; i < int32(EPeopleLanguage::Count); ++i)
			{
				if (!Result.Spoken[i].IsEmpty())
				{
					Text.AddLocalizedString(LanguageWords[i], Result.Spoken[i]);
				}
			}
			Polyglots.Add(MoveTemp(Text));
			Targets.Emplace(Key, MoveTemp(Target));
		}
		return Result;
	}

	FPeopleText Phrase(const TCHAR* Key, FPeopleText& Target, const TCHAR* De, const TCHAR* It, const TCHAR* En)
	{
		TSharedPtr<FJsonObject> Text = MakeShared<FJsonObject>();
		Text->SetStringField(TEXT("de"), De);
		Text->SetStringField(TEXT("it"), It);
		Text->SetStringField(TEXT("en"), En);
		return ReadText(Text, FString(TEXT("phrase.")) + Key, [&Target] { return &Target; });
	}

	void RegisterTexts()
	{
		FTextLocalizationManager::Get().RegisterPolyglotTextData(Polyglots);
		for (int32 i = 0; i < Targets.Num(); ++i)
		{
			FPeopleText* Target = Targets[i].Value();
			if (!Target || !FText::FindTextInLiveTable_Advanced(TEXT("HoamatPeople"), Targets[i].Key, Target->Text, &Polyglots[i].GetNativeString()))
			{
				if (Target)
				{
					Target->Text = FText::FromString(Polyglots[i].GetNativeString());
				}
			}
		}
	}

	FPeopleCondition ReadCondition(const TSharedPtr<FJsonObject>& From, const FString& Where)
	{
		FPeopleCondition C;
		if (!From)
		{
			return C;
		}
		for (const auto& Field : From->Values)
		{
			const FString Key(*Field.Key);
			const TSharedPtr<FJsonValue>& Value = Field.Value;
			if (Key.StartsWith(TEXT("_")))
			{
				continue;
			}
			C.bAlways = false;
			TArray<FString> Words;
			if (Value->Type == EJson::Array)
			{
				for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
				{
					FString Word;
					if (Item->TryGetString(Word))
					{
						Words.Add(Word);
					}
				}
			}
			const TSharedPtr<FJsonObject>* Object = nullptr;
			Value->TryGetObject(Object);
			auto Names = [&Words](TArray<FName>& Out) { for (const FString& Word : Words) { Out.Add(FName(*Word)); } };
			auto Interval = [&](TOptional<FFloatInterval>& Out)
			{
				FFloatInterval Range;
				if (ReadInterval(Value, Range)) { Out = Range; }
				else { Problem(Where, Key + TEXT(" must be [min, max]")); }
			};

			if (Key == TEXT("weekday"))
			{
				for (const FString& Word : Words)
				{
					const int32 Day = WordIndex(DayWords, Word);
					C.Weekdays |= Word == TEXT("workday") ? 0x1f : Word == TEXT("weekend") ? 0x60 : Day >= 0 ? 1 << Day : 0;
				}
			}
			else if (Key == TEXT("season")) { for (const FString& Word : Words) { C.Seasons |= 1 << FMath::Max(0, WordIndex(SeasonWords, Word)); } }
			else if (Key == TEXT("weather")) { for (const FString& Word : Words) { C.Weathers |= 1 << FMath::Max(0, WordIndex(WeatherWords, Word)); } }
			else if (Key == TEXT("date") && Words.Num() == 2) { C.DateFrom = ReadDate(Words[0]); C.DateTo = ReadDate(Words[1]); }
			else if (Key == TEXT("time") && Words.Num() == 2) { C.TimeFrom = ReadTime(Words[0], 0); C.TimeTo = ReadTime(Words[1], 1439); }
			else if (Key == TEXT("holiday"))
			{
				if (Value->Type == EJson::Array) { Names(C.Holidays); }
				else { C.Holiday = Value->AsBool() ? 1 : 0; }
			}
			else if (Key == TEXT("met")) { C.Met = Value->AsBool() ? 1 : 0; }
			else if (Key == TEXT("temperature")) { Interval(C.Temperature); }
			else if (Key == TEXT("age")) { Interval(C.Age); }
			else if (Key == TEXT("rep")) { Interval(C.Opinion); }
			else if (Key == TEXT("town_rep")) { Interval(C.TownOpinion); }
			else if (Key == TEXT("person")) { Names(C.Persons); }
			else if (Key == TEXT("job")) { Names(C.Jobs); }
			else if (Key == TEXT("town")) { Names(C.Towns); }
			else if (Key == TEXT("place")) { Names(C.Places); }
			else if (Key == TEXT("doing")) { Names(C.Doing); }
			else if (Key == TEXT("partner")) { Names(C.Partner); }
			else if (Key == TEXT("native")) { Names(C.Native); }
			else if (Key == TEXT("speaks"))
			{
				for (const FString& Word : Words)
				{
					const int32 Language = WordIndex(LanguageWords, Word);
					if (Language >= 0) { C.Speaks.Add(EPeopleLanguage(Language)); }
				}
			}
			else if (Key == TEXT("trait") && Object)
			{
				for (const auto& Trait : (*Object)->Values)
				{
					const int32 Index = PeopleWords::Trait(FString(*Trait.Key));
					FFloatInterval Range;
					if (Index >= 0 && ReadInterval(Trait.Value, Range)) { C.Traits.Emplace(Index, Range); }
				}
			}
			else if (Key == TEXT("remembers") && Object)
			{
				C.Remembers = ReadName(*Object, TEXT("what"));
				C.RememberDays = ReadNumber(*Object, TEXT("days"), 100000);
				C.RememberMin = ReadNumber(*Object, TEXT("min"), 1);
			}
			else if (Key == TEXT("flag"))
			{
				if (Object)
				{
					for (const auto& Flag : (*Object)->Values) { C.Flags.Emplace(FName(*Flag.Key), ValueText(Flag.Value)); }
				}
				else { C.Flags.Emplace(FName(*Value->AsString()), FString()); }
			}
			else if (Key == TEXT("hook") && Object)
			{
				for (const auto& Hook : (*Object)->Values)
				{
					TArray<FName> States = ReadNames(*Object, *FString(*Hook.Key));
					if (States.Num() == 0) { States.Add(FName(*Hook.Value->AsString())); }
					C.Hooks.Emplace(FName(*Hook.Key), States);
				}
			}
			else if (Key == TEXT("any"))
			{
				for (const TSharedPtr<FJsonObject>& Other : ReadObjects(From, TEXT("any"))) { C.Any.Add(ReadCondition(Other, Where)); }
			}
			else if (Key == TEXT("not") && Object) { C.Not.Add(ReadCondition(*Object, Where)); }
			else { Problem(Where, FString::Printf(TEXT("condition \"%s\" is not understood"), *Key)); }
		}
		return C;
	}

	void ReadHoliday(const TSharedPtr<FJsonObject>& O)
	{
		FPeopleHoliday& H = Data.Calendar.AddDefaulted_GetRef();
		H.Id = ReadName(O, TEXT("id"));
		FString Text;
		H.bEaster = !O->TryGetStringField(TEXT("date"), Text);
		H.From = H.bEaster ? int32(ReadNumber(O, TEXT("easter"), 0)) : ReadDate(Text);
		H.To = O->TryGetStringField(TEXT("to"), Text) ? ReadDate(Text) : H.From;
		const FName Kind = ReadName(O, TEXT("kind"));
		H.bPublic = Kind.IsNone() || Kind == TEXT("public");
	}

	void ReadJob(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Jobs.AddDefaulted();
		FPeopleJob& J = Data.Jobs[Index];
		J.Id = ReadName(O, TEXT("id"));
		J.Outfit = ReadName(O, TEXT("outfit"));
		J.Plan = Reference(Data.PlanById, O, TEXT("plan"), TEXT("job ") + J.Id.ToString());
		FPeopleData* D = &Data;
		J.Name = ReadText(ReadObject(O, TEXT("name")), TEXT("job.") + J.Id.ToString(), [D, Index] { return &D->Jobs[Index].Name; });
		J.NameFemale = O->HasField(TEXT("name_f"))
			? ReadText(ReadObject(O, TEXT("name_f")), TEXT("job_f.") + J.Id.ToString(), [D, Index] { return &D->Jobs[Index].NameFemale; }) : J.Name;
	}

	void ReadPlace(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Places.AddDefaulted();
		FPeoplePlace P;
		P.Id = ReadName(O, TEXT("id"));
		const FString Where = TEXT("place ") + P.Id.ToString();
		P.Kind = ReadName(O, TEXT("kind"));
		P.Town = ReadName(O, TEXT("town"));
		FPeopleData* D = &Data;
		P.Name = ReadText(ReadObject(O, TEXT("name")), TEXT("place.") + P.Id.ToString(), [D, Index] { return &D->Places[Index].Name; });
		P.Pos = ReadPoint(O, TEXT("pos"));
		P.Yaw = ReadNumber(O, TEXT("yaw"), 0);
		P.Radius = ReadNumber(O, TEXT("radius"), 10) * MetresToUnits;
		P.Building = ReadName(O, TEXT("building"));
		const TArray<TSharedPtr<FJsonValue>>* Path = nullptr;
		if (O->TryGetArrayField(TEXT("path"), Path))
		{
			for (const TSharedPtr<FJsonValue>& Step : *Path)
			{
				const TArray<TSharedPtr<FJsonValue>>& N = Step->AsArray();
				if (N.Num() == 3)
				{
					P.Path.Add(FVector(N[0]->AsNumber(), N[1]->AsNumber(), N[2]->AsNumber()) * MetresToUnits);
				}
			}
		}
		P.bIndoor = ReadBool(O, TEXT("indoor"), false);
		P.bShelter = ReadBool(O, TEXT("shelter"), P.bIndoor);
		for (const TSharedPtr<FJsonObject>& Row : ReadObjects(O, TEXT("open")))
		{
			FPeopleOpen& Open = P.Open.AddDefaulted_GetRef();
			Open.When = ReadCondition(ReadObject(Row, TEXT("when")), Where);
			Open.From = ReadTime(Row->GetStringField(TEXT("from")), 0);
			Open.To = ReadTime(Row->GetStringField(TEXT("to")), 1440);
			Open.To += Open.To <= Open.From ? PeopleCalendar::MinutesPerDay : 0;
		}

		P.FirstSpot = Data.Spots.Num();
		TMap<FName, int32> GroupByName;
		auto AddSpot = [&](FName Id, int32 Kind, const FVector2D& Offset, float Yaw, int32 Group, bool bIndoor)
		{
			FPeopleSpot& S = Data.Spots.AddDefaulted_GetRef();
			S.Id = Id;
			S.Kind = Kind;
			S.Place = Index;
			S.Group = Group;
			S.bIndoor = bIndoor;
			S.Pos = P.Pos + Offset.GetRotated(P.Yaw);
			S.Yaw = FRotator::NormalizeAxis(P.Yaw + Yaw);
			P.SpotKinds |= 1u << Kind;
			if (Group >= 0)
			{
				Data.Groups[Group].Add(Data.Spots.Num() - 1);
			}
		};
		for (const TSharedPtr<FJsonObject>& Spot : ReadObjects(O, TEXT("spots")))
		{
			FString KindWord;
			Spot->TryGetStringField(TEXT("kind"), KindWord);
			const int32 Kind = PeopleWords::SpotKind(KindWord);
			if (Kind < 0)
			{
				Problem(Where, FString::Printf(TEXT("kind of spot \"%s\" is unknown"), *KindWord));
				continue;
			}
			int32 Group = INDEX_NONE;
			const FName GroupName = ReadName(Spot, TEXT("group"));
			if (!GroupName.IsNone())
			{
				int32& Known = GroupByName.FindOrAdd(GroupName, INDEX_NONE);
				Known = Known < 0 ? Data.Groups.AddDefaulted() : Known;
				Group = Known;
			}
			AddSpot(ReadName(Spot, TEXT("id")), Kind, ReadPoint(Spot, TEXT("offset")), ReadNumber(Spot, TEXT("yaw"), 0), Group, ReadBool(Spot, TEXT("indoor"), P.bIndoor));
		}

		// spots measured on the map: x, y, height, direction and the corners on the way from the door
		static const TCHAR* const Sets[] = { TEXT("points"), TEXT("outside"), TEXT("behind") };
		const TSharedPtr<FJsonObject> Tables = ReadObject(O, TEXT("groups"));
		const TSharedPtr<FJsonObject> Seats = ReadObject(O, TEXT("seat"));
		for (int32 Set = 0; Set < 3; ++Set)
		{
			const TSharedPtr<FJsonObject> Points = ReadObject(O, Sets[Set]);
			if (!Points)
			{
				continue;
			}
			for (const auto& Entry : Points->Values)
			{
				const FString KindWord(*Entry.Key);
				const int32 Kind = PeopleWords::SpotKind(KindWord);
				if (Kind < 0)
				{
					Problem(Where, FString::Printf(TEXT("kind of spot \"%s\" is unknown"), *KindWord));
					continue;
				}
				const bool bGroups = KindWord == TEXT("chat") || KindWord == TEXT("sit_table");
				int32 Group = INDEX_NONE;
				int32 Number = 0;
				// groups of another size than four are listed
				TMap<int32, int32> Listed;
				const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
				if (Set == 0 && Tables && Tables->TryGetArrayField(KindWord, List))
				{
					for (const TSharedPtr<FJsonValue>& Table : *List)
					{
						const int32 New = Data.Groups.AddDefaulted();
						for (const TSharedPtr<FJsonValue>& Seat : Table->AsArray())
						{
							Listed.Add(int32(Seat->AsNumber()), New);
						}
					}
				}
				const TArray<TSharedPtr<FJsonValue>>* Heights = nullptr;
				if (Set == 0 && Seats)
				{
					Seats->TryGetArrayField(KindWord, Heights);
				}
				for (const TSharedPtr<FJsonValue>& Row : Entry.Value->AsArray())
				{
					const TArray<TSharedPtr<FJsonValue>>& N = Row->AsArray();
					if (N.Num() < 3)
					{
						Problem(Where, TEXT("points: x, y and height are needed"));
						continue;
					}
					if (Listed.Num() > 0)
					{
						const int32* Table = Listed.Find(Number);
						Group = Table ? *Table : INDEX_NONE;
					}
					else if (bGroups && Number % 4 == 0)
					{
						Group = Data.Groups.AddDefaulted();
					}
					AddSpot(FName(*KindWord, ++Number + 500 * Set), Kind, FVector2D::ZeroVector, N.Num() > 3 ? N[3]->AsNumber() - P.Yaw : 0, Group, P.bIndoor && Set != 1);
					FPeopleSpot& S = Data.Spots.Last();
					S.bHidden = Set == 2;
					S.Seat = Heights && Heights->IsValidIndex(Number - 1) ? (*Heights)[Number - 1]->AsNumber() * MetresToUnits : 0;
					S.Pos = FVector2D(N[0]->AsNumber(), N[1]->AsNumber()) * MetresToUnits;
					S.Height = N[2]->AsNumber() * MetresToUnits;
					for (int32 i = 4; i + 1 < N.Num(); i += 2)
					{
						S.Via.Add(FVector2D(N[i]->AsNumber(), N[i + 1]->AsNumber()) * MetresToUnits);
					}
				}
			}
		}

		// spots without a given position fill a square grid around the middle of the place
		int32 Total = 0;
		const TSharedPtr<FJsonObject> Auto = ReadObject(O, TEXT("auto"));
		if (Auto)
		{
			for (const auto& Entry : Auto->Values)
			{
				Total += FMath::Max(0, int32(Entry.Value->AsNumber()));
			}
			const int32 Row = FMath::Max(1, FMath::CeilToInt32(FMath::Sqrt(float(Total))));
			int32 Cell = 0;
			for (const auto& Entry : Auto->Values)
			{
				const FString KindWord(*Entry.Key);
				const int32 Kind = PeopleWords::SpotKind(KindWord);
				if (Kind < 0)
				{
					Problem(Where, FString::Printf(TEXT("kind of spot \"%s\" is unknown"), *KindWord));
					continue;
				}
				const bool bGroups = KindWord == TEXT("chat") || KindWord == TEXT("sit_table");
				int32 Group = INDEX_NONE;
				const int32 Count = Entry.Value->AsNumber();
				for (int32 i = 0; i < Count; ++i, ++Cell)
				{
					if (bGroups && i % 4 == 0)
					{
						Group = Data.Groups.AddDefaulted();
					}
					const FVector2D Offset((Cell / Row - (Row - 1) * 0.5f) * AutoSpacing, (Cell % Row - (Row - 1) * 0.5f) * AutoSpacing);
					AddSpot(FName(*KindWord, i + 1), Kind, Offset, bGroups ? 90 * (i % 4) : 0, Group, P.bIndoor);
				}
			}
		}
		P.NumSpots = Data.Spots.Num() - P.FirstSpot;
		// only a room that was built has a list of what is behind its doors
		const bool bNoRoom = P.bIndoor && !P.Building.IsNone() && !O->HasField(TEXT("behind"));
		Data.Places[Index] = MoveTemp(P);
		if (bNoRoom)
		{
			Data.CloseHouse(Index);
		}
	}

	void ReadActivity(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Activities.AddDefaulted();
		FPeopleActivity& A = Data.Activities[Index];
		A.Id = ReadName(O, TEXT("id"));
		const FString Where = TEXT("activity ") + A.Id.ToString();
		FPeopleData* D = &Data;
		A.Name = ReadText(ReadObject(O, TEXT("name")), TEXT("activity.") + A.Id.ToString(), [D, Index] { return &D->Activities[Index].Name; });
		A.Tags = ReadNames(O, TEXT("tags"));
		TArray<FString> Kinds;
		O->TryGetStringArrayField(TEXT("spot"), Kinds);
		for (const FString& Word : Kinds)
		{
			const int32 Kind = PeopleWords::SpotKind(Word);
			if (Kind < 0)
			{
				Problem(Where, FString::Printf(TEXT("kind of spot \"%s\" is unknown"), *Word));
				continue;
			}
			A.SpotKinds.Add(Kind);
			A.SpotMask |= 1u << Kind;
		}
		A.PlaceKinds = ReadNames(O, TEXT("place_kinds"));
		FFloatInterval Minutes;
		if (ReadInterval(O->TryGetField(TEXT("minutes")), Minutes))
		{
			A.MinMinutes = Minutes.Min;
			A.MaxMinutes = Minutes.Max;
		}
		A.bOutdoor = ReadBool(O, TEXT("outdoor"), false);
		A.bAnyWeather = ReadBool(O, TEXT("any_weather"), false);
		A.Gesture = ReadName(O, TEXT("gesture"));
		A.Prop = ReadName(O, TEXT("prop"));
		auto Weights = [&](const TSharedPtr<FJsonObject>& From, float* Out, int32 (*Find)(const FString&))
		{
			if (From)
			{
				for (const auto& Entry : From->Values)
				{
					const int32 Word = Find(FString(*Entry.Key));
					if (Word >= 0) { Out[Word] = Entry.Value->AsNumber(); }
					else { Problem(Where, FString::Printf(TEXT("\"%s\" is unknown"), *FString(*Entry.Key))); }
				}
			}
		};
		Weights(ReadObject(O, TEXT("gives")), A.Gives, &PeopleWords::Need);
		if (const TSharedPtr<FJsonObject> Free = ReadObject(O, TEXT("free_time")))
		{
			A.bFree = true;
			A.Base = ReadNumber(Free, TEXT("base"), 0);
			A.MaxPerDay = ReadNumber(Free, TEXT("max_per_day"), 1);
			A.MaxDistance = ReadNumber(Free, TEXT("max_distance"), 2000) * MetresToUnits;
			A.When = ReadCondition(ReadObject(Free, TEXT("when")), Where);
			Weights(ReadObject(Free, TEXT("needs")), A.NeedWeight, &PeopleWords::Need);
			Weights(ReadObject(Free, TEXT("traits")), A.TraitWeight, &PeopleWords::Trait);
			const TArray<TSharedPtr<FJsonValue>>* Times;
			if (Free->TryGetArrayField(TEXT("times"), Times))
			{
				for (const TSharedPtr<FJsonValue>& Range : *Times)
				{
					const TArray<TSharedPtr<FJsonValue>>* Ends;
					if (Range->TryGetArray(Ends) && Ends->Num() == 2)
					{
						A.Times.Emplace(ReadTime((*Ends)[0]->AsString(), 0), ReadTime((*Ends)[1]->AsString(), 1440));
					}
				}
			}
		}
	}

	TArray<FPeopleBlock> ReadBlocks(const TSharedPtr<FJsonObject>& O, const FString& Where)
	{
		TArray<FPeopleBlock> Result;
		for (const TSharedPtr<FJsonObject>& Entry : ReadObjects(O, TEXT("blocks")))
		{
			FPeopleBlock B;
			B.Id = ReadName(Entry, TEXT("id"));
			B.Key = PeopleMath::Key(B.Id);
			const FString Here = Where + TEXT(" ") + B.Id.ToString();
			auto AddActivity = [&](FName Id, float Weight)
			{
				const int32 Activity = Data.FindActivity(Id);
				if (Activity >= 0) { B.Activities.Emplace(Activity, Weight); }
				else { Problem(Here, FString::Printf(TEXT("activity \"%s\" is unknown"), *Id.ToString())); }
			};
			FString Single;
			if (Entry->TryGetStringField(TEXT("do"), Single)) { AddActivity(FName(*Single), 1); }
			for (const TSharedPtr<FJsonObject>& Choice : ReadObjects(Entry, TEXT("do")))
			{
				AddActivity(ReadName(Choice, TEXT("id")), ReadNumber(Choice, TEXT("weight"), 1));
			}
			FString At;
			Entry->TryGetStringField(TEXT("at"), At);
			B.At = At == TEXT("@home") ? EPeopleAt::Home : At == TEXT("@work") ? EPeopleAt::Work : At == TEXT("@school") ? EPeopleAt::School
				: At == TEXT("@church") ? EPeopleAt::Church : At == TEXT("@any") ? EPeopleAt::Any : EPeopleAt::Place;
			if (B.At == EPeopleAt::Place)
			{
				B.Place = Reference(Data.PlaceById, Entry, TEXT("at"), Here);
			}
			if (B.Activities.Num() == 0 || (B.At == EPeopleAt::Place && B.Place < 0))
			{
				continue;
			}
			FString Time;
			B.From = Entry->TryGetStringField(TEXT("from"), Time) ? ReadTime(Time, 0) : 0;
			B.To = Entry->TryGetStringField(TEXT("to"), Time) ? ReadTime(Time, 0) : 0;
			B.To += B.To <= B.From ? PeopleCalendar::MinutesPerDay : 0;
			B.When = ReadCondition(ReadObject(Entry, TEXT("when")), Here);
			B.bMust = ReadBool(Entry, TEXT("must"), false);
			B.Priority = ReadNumber(Entry, TEXT("priority"), 0);
			B.Chance = ReadNumber(Entry, TEXT("chance"), 1);
			B.Jitter = ReadNumber(Entry, TEXT("jitter"), 10);
			B.With = ReadNames(Entry, TEXT("with"));
			B.bFamily = Entry->TryGetStringField(TEXT("with"), Single) && Single == TEXT("family");
			Result.Add(MoveTemp(B));
		}
		return Result;
	}

	void ReadPlan(const TSharedPtr<FJsonObject>& O)
	{
		FPeoplePlan& P = Data.Plans.AddDefaulted_GetRef();
		P.Id = ReadName(O, TEXT("id"));
		FString Time;
		P.Wake = O->TryGetStringField(TEXT("wake"), Time) ? ReadTime(Time, P.Wake) : P.Wake;
		P.Sleep = O->TryGetStringField(TEXT("sleep"), Time) ? ReadTime(Time, P.Sleep) : P.Sleep;
		P.Sleep += P.Sleep <= P.Wake ? PeopleCalendar::MinutesPerDay : 0;
		P.Blocks = ReadBlocks(O, TEXT("plan ") + P.Id.ToString());
	}

	void ReadPerson(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Persons.AddDefaulted();
		FPeoplePerson& P = Data.Persons[Index];
		P.Id = ReadName(O, TEXT("id"));
		P.Key = PeopleMath::Key(P.Id);
		const FString Where = TEXT("person ") + P.Id.ToString();
		O->TryGetStringField(TEXT("first"), P.First);
		O->TryGetStringField(TEXT("last"), P.Last);
		FString Text;
		P.Gender = O->TryGetStringField(TEXT("gender"), Text) && Text.Len() > 0 ? Text[0] : TEXT('d');
		if (!O->TryGetStringField(TEXT("born"), Text) || !FDateTime::ParseIso8601(*Text, P.Born))
		{
			Problem(Where, TEXT("born is not a date"));
			P.Born = FDateTime(1980, 1, 1);
		}
		P.Town = Reference(Data.TownById, O, TEXT("town"), Where);
		P.Job = Reference(Data.JobById, O, TEXT("job"), Where);
		P.Home = Reference(Data.PlaceById, O, TEXT("home"), Where);
		P.Work = Reference(Data.PlaceById, O, TEXT("work"), Where);
		P.School = Reference(Data.PlaceById, O, TEXT("school"), Where);
		P.Church = Reference(Data.PlaceById, O, TEXT("church"), Where);
		P.Plan = Reference(Data.PlanById, O, TEXT("plan"), Where);
		P.Plan = P.Plan < 0 && P.Job >= 0 ? Data.Jobs[P.Job].Plan : P.Plan;

		for (float& Trait : P.Traits) { Trait = 0.5f; }
		if (const TSharedPtr<FJsonObject> Traits = ReadObject(O, TEXT("traits")))
		{
			for (const auto& Trait : Traits->Values)
			{
				const int32 Word = PeopleWords::Trait(FString(*Trait.Key));
				if (Word >= 0) { P.Traits[Word] = Trait.Value->AsNumber(); }
			}
		}
		if (const TSharedPtr<FJsonObject> Languages = ReadObject(O, TEXT("languages")))
		{
			for (const auto& Language : Languages->Values)
			{
				const int32 Word = WordIndex(LanguageWords, FString(*Language.Key));
				const FString Level = Language.Value->AsString();
				if (Word >= 0) { P.Languages[Word] = Level == TEXT("native") ? 3 : Level == TEXT("good") ? 2 : 1; }
				if (Level == TEXT("native") && P.MotherTongue.IsNone()) { P.MotherTongue = FName(FString(*Language.Key)); }
			}
		}
		for (const TCHAR* Field : { TEXT("mother_tongue"), TEXT("_mother_tongue") })
		{
			const FName Tongue = ReadName(O, Field);
			P.MotherTongue = Tongue.IsNone() ? P.MotherTongue : Tongue;
		}
		P.bDialect = ReadBool(O, TEXT("speaks_dialect"), false);
		if (const TSharedPtr<FJsonObject> Vehicle = ReadObject(O, TEXT("vehicle")))
		{
			P.Vehicle = ReadName(Vehicle, TEXT("type"));
			const TArray<FName> For = ReadNames(Vehicle, TEXT("for"));
			P.bVehicleForWork = For.Contains(TEXT("work"));
			P.bVehicleForFar = For.Num() == 0 || For.Contains(TEXT("far"));
			P.bVehicleAlways = For.Contains(TEXT("always"));
		}
		P.Look.Outfit = P.Job >= 0 ? Data.Jobs[P.Job].Outfit : FName();
		if (const TSharedPtr<FJsonObject> Look = ReadObject(O, TEXT("look")))
		{
			P.Look.Ref = ReadName(Look, TEXT("ref"));
			P.Look.Height = ReadNumber(Look, TEXT("height"), 1.72f);
			P.Look.Build = ReadName(Look, TEXT("build"));
			P.Look.Hair = ReadName(Look, TEXT("hair"));
			const FName Outfit = ReadName(Look, TEXT("outfit"));
			P.Look.Outfit = Outfit.IsNone() ? P.Look.Outfit : Outfit;
			FJsonSerializer::Serialize(Look.ToSharedRef(), TJsonWriterFactory<>::Create(&P.Look.Json));
		}
		if (const TSharedPtr<FJsonObject> Likes = ReadObject(O, TEXT("likes")))
		{
			for (const auto& Like : Likes->Values)
			{
				const int32 Activity = Data.FindActivity(FName(*Like.Key));
				if (Activity >= 0) { P.Likes.Add(Activity, Like.Value->AsNumber()); }
			}
		}
		P.Blocks = ReadBlocks(O, Where);
		FPeopleData* D = &Data;
		P.Bio = ReadText(ReadObject(O, TEXT("bio")), TEXT("person.") + P.Id.ToString(), [D, Index] { return &D->Persons[Index].Bio; });
	}

	void ReadRelation(const TSharedPtr<FJsonObject>& O)
	{
		const int32 A = Reference(Data.PersonById, O, TEXT("a"), TEXT("relation"));
		const int32 B = Reference(Data.PersonById, O, TEXT("b"), TEXT("relation"));
		if (A < 0 || B < 0 || A == B || Data.Persons[A].RelationTo(B))
		{
			return;
		}
		FPeopleRelation Relation;
		Relation.Kind = ReadName(O, TEXT("kind"));
		static const TMap<FName, FName> Reverse = {
			{ TEXT("parent"), TEXT("child") }, { TEXT("child"), TEXT("parent") }, { TEXT("grandparent"), TEXT("grandchild") },
			{ TEXT("grandchild"), TEXT("grandparent") }, { TEXT("boss"), TEXT("employee") }, { TEXT("employee"), TEXT("boss") } };
		static const TSet<FName> Close = { TEXT("spouse"), TEXT("partner"), TEXT("parent"), TEXT("child"), TEXT("sibling"), TEXT("friend"), TEXT("grandparent"), TEXT("grandchild") };
		Relation.Closeness = ReadNumber(O, TEXT("closeness"), Close.Contains(Relation.Kind) ? 0.7f : Relation.Kind == TEXT("rival") ? -0.5f : 0.3f);
		Relation.Other = B;
		Data.Persons[A].Relations.Add(Relation);
		const FName* Other = Reverse.Find(Relation.Kind);
		Relation.Kind = Other ? *Other : Relation.Kind;
		Relation.Other = A;
		Data.Persons[B].Relations.Add(Relation);
	}

	TArray<FPeopleEffect> ReadEffects(const TSharedPtr<FJsonObject>& O, const FString& Where)
	{
		TArray<FPeopleEffect> Result;
		for (const TSharedPtr<FJsonObject>& Entry : ReadObjects(O, TEXT("effects")))
		{
			for (const auto& Field : Entry->Values)
			{
				const FString Key(*Field.Key);
				const TSharedPtr<FJsonObject> Object = ReadObject(Entry, *Key);
				FPeopleEffect E;
				if (Key == TEXT("rep")) { E.Kind = EPeopleEffect::Opinion; E.Number = Field.Value->AsNumber(); }
				else if (Key == TEXT("town_rep")) { E.Kind = EPeopleEffect::TownOpinion; E.Number = Field.Value->AsNumber(); }
				else if (Key == TEXT("rep_of") && Object) { E.Kind = EPeopleEffect::OpinionOf; E.Name = ReadName(Object, TEXT("person")); E.Number = ReadNumber(Object, TEXT("add"), 0); }
				else if (Key == TEXT("remember")) { E.Kind = EPeopleEffect::Remember; E.Name = ReadName(Entry, *Key); }
				else if (Key == TEXT("gesture")) { E.Kind = EPeopleEffect::Gesture; E.Name = ReadName(Entry, *Key); }
				else if (Key == TEXT("lead_to")) { E.Kind = EPeopleEffect::LeadTo; E.Name = ReadName(Entry, *Key); }
				else if (Key == TEXT("event") && Object) { E.Kind = EPeopleEffect::Event; E.Name = ReadName(Object, TEXT("name")); E.Value = ValueText(Object->TryGetField(TEXT("value"))); }
				else if ((Key == TEXT("flag") || Key == TEXT("hook")) && Object)
				{
					for (const auto& Pair : Object->Values)
					{
						E.Kind = Key == TEXT("flag") ? EPeopleEffect::Flag : EPeopleEffect::Hook;
						E.Name = FName(*Pair.Key);
						E.Value = ValueText(Pair.Value);
						Result.Add(E);
					}
					continue;
				}
				else
				{
					Problem(Where, FString::Printf(TEXT("effect \"%s\" is not understood"), *Key));
					continue;
				}
				Result.Add(E);
			}
		}
		return Result;
	}

	void ReadDialogue(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Dialogues.Num();
		FPeopleDialogue G;
		G.Id = ReadName(O, TEXT("id"));
		const FString Where = TEXT("dialogue ") + G.Id.ToString();
		G.Who = ReadCondition(ReadObject(O, TEXT("who")), Where);
		G.When = ReadCondition(ReadObject(O, TEXT("when")), Where);
		G.Priority = ReadNumber(O, TEXT("priority"), 0);
		const FName Repeat = ReadName(O, TEXT("repeat"));
		G.Repeat = Repeat == TEXT("daily") ? EPeopleRepeat::Daily : Repeat == TEXT("once") ? EPeopleRepeat::Once : EPeopleRepeat::Always;
		const TSharedPtr<FJsonObject> Nodes = ReadObject(O, TEXT("nodes"));
		if (!Nodes)
		{
			Problem(Where, TEXT("has no nodes"));
			return;
		}
		TMap<FName, int32> NodeById;
		for (const auto& Entry : Nodes->Values)
		{
			NodeById.Add(FName(*Entry.Key), NodeById.Num());
		}
		FPeopleData* D = &Data;
		for (const auto& Entry : Nodes->Values)
		{
			const FString Id(*Entry.Key);
			const TSharedPtr<FJsonObject> From = ReadObject(Nodes, *Id);
			const int32 Node = G.Nodes.AddDefaulted();
			if (!From)
			{
				continue;
			}
			const FString Key = G.Id.ToString() + TEXT(".") + Id;
			FPeopleNode& N = G.Nodes[Node];
			N.Id = FName(*Id);
			TArray<TSharedPtr<FJsonObject>> Texts = ReadObjects(From, TEXT("text"));
			if (const TSharedPtr<FJsonObject> Single = ReadObject(From, TEXT("text")))
			{
				Texts.Add(Single);
			}
			for (int32 i = 0; i < Texts.Num(); ++i)
			{
				N.Texts.Add(ReadText(Texts[i], FString::Printf(TEXT("talk.%s.%d"), *Key, i), [D, Index, Node, i] { return &D->Dialogues[Index].Nodes[Node].Texts[i]; }));
			}
			N.Gesture = ReadName(From, TEXT("gesture"));
			N.Mood = ReadName(From, TEXT("mood"));
			N.Voice = ReadName(From, TEXT("voice"));
			N.Effects = ReadEffects(From, Where);
			N.Next = Reference(NodeById, From, TEXT("next"), Where);
			for (const TSharedPtr<FJsonObject>& Option : ReadObjects(From, TEXT("choices")))
			{
				const int32 Choice = N.Choices.AddDefaulted();
				FPeopleChoice& C = N.Choices[Choice];
				C.Text = ReadText(ReadObject(Option, TEXT("text")), FString::Printf(TEXT("choice.%s.%d"), *Key, Choice),
					[D, Index, Node, Choice] { return &D->Dialogues[Index].Nodes[Node].Choices[Choice].Text; });
				C.When = ReadCondition(ReadObject(Option, TEXT("when")), Where);
				C.Effects = ReadEffects(Option, Where);
				C.Next = Reference(NodeById, Option, TEXT("next"), Where);
			}
		}
		G.Start = Reference(NodeById, O, TEXT("start"), Where);
		G.Start = FMath::Max(0, G.Start);
		Data.Dialogues.Add(MoveTemp(G));
	}

	void ReadRemark(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Remarks.AddDefaulted();
		FPeopleRemark& R = Data.Remarks[Index];
		R.Id = ReadName(O, TEXT("id"));
		const FString Where = TEXT("remark ") + R.Id.ToString();
		R.Event = ReadName(O, TEXT("event"));
		R.Who = ReadCondition(ReadObject(O, TEXT("who")), Where);
		R.When = ReadCondition(ReadObject(O, TEXT("when")), Where);
		R.Priority = ReadNumber(O, TEXT("priority"), 0);
		R.Cooldown = ReadNumber(O, TEXT("cooldown"), 10);
		R.Gesture = ReadName(O, TEXT("gesture"));
		FPeopleData* D = &Data;
		const TArray<TSharedPtr<FJsonObject>> Texts = ReadObjects(O, TEXT("texts"));
		for (int32 i = 0; i < Texts.Num(); ++i)
		{
			R.Texts.Add(ReadText(Texts[i], FString::Printf(TEXT("remark.%s.%d"), *R.Id.ToString(), i), [D, Index, i] { return &D->Remarks[Index].Texts[i]; }));
		}
	}

	void ReadHook(const TSharedPtr<FJsonObject>& O)
	{
		const int32 Index = Data.Hooks.AddDefaulted();
		FPeopleHook& H = Data.Hooks[Index];
		H.Id = ReadName(O, TEXT("id"));
		H.Giver = Reference(Data.PersonById, O, TEXT("giver"), TEXT("hook ") + H.Id.ToString());
		H.State = ReadName(O, TEXT("state"));
		H.States = ReadNames(O, TEXT("states"));
		if (const TSharedPtr<FJsonObject> Target = ReadObject(O, TEXT("target")))
		{
			for (const auto& Field : Target->Values)
			{
				H.TargetKind = FName(*Field.Key);
				H.Target = FName(*Field.Value->AsString());
			}
		}
		FPeopleData* D = &Data;
		H.Title = ReadText(ReadObject(O, TEXT("title")), TEXT("hook.") + H.Id.ToString(), [D, Index] { return &D->Hooks[Index].Title; });
	}

	void FindPlacesOfActivities()
	{
		// without place_kinds an activity is offered wherever strangers may go
		static const TSet<FName> Private = { TEXT("home"), TEXT("farm"), TEXT("vineyard"), TEXT("orchard"), TEXT("field"), TEXT("cellar"),
			TEXT("office"), TEXT("workshop"), TEXT("school"), TEXT("kindergarten"), TEXT("building_site"), TEXT("fire_station") };
		for (FPeopleActivity& A : Data.Activities)
		{
			for (int32 i = 0; i < Data.Places.Num(); ++i)
			{
				const FPeoplePlace& P = Data.Places[i];
				if ((P.SpotKinds & A.SpotMask) && (A.PlaceKinds.Num() > 0 ? A.PlaceKinds.Contains(P.Kind) : !Private.Contains(P.Kind)))
				{
					A.Places.Add(i);
				}
			}
		}
	}

	/** Everybody has an own bed, so that sleeping never needs a search */
	void GiveBeds()
	{
		const int32 SleepKind = PeopleWords::SpotKind(TEXT("sleep"));
		TSet<int32> Taken;
		for (FPeoplePerson& P : Data.Persons)
		{
			if (P.Home < 0)
			{
				Problem(TEXT("person ") + P.Id.ToString(), TEXT("has no home"));
				continue;
			}
			const FPeoplePlace& Home = Data.Places[P.Home];
			for (int32 s = Home.FirstSpot; s < Home.FirstSpot + Home.NumSpots && P.Bed < 0; ++s)
			{
				if (Data.Spots[s].Kind == SleepKind && !Taken.Contains(s))
				{
					P.Bed = s;
					Taken.Add(s);
				}
			}
			if (P.Bed < 0)
			{
				Problem(TEXT("person ") + P.Id.ToString(), TEXT("has no bed at home"));
			}
		}
	}
};

FVector2D FPeopleData::EntranceOf(int32 Place, int32 Spot) const
{
	if (Places.IsValidIndex(Place) && Places[Place].Path.Num() > 0)
	{
		return FVector2D(Places[Place].Path[0]);
	}
	return Spots.IsValidIndex(Spot) ? Spots[Spot].Pos : Places.IsValidIndex(Place) ? Places[Place].Pos : FVector2D::ZeroVector;
}

void FPeopleData::CloseHouse(int32 Place)
{
	FPeoplePlace& P = Places[Place];
	P.bClosed = P.Path.Num() > 0;
	for (int32 i = P.FirstSpot; P.bClosed && i < P.FirstSpot + P.NumSpots; ++i)
	{
		Spots[i].bHidden |= Spots[i].bIndoor;
	}
}

FVector FPeopleData::DoorOf(int32 Place) const
{
	return Places[Place].Path.Num() > 0 ? Places[Place].Path.Last() : FVector(Places[Place].Pos, 0);
}

bool FPeopleData::Load(const FString& Folder, TArray<FString>& Problems)
{
	*this = FPeopleData();
	FPeopleReader Reader(*this, Problems);
	if (!Reader.ReadFiles(Folder))
	{
		return false;
	}
	Reader.Read();
	UE_LOG(LogHoamatPeople, Log, TEXT("%d persons, %d places, %d spots, %d activities, %d dialogues, %d remarks, %d problems"),
		Persons.Num(), Places.Num(), Spots.Num(), Activities.Num(), Dialogues.Num(), Remarks.Num(), Problems.Num());
	return Persons.Num() > 0;
}
