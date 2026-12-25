#include "HoamatCreatorModel.h"

#include "Dom/JsonObject.h"
#include "HoamatCharacter.h"
#include "HoamatCreatorSave.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr int32 UndoLimit = 200;
	/** Changes of one value that follow each other faster than this are one step of undo */
	constexpr double SameStepSeconds = 0.8;

	bool Same(const FHoamatLook& A, const FHoamatLook& B)
	{
		return FHoamatLook::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}

	TMap<FString, FString> Texts(const TSharedPtr<FJsonObject>& Object)
	{
		TMap<FString, FString> Out;
		if (Object)
		{
			for (const auto& Text : Object->Values)
			{
				Out.Add(FString(*Text.Key), Text.Value->AsString());
			}
		}
		return Out;
	}

	TSharedPtr<FJsonObject> Child(const TSharedPtr<FJsonObject>& From, const FString& Field)
	{
		const TSharedPtr<FJsonObject>* Out = nullptr;
		return From && From->TryGetObjectField(Field, Out) ? *Out : nullptr;
	}
}

void FHoamatCreatorModel::Init(AHoamatCharacter* InCharacter, const FString& InSaveSlot)
{
	Character = InCharacter;
	SaveSlot = InSaveSlot;

	const FString File = FPaths::ProjectContentDir() / TEXT("Hoamat/Characters/Catalog/Creator/creator.json");
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Config) || !Config)
	{
		UE_LOG(LogTemp, Error, TEXT("Creator: cannot read %s"), *File);
		Config = MakeShared<FJsonObject>();
	}

	const bool bExists = UGameplayStatics::DoesSaveGameExist(SaveSlot, 0);
	Store.Reset(bExists ? Cast<UHoamatCreatorSave>(UGameplayStatics::LoadGameFromSlot(SaveSlot, 0)) : nullptr);
	// a file that cannot be read, or one of a newer game, must not be written over
	bStoreWritable = !bExists || (Store && Store->Version <= UHoamatCreatorSave::CurrentVersion);
	if (!Store)
	{
		Store.Reset(NewObject<UHoamatCreatorSave>());
	}

	Language = Store->Language;
	if (Language.IsEmpty())
	{
		const FString System = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
		Language = System == TEXT("de") || System == TEXT("it") ? System : TEXT("en");
	}
	UiScale = FMath::Clamp(Store->UiScale, 0.5f, 2.f);

	Current = Character->GetLook();
	Before = Current;
}

FName FHoamatCreatorModel::PersonIdOf(int32 Person) const
{
	const AHoamatCharacter* Who = Character.Get();
	return Who && Who->People.IsValidIndex(Person) && Who->People[Person] ? Who->People[Person]->Id : NAME_None;
}

int32 FHoamatCreatorModel::NumPeople() const
{
	return Character.IsValid() ? Character->People.Num() : 0;
}

TArray<const FHoamatEntry*> FHoamatCreatorModel::EntriesOf(FName Page) const
{
	TArray<const FHoamatEntry*> Out;
	for (const FHoamatEntry& Entry : FHoamatCatalog::Get().GetEntries())
	{
		if (Entry.Page == Page && Allowed(Entry.People, PersonId()))
		{
			Out.Add(&Entry);
		}
	}
	return Out;
}

TArray<const FHoamatOption*> FHoamatCreatorModel::OptionsOf(const FHoamatEntry& Entry) const
{
	TArray<const FHoamatOption*> Out;
	for (const FHoamatOption& Option : Entry.Options)
	{
		if (Allowed(Option.People, PersonId()))
		{
			Out.Add(&Option);
		}
	}
	return Out;
}

TArray<FName> FHoamatCreatorModel::Pages() const
{
	TArray<FName> Used;
	for (const FHoamatEntry& Entry : FHoamatCatalog::Get().GetEntries())
	{
		if (Allowed(Entry.People, PersonId()))
		{
			Used.AddUnique(Entry.Page);
		}
	}
	TArray<FName> Out;
	TArray<FString> Order;
	Config->TryGetStringArrayField(TEXT("pageOrder"), Order);
	for (const FString& Page : Order)
	{
		if (Used.Remove(*Page))
		{
			Out.Add(*Page);
		}
	}
	Out.Append(Used);
	return Out;
}

