#include "AdsCamera.hpp"
#include "Logger.hpp"
#include "Unreal.hpp"

#include "SDK/DeadIsland_classes.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <optional>

namespace ADSFix::AdsCamera {
namespace {
using Clock = std::chrono::steady_clock;
using Camera = SDK::APlayerCameraManager;
using View = SDK::FMinimalViewInfo;
using CacheSetter = View *(*)(Camera *, const View &);

struct CameraZoom {
  ObjectIdentity<SDK::ADIPlayerCharacter> player;
  ObjectIdentity<SDK::ADIPlayerCameraManager> camera;
  Clock::time_point lastFrame;
  float targetFov;
  float desiredWeight;
  float displayedWeight = 0.0f;
  bool smooth;
  bool reported = false;
};

std::atomic<CacheSetter> originalSetter{nullptr};
void **installedSlot = nullptr;
void **rejectedSlot = nullptr;
thread_local std::optional<CameraZoom> zoom;

bool IsPlayerView(const SDK::ADIPlayerCameraManager *camera,
                  const SDK::ADIPlayerCharacter &player) {
  return IsLive(camera) && camera->PCOwner &&
         camera->PCOwner == player.Controller &&
         camera->ViewTarget.Target == &player;
}

void Apply(Camera &camera, const View *published) {
  if (!zoom || zoom->camera.address != &camera)
    return;
  auto *player = zoom->player.Get();
  auto *trackedCamera = zoom->camera.Get();
  if (!player || player->PlayerCameraManager != trackedCamera ||
      !IsPlayerView(trackedCamera, *player)) {
    Restore();
    return;
  }
  auto &view = camera.CameraCachePrivate.POV;
  if (published != &view)
    return;

  const auto now = Clock::now();
  // Let a short blend finish if the weapon reverses before its learned ramp
  // has completed. Ordinary weapon ramps already move slower than this.
  constexpr std::chrono::duration<float> catchUp =
      std::chrono::milliseconds(60);
  const float step =
      zoom->smooth
          ? std::chrono::duration<float>(now - zoom->lastFrame) / catchUp
          : 1.0f;
  zoom->lastFrame = now;
  zoom->displayedWeight =
      std::clamp(zoom->desiredWeight, zoom->displayedWeight - step,
                 zoom->displayedWeight + step);
  if (zoom->displayedWeight <= 0.0f && zoom->desiredWeight <= 0.0f) {
    Restore();
    return;
  }
  const float baseline = view.FOV;
  if (!(baseline > 0.0f && baseline < 180.0f))
    return;
  view.FOV = std::lerp(baseline, zoom->targetFov, zoom->displayedWeight);
  if (zoom->displayedWeight == 1.0f && !zoom->reported) {
    zoom->reported = true;
    Logger::Debug(std::format("Published ADS FOV {:.2f} deg (game {:.2f} deg).",
                              view.FOV, baseline));
  }
}

View *Publish(Camera *camera, const View &view) {
  auto *published =
      originalSetter.load(std::memory_order_acquire)(camera, view);
  try {
    Apply(*camera, published);
  } catch (const std::exception &error) {
    OutputDebugStringA(error.what());
  }
  return published;
}

bool IsCacheSetter(const unsigned char *code) {
  // The setter adjusts this to the cache POV and tail-calls its assignment.
  constexpr unsigned char prefix[]{0x48, 0x81, 0xc1, 0x30, 0x24, 0, 0, 0xe9};
  constexpr unsigned char padding[]{0xcc, 0xcc, 0xcc, 0xcc};
  static_assert(offsetof(Camera, CameraCachePrivate) +
                    offsetof(SDK::FCameraCacheEntry, POV) ==
                0x2430);
  MEMORY_BASIC_INFORMATION memory{};
  if (!VirtualQuery(code, &memory, sizeof(memory)) ||
      memory.AllocationBase != GetModuleHandleW(nullptr) ||
      memory.State != MEM_COMMIT || memory.Protect != PAGE_EXECUTE_READ ||
      memory.RegionSize -
              (reinterpret_cast<std::uintptr_t>(code) -
               reinterpret_cast<std::uintptr_t>(memory.BaseAddress)) <
          16)
    return false;
  return std::memcmp(code, prefix, sizeof(prefix)) == 0 &&
         std::memcmp(code + 12, padding, sizeof(padding)) == 0;
}

bool InstallFor(SDK::ADIPlayerCameraManager &camera) {
  constexpr std::size_t cacheSetterSlot = 0x650 / sizeof(void *);
  if (!camera.VTable)
    return false;
  auto **slot = static_cast<void **>(camera.VTable) + cacheSetterSlot;
  if (slot == installedSlot)
    return true;
  if (installedSlot || slot == rejectedSlot)
    return false;

  auto *entry = *slot;
  DWORD protection = 0;
  if (!IsCacheSetter(static_cast<const unsigned char *>(entry)) ||
      !VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection)) {
    rejectedSlot = slot;
    Logger::Info("ADS camera setter could not be verified or enabled.");
    return false;
  }
  originalSetter.store(reinterpret_cast<CacheSetter>(entry),
                       std::memory_order_release);
  const bool installed =
      InterlockedCompareExchangePointer(
          slot, reinterpret_cast<void *>(&Publish), entry) == entry;
  DWORD previousProtection = 0;
  VirtualProtect(slot, sizeof(*slot), protection, &previousProtection);
  if (!installed) {
    rejectedSlot = slot;
    Logger::Info("ADS camera slot changed during installation.");
    return false;
  }
  installedSlot = slot;
  Logger::Info("ADS camera hook installed on the local player's camera class.");
  return true;
}
} // namespace

void Restore() { zoom.reset(); }

void FinishZoom() {
  if (zoom && zoom->smooth)
    zoom->desiredWeight = 0.0f;
  else
    Restore();
}

void Update(SDK::ADIPlayerCharacter &player, float targetFov, float weight,
            bool smooth) {
  auto *camera = player.PlayerCameraManager;
  if (!(targetFov > 0.0f) || !IsPlayerView(camera, player)) {
    Restore();
    return;
  }
  if (!zoom || zoom->camera.Get() != camera || zoom->player.Get() != &player) {
    if (weight <= 0.0f || !InstallFor(*camera)) {
      Restore();
      return;
    }
    zoom.emplace(CameraZoom{ObjectIdentity(&player), ObjectIdentity(camera),
                            Clock::now(), targetFov, weight, 0.0f, smooth});
  }
  if (zoom->targetFov != targetFov)
    zoom->reported = false;
  zoom->targetFov = targetFov;
  zoom->desiredWeight = weight;
  zoom->smooth = smooth;
}
} // namespace ADSFix::AdsCamera
