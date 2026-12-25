#pragma once

#include "HoamatAnimalCore.h"

/** Small scenes that show whether the animals behave. The same ones run on Linux and as a test in the engine. */
struct FAnimalScenes
{
	const FAnimalData& Data;
	TArray<FString> Failed;
	TArray<FString> Notes;
	int32 Checks = 0;

	explicit FAnimalScenes(const FAnimalData& InData) : Data(InData) {}
	void RunAll();

private:
	void Check(bool bOk, const FString& What);
	void Vehicles();
	void Cows();
	void Room();
	void Fence();
	void Goats();
	void Dogs();
	void Bees();
	void DayAndYear();
	void SaveAndLoad();
	void Everywhere();
};