float FHoamatCreatorModel::GetSlider(const FHoamatEntry& Entry) const
{
	const float* Value = Current.Sliders.Find(Entry.Id);
	return Value ? *Value : Entry.Default;
}

FName FHoamatCreatorModel::GetChoice(const FHoamatEntry& Entry) const
{
	const FName* Value = Current.Choices.Find(Entry.Id);
	return Value ? *Value : Entry.DefaultOption;
}

FLinearColor FHoamatCreatorModel::GetColour(const FHoamatEntry& Entry) const
{
	const FLinearColor* Value = Current.Colours.Find(Entry.Id);
	return Value ? *Value : Entry.DefaultColour;
}

bool FHoamatCreatorModel::IsChanged(const FHoamatEntry& Entry) const
{
	switch (Entry.Kind)
	{
	case EHoamatEntry::Slider: return !FMath::IsNearlyEqual(GetSlider(Entry), Entry.Default, 0.001f)
		|| !FMath::IsNearlyEqual(GetSide(Entry, true), Entry.Default, 0.001f);
	case EHoamatEntry::Choice: return GetChoice(Entry) != Entry.DefaultOption;
	default: return !GetColour(Entry).Equals(Entry.DefaultColour, 0.001f);
	}
}

void FHoamatCreatorModel::Show()
{
	if (Character.IsValid())
	{
		Character->SetLook(bComparing ? Before : Current);
	}
}

void FHoamatCreatorModel::Change(FName Key, const FHoamatLook& New)
{
	const bool bWasComparing = bComparing;
	bComparing = false;
	if (!Same(Current, New))
	{
		const double Now = FPlatformTime::Seconds();
		const bool bSameStep = (bGesture && bGestureStepped) || (!Key.IsNone() && Key == LastKey && Now - LastTime < SameStepSeconds);
		bGestureStepped = bGesture;
		if (!bSameStep)
		{
			UndoSteps.Add(Current);
			if (UndoSteps.Num() > UndoLimit)
			{
				UndoSteps.RemoveAt(0);
			}
		}
		RedoSteps.Reset();
		LastKey = Key;
		LastTime = Now;
		Current = New;
		Show();
	}
	else if (bWasComparing)
	{
		Show();
	}
}

void FHoamatCreatorModel::BeginGesture()
{
	bGesture = true;
	bGestureStepped = false;
	LastKey = NAME_None;
}

void FHoamatCreatorModel::EndGesture()
{
	bGesture = false;
	LastKey = NAME_None;
}

void FHoamatCreatorModel::Undo()
{
	if (CanUndo())
	{
		RedoSteps.Add(Current);
		Current = UndoSteps.Pop();
		LastKey = NAME_None;
		bComparing = false;
		Show();
	}
}

void FHoamatCreatorModel::Redo()
{
	if (CanRedo())
	{
		UndoSteps.Add(Current);
		Current = RedoSteps.Pop();
		LastKey = NAME_None;
		bComparing = false;
		Show();
	}
}

void FHoamatCreatorModel::SetCompare(bool bOn)
{
	bComparing = bOn;
	Show();
}

namespace
{
	/** A missing value means the default, a missing right side the same as the left */
	void Put(FHoamatLook& Look, const FHoamatEntry& Entry, float Left, float Right)
	{
		Left = FMath::Clamp(Left, Entry.Min, Entry.Max);
		Right = FMath::Clamp(Right, Entry.Min, Entry.Max);
		if (FMath::IsNearlyEqual(Left, Entry.Default, 0.001f))
		{
			Look.Sliders.Remove(Entry.Id);
		}
		else
		{
			Look.Sliders.Add(Entry.Id, Left);
		}
		if (Entry.bSides && !FMath::IsNearlyEqual(Left, Right, 0.001f))
		{
			Look.Sliders.Add(FHoamatCatalog::RightOf(Entry.Id), Right);
		}
		else if (Entry.bSides)
		{
			Look.Sliders.Remove(FHoamatCatalog::RightOf(Entry.Id));
		}
	}

	float Read(const FHoamatLook& Look, const FHoamatEntry& Entry, bool bRight)
	{
		const float* Value = bRight && Entry.bSides ? Look.Sliders.Find(FHoamatCatalog::RightOf(Entry.Id)) : nullptr;
		Value = Value ? Value : Look.Sliders.Find(Entry.Id);
		return Value ? *Value : Entry.Default;
	}
}

