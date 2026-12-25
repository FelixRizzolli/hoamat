#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "HoamatCatalog.h"
#include "HoamatCharacterData.h"

class AHoamatCharacter;
class FJsonObject;
#include "HoamatCreatorSave.h"

/**
 * Everything the creator does with a character, without any interface: the current look, undo and redo,
 * presets, random looks and saved characters. Texts and limits come from Catalog/Creator/creator.json.
 */
class FHoamatCreatorModel
{
public:
	void Init(AHoamatCharacter* InCharacter, const FString& InSaveSlot);

	const FHoamatLook& GetLook() const { return Current; }
	AHoamatCharacter* GetCharacter() const { return Character.Get(); }

	/** Id of the base body in use, for example Man */
	FName PersonId() const { return PersonIdOf(Current.Person); }
	FName PersonIdOf(int32 Person) const;
	int32 NumPeople() const;
	static bool Allowed(const TArray<FName>& People, FName Person) { return People.IsEmpty() || People.Contains(Person); }

	/** Entries of a page that exist for the current person, in catalog order */
	TArray<const FHoamatEntry*> EntriesOf(FName Page) const;
	TArray<const FHoamatOption*> OptionsOf(const FHoamatEntry& Entry) const;
	/** Pages that have entries for the current person, in the order of creator.json */
	TArray<FName> Pages() const;

	float GetSlider(const FHoamatEntry& Entry) const;
	FName GetChoice(const FHoamatEntry& Entry) const;
	FLinearColor GetColour(const FHoamatEntry& Entry) const;
	bool IsChanged(const FHoamatEntry& Entry) const;

	void SetSlider(const FHoamatEntry& Entry, float Value);
	/** The value of one side, the same as GetSlider for entries without sides */
	float GetSide(const FHoamatEntry& Entry, bool bRight) const;
	/** Several sliders at once, on one side of the person if symmetry is off */
	void SetSides(const TArray<TPair<const FHoamatEntry*, float>>& Values, bool bRight);
	/** Off: the two sides of the face are changed one by one */
	bool IsSymmetric() const { return bSymmetric; }
	void SetSymmetric(bool bOn) { bSymmetric = bOn; }
	void SetChoice(const FHoamatEntry& Entry, FName Option);
	void SetColour(const FHoamatEntry& Entry, const FLinearColor& Colour);
	void SetPerson(int32 Person);
	void Reset(const FHoamatEntry& Entry);
	void ResetPage(FName Page);
	void ResetAll();
	void Randomise(int32 Seed);
	void ApplyPreset(int32 Index);

	/** While a slider is dragged, all its changes are one step of undo */
	void BeginGesture();
	void EndGesture();
	bool CanUndo() const { return UndoSteps.Num() > 0; }
	bool CanRedo() const { return RedoSteps.Num() > 0; }
	void Undo();
	void Redo();

	/** Shows the look from before the changes: as opened, loaded or saved last */
	void SetCompare(bool bOn);
	bool IsComparing() const { return bComparing; }
	/** Base body of the look on screen, which is the earlier one while comparing */
	int32 ShownPerson() const { return bComparing ? Before.Person : Current.Person; }

	const FString& GetName() const { return Name; }
	void SetName(const FString& NewName) { Name = NewName.TrimStartAndEnd().Left(32); }

	const TArray<struct FHoamatSavedCharacter>& Saved() const;
	bool SaveAsNew();
	bool Overwrite(int32 Index);
	bool Load(int32 Index);
	bool Delete(int32 Index);

	// settings and texts
	const FString& GetLanguage() const { return Language; }
	void SetLanguage(const FString& NewLanguage);
	float GetUiScale() const { return UiScale; }
	void SetUiScale(float Scale);

	/** A fixed text of the interface */
	FString T(const TCHAR* Key) const;
	/** A label from an object of creator.json such as "pages", else the id made readable */
	FString Label(const TCHAR* Table, FName Id) const;
	int32 NumPresets() const;
	FString PresetLabel(int32 Index) const;
	TArray<FLinearColor> Palette() const;
	const FJsonObject& Settings() const { return *Config; }

private:
	TWeakObjectPtr<AHoamatCharacter> Character;
	TSharedPtr<FJsonObject> Config;
	TStrongObjectPtr<UHoamatCreatorSave> Store;
	FString SaveSlot;
	bool bStoreWritable = true;

	FHoamatLook Current;
	FHoamatLook Before;
	TArray<FHoamatLook> UndoSteps;
	TArray<FHoamatLook> RedoSteps;
	/** Values that the other person does not have, kept for switching back */
	TMap<int32, FHoamatLook> Stash;
	FName LastKey;
	double LastTime = 0;
	bool bGesture = false;
	bool bGestureStepped = false;
	bool bSymmetric = true;
	bool bComparing = false;

	FString Name;
	FString Language = TEXT("en");
	float UiScale = 1;

	void Change(FName Key, const FHoamatLook& New);
	void Show();
	/** Removes what the catalog does not know or the person does not have */
	void Sanitise(FHoamatLook& Look, FHoamatLook* Removed = nullptr) const;
	TArray<TSharedPtr<class FJsonValue>> Presets() const;
	bool WriteStore();
};
