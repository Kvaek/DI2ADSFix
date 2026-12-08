#pragma once

namespace SDK {
class ADIPlayerCharacter;
}

namespace ADSFix::AdsCamera {
void Update(SDK::ADIPlayerCharacter &player, float targetFov, float weight,
            bool smooth);
void FinishZoom();
void Restore();
} // namespace ADSFix::AdsCamera