float FHoamatCreatorModel::GetSide(const FHoamatEntry& Entry, bool bRight) const
{
	return Read(bComparing ? Before : Current, Entry, bRight);
}

void FHoamatCreatorModel::SetSlider(const FHoamatEntry& Entry, float Value)
{
	FHoamatLook New = Current;
	Value = FMath::Clamp(Value, Entry.Min, Entry.Max);
	// without symmetry the slider of the panel moves both sides and keeps what differs between them
	const float Right = bSymmetric ? Value : Read(Current, Entry, true) + Value - Read(Current, Entry, false);
	Put(New, Entry, Value, Right);
	Change(Entry.Id, New);
}

void FHoamatCreatorModel::SetSides(const TArray<TPair<const FHoamatEntry*, float>>& Values, bool bRight)
{
	FHoamatLook New = Current;
	for (const TPair<const FHoamatEntry*, float>& Value : Values)
	{
		const FHoamatEntry& Entry = *Value.Key;
		const bool bBoth = bSymmetric || !Entry.bSides;
		Put(New, Entry, bBoth || !bRight ? Value.Value : Read(New, Entry, false), bBoth || bRight ? Value.Value : Read(New, Entry, true));
	}
	Change(TEXT("sculpt"), New);
}

void FHoamatCreatorModel::SetChoice(const FHoamatEntry& Entry, FName Option)
{
	FHoamatLook New = Current;
	New.Choices.Add(Entry.Id, Option);
	Change(NAME_None, New);
}

void FHoamatCreatorModel::SetColour(const FHoamatEntry& Entry, const FLinearColor& Colour)
{
	FHoamatLook New = Current;
	New.Colours.Add(Entry.Id, Colour);
	Change(Entry.Id, New);
}

void FHoamatCreatorModel::SetPerson(int32 Person)
{
	if (Person == Current.Person || Person < 0 || Person >= NumPeople())
	{
		return;
	}
	FHoamatLook New = Current;
	New.Person = Person;
	FHoamatLook Removed;
	Sanitise(New, &Removed);
	// give back what was taken away when this person was left
	if (const FHoamatLook* Old = Stash.Find(Person))
	{
		for (const auto& Value : Old->Sliders) { if (!New.Sliders.Contains(Value.Key)) { New.Sliders.Add(Value.Key, Value.Value); } }
		for (const auto& Value : Old->Choices) { if (!New.Choices.Contains(Value.Key)) { New.Choices.Add(Value.Key, Value.Value); } }
		for (const auto& Value : Old->Colours) { if (!New.Colours.Contains(Value.Key)) { New.Colours.Add(Value.Key, Value.Value); } }
		Sanitise(New);
	}
	Stash.Add(Current.Person, Removed);
	Change(NAME_None, New);
}

void FHoamatCreatorModel::Sanitise(FHoamatLook& Look, FHoamatLook* Removed) const
{
	const FName Person = PersonIdOf(Look.Person);
	const FHoamatCatalog& Catalog = FHoamatCatalog::Get();
	const auto Entry = [&Catalog, Person](FName Id, EHoamatEntry Kind) -> const FHoamatEntry*
	{
		const FHoamatEntry* Found = Catalog.Find(Id);
		return Found && Found->Kind == Kind && Allowed(Found->People, Person) ? Found : nullptr;
	};
	for (auto It = Look.Sliders.CreateIterator(); It; ++It)
	{
		if (const FHoamatEntry* Found = Entry(It->Key, EHoamatEntry::Slider))
		{
			It->Value = FMath::Clamp(It->Value, Found->Min, Found->Max);
		}
		else
		{
			if (Removed) { Removed->Sliders.Add(It->Key, It->Value); }
			It.RemoveCurrent();
		}
	}
	for (auto It = Look.Choices.CreateIterator(); It; ++It)
	{
		const FHoamatEntry* Found = Entry(It->Key, EHoamatEntry::Choice);
		const FName Value = It->Value;
		if (!Found || !Found->Options.ContainsByPredicate([Value, Person](const FHoamatOption& O) { return O.Id == Value && Allowed(O.People, Person); }))
		{
			if (Removed) { Removed->Choices.Add(It->Key, It->Value); }
			It.RemoveCurrent();
		}
	}
	for (auto It = Look.Colours.CreateIterator(); It; ++It)
	{
		if (!Entry(It->Key, EHoamatEntry::Colour))
		{
			if (Removed) { Removed->Colours.Add(It->Key, It->Value); }
			It.RemoveCurrent();
		}
	}
}

