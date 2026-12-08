#include "AdsCamera.hpp"
#include "Logger.hpp"
#include "Unreal.hpp"

#include "SDK/DeadIsland_classes.hpp"

#include <cmath>
#include <format>
#include <optional>

namespace AimScale::AdsCamera {
namespace {
struct ModifiedFov {
  ObjectIdentity<SDK::ADIPlayerCameraManager> camera;
  float original;
  float applied;
  bool reported = false;
};

std::optional<ModifiedFov> modifiedFov;

} // namespace

void Restore() {
  if (!modifiedFov)
    return;
  if (auto *camera = modifiedFov->camera.Get();
      camera && camera->CameraCachePrivate.POV.FOV == modifiedFov->applied) {
    camera->CameraCachePrivate.POV.FOV = modifiedFov->original;
  }
  modifiedFov.reset();
}

void Update(SDK::ADIPlayerCharacter &player, float targetFov, float weight) {
  if (targetFov <= 0.0f || weight <= 0.0f) {
    Restore();
    return;
  }

  auto *camera = player.PlayerCameraManager;
  if (modifiedFov && modifiedFov->camera.Get() != camera)
    Restore();
  if (!IsLive(camera) || !camera->PCOwner ||
      camera->PCOwner != player.Controller ||
      camera->ViewTarget.Target != &player) {
    Restore();
    return;
  }

  auto &view = camera->CameraCachePrivate.POV;
  if (!(view.FOV > 0.0f && view.FOV < 180.0f))
    return;

  if (!modifiedFov) {
    modifiedFov.emplace(
        ModifiedFov{ObjectIdentity(camera), view.FOV, view.FOV});
    Logger::Debug(std::format(
        "ADS camera baseline: {:.2f} deg. Requested scoped FOV: {:.2f} deg.",
        view.FOV, targetFov));
  } else if (view.FOV != modifiedFov->applied) {
    modifiedFov->original = view.FOV;
  }

  view.FOV = std::lerp(modifiedFov->original, targetFov, weight);
  modifiedFov->applied = view.FOV;
  if (weight >= 1.0f && !modifiedFov->reported) {
    Logger::Debug(std::format(
        "ADS camera cache FOV: {:.2f} deg (game baseline {:.2f} deg).",
        view.FOV, modifiedFov->original));
    modifiedFov->reported = true;
  }
}
} // namespace AimScale::AdsCamera
