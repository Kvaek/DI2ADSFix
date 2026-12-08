#pragma once

namespace SDK {
class ADIPlayerCharacter;
}

namespace AimScale::AdsCamera {
void Update(SDK::ADIPlayerCharacter &player, float targetFov, float weight);
void Restore();
} // namespace AimScale::AdsCamera