void FHoamatCreatorModel::Reset(const FHoamatEntry& Entry)
{
	FHoamatLook New = Current;
	New.Sliders.Remove(Entry.Id);
	New.Sliders.Remove(FHoamatCatalog::RightOf(Entry.Id));
	New.Choices.Remove(Entry.Id);
	New.Colours.Remove(Entry.Id);
	Change(NAME_None, New);
}

void FHoamatCreatorModel::ResetPage(FName Page)
{
	FHoamatLook New = Current;
	for (const FHoamatEntry* Entry : EntriesOf(Page))
	{
		New.Sliders.Remove(Entry->Id);
		New.Sliders.Remove(FHoamatCatalog::RightOf(Entry->Id));
		New.Choices.Remove(Entry->Id);
		New.Colours.Remove(Entry->Id);
	}
	Change(NAME_None, New);
}

void FHoamatCreatorModel::ResetAll()
{
	FHoamatLook New;
	New.Person = Current.Person;
	Stash.Reset();
	Change(NAME_None, New);
}

void FHoamatCreatorModel::Randomise(int32 Seed)
{
	FRandomStream Random(Seed);
	const TSharedPtr<FJsonObject> Limits = Child(Config, TEXT("random"));
	const TSharedPtr<FJsonObject> Spreads = Child(Limits, TEXT("spreadById"));
	const TSharedPtr<FJsonObject> Chances = Child(Limits, TEXT("chanceByPage"));
	const TSharedPtr<FJsonObject> ChancesById = Child(Limits, TEXT("chanceById"));
	double Spread = 0.5;
	TArray<FString> Keep;
	if (Limits)
	{
		Limits->TryGetNumberField(TEXT("spread"), Spread);
		Limits->TryGetStringArrayField(TEXT("keep"), Keep);
	}
	const TArray<FLinearColor> Swatches = Palette();

	FHoamatLook New;
	New.Person = Current.Person;
	for (const FHoamatEntry& Entry : FHoamatCatalog::Get().GetEntries())
	{
		if (!Allowed(Entry.People, PersonId()))
		{
			continue;
		}
		// kept entries stay as they are
		if (Keep.Contains(Entry.Id.ToString()))
		{
			if (const float* Value = Current.Sliders.Find(Entry.Id)) { New.Sliders.Add(Entry.Id, *Value); }
			if (const FName* Value = Current.Choices.Find(Entry.Id)) { New.Choices.Add(Entry.Id, *Value); }
			if (const FLinearColor* Value = Current.Colours.Find(Entry.Id)) { New.Colours.Add(Entry.Id, *Value); }
			continue;
		}
		double Chance = 1;
		if (Chances)
		{
			Chances->TryGetNumberField(Entry.Page.ToString(), Chance);
		}
		// what is rare in a village is rare here too
		if (ChancesById)
		{
			ChancesById->TryGetNumberField(Entry.Id.ToString(), Chance);
		}
		if (Random.FRand() >= Chance)
		{
			continue;
		}
		if (Entry.Kind == EHoamatEntry::Slider)
		{
			double Part = Spread;
			if (Spreads)
			{
				Spreads->TryGetNumberField(Entry.Id.ToString(), Part);
			}
			// two draws: values near the default are more likely than extremes
			const float Draw = Random.FRand() - Random.FRand();
			New.Sliders.Add(Entry.Id, Entry.Default + Draw * Part * (Draw < 0 ? Entry.Default - Entry.Min : Entry.Max - Entry.Default));
		}
		else if (Entry.Kind == EHoamatEntry::Choice)
		{
			TArray<const FHoamatOption*> Options = OptionsOf(Entry);
			// what nobody wears by chance, for all and for this person; it can still be chosen by hand
			for (const FString& Whose : { FString(TEXT("all")), PersonId().ToString() })
			{
				TArray<FString> Skipped;
				const TSharedPtr<FJsonObject> Skip = Child(Child(Limits, TEXT("skip")), *Whose);
				if (Skip && Skip->TryGetStringArrayField(Entry.Id.ToString(), Skipped))
				{
					Options.RemoveAll([&](const FHoamatOption* Option) { return Skipped.Contains(Option->Id.ToString()); });
				}
			}
			if (Options.Num())
			{
				New.Choices.Add(Entry.Id, Options[Random.RandHelper(Options.Num())]->Id);
			}
		}
		else
		{
			// only colours that somebody has chosen for this entry, never any colour of the rainbow
			TArray<FLinearColor> Own;
			for (const FHoamatOption* Option : OptionsOf(Entry))
			{
				if (Option->Swatch)
				{
					Own.Add(*Option->Swatch);
				}
			}
			if (Own.Num())
			{
				New.Colours.Add(Entry.Id, Own[Random.RandHelper(Own.Num())]);
			}
		}
	}
	// a dress is worn without trousers
	if (const TSharedPtr<FJsonObject> Without = Child(Limits, TEXT("without")))
	{
		for (const auto& Rule : Without->Values)
		{
			const FName* Worn = New.Choices.Find(*FString(Rule.Key));
			const TSharedPtr<FJsonObject> Left = Worn ? Child(Rule.Value->AsObject(), *Worn->ToString()) : nullptr;
			if (Left)
			{
				for (const auto& Off : Left->Values)
				{
					New.Choices.Add(*FString(Off.Key), *Off.Value->AsString());
				}
			}
		}
	}
	// pairs, like the two eyes, are nearly always the same
	if (const TSharedPtr<FJsonObject> Same = Child(Limits, TEXT("same")))
	{
		double Chance = 1;
		Limits->TryGetNumberField(TEXT("sameChance"), Chance);
		for (const auto& Pair : Same->Values)
		{
			const FName To(*FString(Pair.Key));
			if (Keep.Contains(To.ToString()) || Random.FRand() >= Chance)
			{
				continue;
			}
			New.Choices.Remove(To);
			if (const FName* From = New.Choices.Find(*Pair.Value->AsString()))
			{
				const FName Value = *From;
				New.Choices.Add(To, Value);
			}
		}
	}
	Change(NAME_None, New);
}

