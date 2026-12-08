#include "ADSSensitivity.hpp"
#include "AdsCamera.hpp"
#include "Config.hpp"
#include "Logger.hpp"
#include "Unreal.hpp"

#include "SDK/DeadIsland_classes.hpp"
#include "SDK/DeadIsland_parameters.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>

namespace ADSFix {
namespace {
using Clock = std::chrono::steady_clock;
using State = SDK::EAimDownSightsHandlerState;

struct WeaponTiming {
  ObjectIdentity<SDK::UModularAimDownSightsHandler> handler;
  float zoomInSeconds = 0.0f;
  float zoomOutSeconds = 0.0f;
  std::optional<Clock::time_point> started;
  State startState = State::Inactive;
};

std::array<std::optional<WeaponTiming>, 16> timings;
std::size_t nextTimingSlot = 0;

const WeaponTiming &RecordTiming(SDK::UModularAimDownSightsHandler *handler,
                                 const ADSParameters &event,
                                 Clock::time_point now) {
  auto entry = std::ranges::find_if(timings, [handler](const auto &timing) {
    return timing && timing->handler.Get() == handler;
  });
  if (entry == timings.end()) {
    entry = timings.begin() + nextTimingSlot;
    nextTimingSlot = (nextTimingSlot + 1) % timings.size();
    entry->emplace(WeaponTiming{ObjectIdentity(handler)});
  }
  auto &timing = **entry;

  if ((event.OldState == State::Inactive &&
       event.NewState == State::ZoomingIn) ||
      (event.OldState == State::Zoomed &&
       event.NewState == State::ZoomingOut)) {
    timing.started = now;
    timing.startState = event.NewState;
  } else if (timing.started) {
    const auto elapsed =
        std::chrono::duration<float>(now - *timing.started).count();
    if (elapsed > 0.0f && elapsed <= 5.0f &&
        event.OldState == timing.startState) {
      if (timing.startState == State::ZoomingIn &&
          event.NewState == State::Zoomed) {
        timing.zoomInSeconds = elapsed;
        Logger::Debug(std::format("Learned weapon zoom-in time {:.0f} ms",
                                  elapsed * 1000.0f));
      } else if (timing.startState == State::ZoomingOut &&
                 event.NewState == State::Inactive) {
        timing.zoomOutSeconds = elapsed;
        Logger::Debug(std::format("Learned weapon zoom-out time {:.0f} ms",
                                  elapsed * 1000.0f));
      }
    }
    timing.started.reset();
  }
  return timing;
}

float RampDuration(float fallback, float measured) {
  return fallback > 0.0f && measured > 0.0f ? measured : fallback;
}

struct ActiveScale {
  ObjectIdentity<SDK::ADIPlayerCharacter> player;
  ObjectIdentity<SDK::UModularAimDownSightsHandler> handler;
  ObjectIdentity<SDK::URangedWeaponModulesComponent> modules;
  float original;
  float applied;
  Clock::time_point started;
  Clock::time_point lastUpdate;
  float rampStartScale;
  float rampSeconds;
  bool ramping;
  bool zoomingOut = false;
  unsigned intermediateUpdates = 0;
  float fovWeight = 0.0f;
  float rampStartFovWeight = 0.0f;
};

std::optional<ActiveScale> active;
std::size_t mouseTurnScaleOffset = 0;

float &MouseTurnScale(SDK::ADIPlayerCharacter &player) {
  return *reinterpret_cast<float *>(reinterpret_cast<unsigned char *>(&player) +
                                    mouseTurnScaleOffset);
}

void Restore(bool finishCamera = false) {
  if (!active)
    return;
  auto *player = active->player.Get();
  const float original = active->original;
  const bool ownsScale = player && MouseTurnScale(*player) == active->applied;
  if (finishCamera)
    AdsCamera::FinishZoom();
  else
    AdsCamera::Restore();
  active.reset();
  if (ownsScale) {
    MouseTurnScale(*player) = original;
    Logger::Debug(std::format("MouseTurnScale restored to {:.6f}", original));
  }
}

SDK::ADIPlayerCharacter *LocalPlayer() {
  auto *engine = SDK::UEngine::GetEngine();
  if (!IsLive(engine) || !IsLive(engine->GameViewport))
    return nullptr;
  auto *controller =
      SDK::UGameplayStatics::GetPlayerController(engine->GameViewport, 0);
  if (!IsLive(controller) || !controller->IsLocalController())
    return nullptr;
  auto *pawn =
      SDK::UGameplayStatics::GetPlayerCharacter(engine->GameViewport, 0);
  auto *playerClass = SDK::ADIPlayerCharacter::StaticClass();
  if (!IsLive(pawn) || !playerClass || !pawn->IsA(playerClass))
    return nullptr;
  return static_cast<SDK::ADIPlayerCharacter *>(pawn);
}

SDK::UModularAimDownSightsHandler *
SelectedHandler(SDK::URangedWeaponModulesComponent *modules,
                SDK::UFunction *getter) {
  if (!IsLive(modules))
    return nullptr;
  SDK::Params::RangedWeaponModulesComponent_GetSelectedAimDownSightsHandler
      params{};
  const auto flags = getter->FunctionFlags;
  getter->FunctionFlags |= 0x400;
  modules->ProcessEvent(getter, &params);
  getter->FunctionFlags = flags;
  return IsLive(params.ReturnValue) ? params.ReturnValue : nullptr;
}
} // namespace

bool ResolveMouseTurnScale() {
  auto *character = SDK::ADIPlayerCharacter::StaticClass();
  if (!character)
    return false;
  constexpr auto floatProperty =
      static_cast<std::uint64_t>(SDK::EClassCastFlags::FloatProperty);
  for (auto *field = character->ChildProperties; field; field = field->Next) {
    if (!field->ClassPrivate ||
        !(field->ClassPrivate->CastFlags & floatProperty) ||
        field->Name.ToString() != "MouseTurnScale")
      continue;
    const auto *property = static_cast<const SDK::FProperty *>(field);
    if (property->ArrayDim != 1 || property->ElementSize != sizeof(float) ||
        property->Offset <= 0 || property->Offset % alignof(float) ||
        character->Size < static_cast<int>(sizeof(float)) ||
        property->Offset > character->Size - static_cast<int>(sizeof(float)))
      return false;
    mouseTurnScaleOffset = static_cast<std::size_t>(property->Offset);
    return true;
  }
  return false;
}

void UpdateADS(const ADSParameters *event,
               SDK::UFunction *selectedHandlerGetter, const Config &settings) {
  if (!active && !event)
    return;

  auto *player = LocalPlayer();
  auto *modules = player ? player->RangedWeaponModulesComponent : nullptr;
  auto *selected = SelectedHandler(modules, selectedHandlerGetter);
  if (player && event && event->AimDownSightsHandler != selected &&
      IsLive(event->AimDownSightsHandler)) {
    auto *moduleClass = SDK::URangedWeaponModulesComponent::StaticClass();
    for (auto *outer = event->AimDownSightsHandler->Outer;
         moduleClass && IsLive(outer); outer = outer->Outer) {
      if (!outer->IsA(moduleClass))
        continue;
      auto *weaponModules =
          static_cast<SDK::URangedWeaponModulesComponent *>(outer);
      if (weaponModules->CurrentUser == player &&
          SelectedHandler(weaponModules, selectedHandlerGetter) ==
              event->AimDownSightsHandler) {
        modules = weaponModules;
        selected = event->AimDownSightsHandler;
      }
      break;
    }
  }

  auto *activeModules = active ? active->modules.Get() : nullptr;
  auto *trackedHandler = selected;
  if (activeModules && activeModules != modules && player &&
      activeModules->CurrentUser == player) {
    trackedHandler = SelectedHandler(activeModules, selectedHandlerGetter);
  }
  const bool switchingHandler =
      selected && event && selected == event->AimDownSightsHandler &&
      selected != trackedHandler &&
      (event->NewState == SDK::EAimDownSightsHandlerState::ZoomingIn ||
       event->NewState == SDK::EAimDownSightsHandlerState::Zoomed);
  if (active &&
      (active->player.Get() != player || !activeModules || !trackedHandler ||
       active->handler.Get() != trackedHandler || switchingHandler)) {
    Restore();
  }

  const bool localEvent =
      event && selected && event->AimDownSightsHandler == selected;
  if (event) {
    Logger::Debug(
        std::format("ADS transition {} -> {}. Local pawn: {}, event handler: "
                    "{}, selected handler: {}, accepted: {}.",
                    static_cast<unsigned>(event->OldState),
                    static_cast<unsigned>(event->NewState),
                    static_cast<const void *>(player),
                    static_cast<const void *>(event->AimDownSightsHandler),
                    static_cast<const void *>(selected), localEvent));
  }
  const auto now = Clock::now();
  const auto *timing = localEvent && settings.smoothADS
                           ? &RecordTiming(selected, *event, now)
                           : nullptr;
  const bool trackedEvent =
      localEvent && active && active->handler.Get() == selected;
  if (trackedEvent &&
      (event->NewState == State::Inactive ||
       (event->NewState == State::ZoomingOut && !settings.smoothADS))) {
    Restore(settings.smoothADS);
    return;
  }
  if (!active && (!localEvent || (event->NewState != State::ZoomingIn &&
                                  event->NewState != State::Zoomed)))
    return;

  const float current = MouseTurnScale(*player);
  if (!active) {
    const float duration =
        timing ? RampDuration(settings.zoomInSeconds, timing->zoomInSeconds)
               : 0.0f;
    const bool ramping = event->NewState == State::ZoomingIn && duration > 0.0f;
    active.emplace(ActiveScale{ObjectIdentity(player), ObjectIdentity(selected),
                               ObjectIdentity(modules), current, current, now,
                               now, current, duration, ramping});
    if (ramping)
      Logger::Debug(std::format(
          "MouseTurnScale zoom-in ramp started at {:.6f} ({:.0f} ms)", current,
          duration * 1000.0f));
  } else if (trackedEvent && timing &&
             ((event->NewState == State::ZoomingOut && !active->zoomingOut) ||
              (event->NewState == State::ZoomingIn && active->zoomingOut))) {
    active->zoomingOut = event->NewState == State::ZoomingOut;
    active->ramping = true;
    active->started = now;
    active->rampStartScale = current;
    active->rampStartFovWeight = active->fovWeight;
    active->rampSeconds =
        active->zoomingOut
            ? RampDuration(settings.zoomOutSeconds, timing->zoomOutSeconds)
            : RampDuration(settings.zoomInSeconds, timing->zoomInSeconds);
    active->intermediateUpdates = 0;
    Logger::Debug(
        std::format("MouseTurnScale {} ramp started at {:.6f} ({:.0f} ms)",
                    active->zoomingOut ? "zoom-out" : "zoom-in", current,
                    active->rampSeconds * 1000.0f));
  }

  active->lastUpdate = now;
  if (current != active->applied) {
    active->original = current;
    active->rampStartScale = current;
  }

  const float duration = active->rampSeconds;
  float progress = 1.0f;
  const bool fullyZoomed = localEvent && active->handler.Get() == selected &&
                           event->NewState == State::Zoomed &&
                           !active->zoomingOut;
  if (settings.smoothADS && active->ramping && duration > 0.0f &&
      !fullyZoomed) {
    const auto elapsed =
        std::chrono::duration<float>(now - active->started).count();
    progress = std::clamp(elapsed / duration, 0.0f, 1.0f);
  }

  const float target = active->zoomingOut
                           ? active->original
                           : active->original * settings.multiplier;
  if (!std::isfinite(target)) {
    Restore();
    return;
  }

  const float eased = progress * progress * (3.0f - 2.0f * progress);
  active->fovWeight = std::lerp(active->rampStartFovWeight,
                                active->zoomingOut ? 0.0f : 1.0f, eased);
  AdsCamera::Update(*player, settings.adsFov, active->fovWeight,
                    settings.smoothADS);
  const float scaled = std::lerp(active->rampStartScale, target, eased);
  if (scaled != current)
    MouseTurnScale(*player) = scaled;
  active->applied = scaled;
  if (progress < 1.0f && scaled != current)
    ++active->intermediateUpdates;

  if (progress >= 1.0f) {
    if (active->zoomingOut) {
      Logger::Debug(std::format(
          "MouseTurnScale restored to {:.6f} ({} intermediate updates)", scaled,
          active->intermediateUpdates));
      active.reset();
    } else if (active->ramping || scaled != current) {
      active->ramping = false;
      Logger::Debug(std::format(
          "MouseTurnScale reached ADS target {:.6f} ({} intermediate updates)",
          scaled, active->intermediateUpdates));
    }
  }
}

bool RampUpdateDue(const Config &settings) {
  if (!active)
    return false;
  const auto elapsed = Clock::now() - active->lastUpdate;
  if (active->ramping)
    return elapsed >= std::chrono::milliseconds(8);
  return settings.adsFov > 0.0f && elapsed >= std::chrono::milliseconds(8);
}

void OnActorEndPlay(const SDK::UObject *actor) {
  if (active && actor == active->player.address)
    Restore();
}
} // namespace ADSFix
