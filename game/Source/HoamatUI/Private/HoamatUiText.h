#pragma once

#include "CoreMinimal.h"

/** All words of the interface, from Content/Hoamat/UI/text.json. They follow the language at once. */
namespace HoamatUi
{
	/** Reads the texts and hands them to the localisation of the engine */
	void LoadTexts();
	bool HasText(const FString& Key);

	FText T(const FString& Key);
	FText T(const FString& Key, const FText& A);
	FText T(const FString& Key, const FText& A, const FText& B);

	FText Number(double Value, int32 Decimals = 0);
	FText Money(double Euros);
	/** Hours and minutes */
	FText Duration(double Seconds);
	/** Universal time, shown in local time */
	FText Date(const FDateTime& When);

	/** Shown in miles and feet instead of kilometres and metres */
	void SetImperial(bool bOn);
	bool IsImperial();
	FText Distance(double Metres);
	FText Height(double Metres);
	FText HeightAboveSea(double Metres);
	FText Speed(double Kmh);
	/** Number for a speed in the units in use */
	double SpeedValue(double Kmh);

	/** de, it or en */
	FString Language();

	/** Name of a key or button. Symbols for gamepads are drawn by the key widgets. */
	FText KeyName(const FKey& Key);

	/** A file in Content/Hoamat */
	FString DataFile(const TCHAR* Name);
	TSharedPtr<class FJsonObject> LoadJson(const TCHAR* Name);
}