TArray<TSharedPtr<FJsonValue>> FHoamatCreatorModel::Presets() const
{
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	return Config->TryGetArrayField(TEXT("presets"), List) ? *List : TArray<TSharedPtr<FJsonValue>>();
}

int32 FHoamatCreatorModel::NumPresets() const
{
	return Presets().Num();
}

FString FHoamatCreatorModel::PresetLabel(int32 Index) const
{
	return FHoamatCatalog::Text(Texts(Child(Presets()[Index]->AsObject(), TEXT("label"))), Language);
}

void FHoamatCreatorModel::ApplyPreset(int32 Index)
{
	const TArray<TSharedPtr<FJsonValue>> List = Presets();
	if (!List.IsValidIndex(Index))
	{
		return;
	}
	const TSharedPtr<FJsonObject> Preset = List[Index]->AsObject();
	FHoamatLook New;
	New.Person = Current.Person;
	const auto Take = [&New](const TSharedPtr<FJsonObject>& From)
	{
		if (const TSharedPtr<FJsonObject> Values = Child(From, TEXT("sliders")))
		{
			for (const auto& Value : Values->Values) { New.Sliders.Add(FName(*Value.Key), Value.Value->AsNumber()); }
		}
		if (const TSharedPtr<FJsonObject> Values = Child(From, TEXT("choices")))
		{
			for (const auto& Value : Values->Values) { New.Choices.Add(FName(*Value.Key), FName(*Value.Value->AsString())); }
		}
		if (const TSharedPtr<FJsonObject> Values = Child(From, TEXT("colours")))
		{
			for (const auto& Value : Values->Values)
			{
				const TArray<TSharedPtr<FJsonValue>>& Parts = Value.Value->AsArray();
				if (Parts.Num() >= 3)
				{
					New.Colours.Add(FName(*Value.Key), FLinearColor(Parts[0]->AsNumber(), Parts[1]->AsNumber(), Parts[2]->AsNumber()));
				}
			}
		}
	};
	Take(Preset);
	// what differs between the people, such as Lederhosen and Dirndl
	if (const TSharedPtr<FJsonObject> ByPerson = Child(Preset, TEXT("byPerson")))
	{
		if (const TSharedPtr<FJsonObject> Own = Child(ByPerson, *PersonId().ToString()))
		{
			Take(Own);
		}
	}
	Sanitise(New);
	Change(NAME_None, New);
}

