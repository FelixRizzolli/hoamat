#include "HoamatCatalog.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TMap<FString, FString> ReadLabel(const FJsonObject& From)
	{
		TMap<FString, FString> Out;
		const TSharedPtr<FJsonObject>* Texts;
		if (From.TryGetObjectField(TEXT("label"), Texts))
		{
			for (const auto& Text : (*Texts)->Values)
			{
				Out.Add(FString(*Text.Key), Text.Value->AsString());
			}
		}
		return Out;
	}

	TArray<FName> ReadPeople(const FJsonObject& From)
	{
		TArray<FString> Names;
		From.TryGetStringArrayField(TEXT("people"), Names);
		TArray<FName> Out;
		for (const FString& Name : Names)
		{
			Out.Add(*Name);
		}
		return Out;
	}

	/** Linear red, green, blue from 0 to 1 */
	bool ReadColour(const FJsonObject& From, const TCHAR* Field, FLinearColor& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
		if (!From.TryGetArrayField(Field, Parts) || Parts->Num() < 3)
		{
			return false;
		}
		Out = FLinearColor((*Parts)[0]->AsNumber(), (*Parts)[1]->AsNumber(), (*Parts)[2]->AsNumber());
		return true;
	}
}

const FHoamatCatalog& FHoamatCatalog::Get()
{
	static const FHoamatCatalog Catalog = []
	{
		FHoamatCatalog New;
		const FString Folder = FPaths::ProjectContentDir() / TEXT("Hoamat/Characters/Catalog");
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*.json")), true, false);
		Files.Sort();
		for (const FString& File : Files)
		{
			New.Read(Folder / File);
		}
		return New;
	}();
	return Catalog;
}

void FHoamatCatalog::Read(const FString& File)
{
	FString Text;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root)
		|| !Root || !Root->TryGetArrayField(TEXT("entries"), List))
	{
		UE_LOG(LogTemp, Error, TEXT("Character catalog: cannot read %s"), *File);
		return;
	}
	for (const TSharedPtr<FJsonValue>& Value : *List)
	{
		const FJsonObject& Item = *Value->AsObject();
		FHoamatEntry Entry;
		Entry.Id = *Item.GetStringField(TEXT("id"));
		const FString Kind = Item.GetStringField(TEXT("kind"));
		Entry.Kind = Kind == TEXT("choice") ? EHoamatEntry::Choice : Kind == TEXT("colour") ? EHoamatEntry::Colour : EHoamatEntry::Slider;
		Entry.Page = *Item.GetStringField(TEXT("page"));
		Entry.Group = *Item.GetStringField(TEXT("group"));
		FString View;
		Entry.View = Item.TryGetStringField(TEXT("view"), View) ? *View : TEXT("full");
		Entry.Label = ReadLabel(Item);
		Entry.People = ReadPeople(Item);
		Item.TryGetBoolField(TEXT("sides"), Entry.bSides);
		double Number;
		if (Item.TryGetNumberField(TEXT("min"), Number)) { Entry.Min = Number; }
		if (Item.TryGetNumberField(TEXT("max"), Number)) { Entry.Max = Number; }
		if (Entry.Kind == EHoamatEntry::Slider && Item.TryGetNumberField(TEXT("default"), Number)) { Entry.Default = Number; }
		if (Entry.Kind == EHoamatEntry::Choice) { Entry.DefaultOption = *Item.GetStringField(TEXT("default")); }
		if (Entry.Kind == EHoamatEntry::Colour) { ReadColour(Item, TEXT("default"), Entry.DefaultColour); }
		const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
		if (Item.TryGetArrayField(TEXT("options"), Options))
		{
			for (const TSharedPtr<FJsonValue>& OptionValue : *Options)
			{
				const FJsonObject& From = *OptionValue->AsObject();
				FHoamatOption& Option = Entry.Options.AddDefaulted_GetRef();
				Option.Id = *From.GetStringField(TEXT("id"));
				Option.Label = ReadLabel(From);
				Option.People = ReadPeople(From);
				FLinearColor Colour;
				if (ReadColour(From, TEXT("swatch"), Colour)) { Option.Swatch = Colour; }
			}
		}
		if (Find(Entry.Id))
		{
			UE_LOG(LogTemp, Error, TEXT("Character catalog: %s appears twice"), *Entry.Id.ToString());
			continue;
		}
		Entries.Add(MoveTemp(Entry));
	}
}

const FHoamatEntry* FHoamatCatalog::Find(FName Id) const
{
	if (const FHoamatEntry* Found = Entries.FindByPredicate([Id](const FHoamatEntry& Entry) { return Entry.Id == Id; }))
	{
		return Found;
	}
	FString Base = Id.ToString();
	const FHoamatEntry* Found = Base.RemoveFromEnd(TEXT(".r")) ? Find(FName(*Base)) : nullptr;
	return Found && Found->bSides ? Found : nullptr;
}

FString FHoamatCatalog::Text(const TMap<FString, FString>& Label, const FString& Language)
{
	const FString* Found = Label.Find(Language);
	Found = Found ? Found : Label.Find(TEXT("en"));
	return Found ? *Found : Label.Num() ? Label.CreateConstIterator().Value() : FString();
}
