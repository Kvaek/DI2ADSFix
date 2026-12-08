#pragma once

namespace SDK {
class UObject;
class UFunction;
namespace Params {
struct AimDownSightsStateChangeAction_OnAimDownSightsHandlerStateChanged;
}
} // namespace SDK

namespace ADSFix {
struct Config;
using ADSParameters = SDK::Params::
    AimDownSightsStateChangeAction_OnAimDownSightsHandlerStateChanged;

bool ResolveMouseTurnScale();
void UpdateADS(const ADSParameters *event,
               SDK::UFunction *selectedHandlerGetter, const Config &settings);
bool RampUpdateDue(const Config &settings);
void OnActorEndPlay(const SDK::UObject *actor);
} // namespace ADSFix