const TArray<FHoamatSavedCharacter>& FHoamatCreatorModel::Saved() const
{
	return Store->Characters;
}

bool FHoamatCreatorModel::WriteStore()
{
	Store->Version = UHoamatCreatorSave::CurrentVersion;
	Store->Language = Language;
	Store->UiScale = UiScale;
	return bStoreWritable && UGameplayStatics::SaveGameToSlot(Store.Get(), SaveSlot, 0);
}

bool FHoamatCreatorModel::SaveAsNew()
{
	Store->Characters.AddDefaulted();
	if (!Overwrite(Store->Characters.Num() - 1))
	{
		Store->Characters.Pop();
		return false;
	}
	return true;
}

bool FHoamatCreatorModel::Overwrite(int32 Index)
{
	if (!Store->Characters.IsValidIndex(Index))
	{
		return false;
	}
	const FHoamatSavedCharacter Old = Store->Characters[Index];
	FHoamatSavedCharacter& Entry = Store->Characters[Index];
	Entry.Name = Name.IsEmpty() ? FString::Printf(TEXT("%s %d"), *T(TEXT("unnamed")), Index + 1) : Name;
	Entry.Person = PersonId();
	Entry.Saved = FDateTime::Now();
	Entry.Look = Current;
	if (!WriteStore())
	{
		Store->Characters[Index] = Old;
		return false;
	}
	Name = Store->Characters[Index].Name;
	Before = Current;
	return true;
}

bool FHoamatCreatorModel::Load(int32 Index)
{
	if (!Store->Characters.IsValidIndex(Index))
	{
		return false;
	}
	const FHoamatSavedCharacter& Entry = Store->Characters[Index];
	FHoamatLook New = Entry.Look;
	for (int32 Person = 0; Person < NumPeople(); ++Person)
	{
		if (PersonIdOf(Person) == Entry.Person)
		{
			New.Person = Person;
		}
	}
	New.Person = FMath::Clamp(New.Person, 0, FMath::Max(NumPeople() - 1, 0));
	Sanitise(New);
	Name = Entry.Name;
	Stash.Reset();
	Before = New;
	Change(NAME_None, New);
	return true;
}

bool FHoamatCreatorModel::Delete(int32 Index)
{
	if (!Store->Characters.IsValidIndex(Index))
	{
		return false;
	}
	const FHoamatSavedCharacter Old = Store->Characters[Index];
	Store->Characters.RemoveAt(Index);
	if (!WriteStore())
	{
		Store->Characters.Insert(Old, Index);
		return false;
	}
	return true;
}

void FHoamatCreatorModel::SetLanguage(const FString& NewLanguage)
{
	Language = NewLanguage;
	WriteStore();
}

void FHoamatCreatorModel::SetUiScale(float Scale)
{
	UiScale = Scale;
	WriteStore();
}

FString FHoamatCreatorModel::T(const TCHAR* Key) const
{
	const TSharedPtr<FJsonObject> Text = Child(Child(Config, TEXT("texts")), Key);
	return Text ? FHoamatCatalog::Text(Texts(Text), Language) : FString(Key);
}

FString FHoamatCreatorModel::Label(const TCHAR* Table, FName Id) const
{
	if (const TSharedPtr<FJsonObject> Text = Child(Child(Config, Table), Id.ToString()))
	{
		return FHoamatCatalog::Text(Texts(Text), Language);
	}
	FString Out = Id.ToString().Replace(TEXT("_"), TEXT(" "));
	if (!Out.IsEmpty())
	{
		Out[0] = FChar::ToUpper(Out[0]);
	}
	return Out;
}

TArray<FLinearColor> FHoamatCreatorModel::Palette() const
{
	TArray<FString> Hex;
	Config->TryGetStringArrayField(TEXT("palette"), Hex);
	TArray<FLinearColor> Out;
	for (const FString& Colour : Hex)
	{
		Out.Add(FLinearColor::FromSRGBColor(FColor::FromHex(Colour)));
	}
	return Out;
}
