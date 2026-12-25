#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class SWidget;

/** Pictures of keys and gamepad buttons */
namespace HoamatKeys
{
	/** Names the buttons as on a PlayStation controller */
	void UsePlayStation(bool bOn);
	TSharedRef<SWidget> Make(const FKey& Key, bool bDimmed = false);
}
