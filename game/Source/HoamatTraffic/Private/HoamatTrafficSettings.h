#pragma once

#include "HoamatTrafficSim.h"

namespace HoamatTraffic
{
	/** Folder with traffic.json, looks.json and the lane files */
	FString DataFolder();

	/** Reads traffic.json. Maps: name of the map to name of the lane file */
	bool ReadSettings(FSettings& Settings, TMap<FString, FString>& Maps, FString& Error);

	/** Reads <Name>.lanes */
	bool ReadNetwork(const FString& Name, FNetwork& Net, FString& Error);
}
