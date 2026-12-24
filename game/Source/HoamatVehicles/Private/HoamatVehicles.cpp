#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"

class FHoamatVehiclesModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		// The chassis is a plain box, not a skeletal mesh, so the engine creates no suspension
		// constraints for it. This makes it push the body with suspension forces instead.
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Vehicle.DisableConstraintSuspension")))
		{
			Variable->Set(1, ECVF_SetByCode);
		}
	}
};

IMPLEMENT_MODULE(FHoamatVehiclesModule, HoamatVehicles);
