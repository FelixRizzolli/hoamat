#pragma once

#include "CoreMinimal.h"

namespace HoamatUi
{
	/** Plays a sound of Content/Hoamat/UI/sounds.json with the volume the player set for the menus */
	void PlayTone(const UObject* WorldContext, FName Id);
}
