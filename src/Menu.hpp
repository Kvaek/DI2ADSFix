#pragma once

namespace SDK {
class UObject;
class UFunction;
} // namespace SDK

namespace AimScale {
struct Config;

namespace Menu {
void ResolveFunctions();
void InvalidateDescription();
bool HandleEvent(SDK::UObject *object, SDK::UFunction *function, void *params,
                 Config &settings);
void AfterEvent(SDK::UObject *object, SDK::UFunction *function,
                const void *params);
} // namespace Menu
} // namespace AimScale
