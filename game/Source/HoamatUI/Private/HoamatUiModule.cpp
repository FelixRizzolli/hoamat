#include "HoamatUiText.h"
#include "Modules/ModuleManager.h"

class FHoamatUiModule : public IModuleInterface
{
	virtual void StartupModule() override { HoamatUi::LoadTexts(); }
};

IMPLEMENT_MODULE(FHoamatUiModule, HoamatUI);
