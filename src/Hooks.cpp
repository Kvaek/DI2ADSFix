#include "Hooks.hpp"
#include "ADSSensitivity.hpp"
#include "ConfigReload.hpp"
#include "Logger.hpp"
#include "Menu.hpp"
#include "Offsets.hpp"
#include "Unreal.hpp"

#include <MinHook.h>

#include <atomic>
#include <cstring>
#include <format>

namespace ADSFix {
namespace {
using ProcessEvent = void (*)(SDK::UObject *, SDK::UFunction *, void *);
ProcessEvent original = nullptr;
void *processEventEntry = nullptr;
Config settings;
std::atomic<DWORD> gameThread{0};
std::atomic_flag receivedProcessEvent;
SDK::UFunction *drawHUD = nullptr;
SDK::UFunction *updateCamera = nullptr;
SDK::UFunction *endPlay = nullptr;
SDK::UFunction *stateChanged = nullptr;
SDK::UFunction *selectedHandler = nullptr;
bool ready = false;
thread_local bool updating = false;
ConfigReload configReload;
bool pendingAimRefresh = false;

bool Dispatch(SDK::UObject *object, SDK::UFunction *function, void *params) {
  if (!object || !function || updating)
    return false;
  const DWORD currentThread = GetCurrentThreadId();
  const DWORD knownThread = gameThread.load(std::memory_order_relaxed);
  if (knownThread && knownThread != currentThread)
    return false;

  if (!knownThread || !ready) {
    if (!object->VTable ||
        static_cast<void **>(object->VTable)[SDK::Offsets::ProcessEventIdx] !=
            processEventEntry)
      return false;
    auto *objects = SDK::UObject::GObjects.GetTypedPtr();
    if (!objects->Objects || object->Index < 0 ||
        object->Index >= objects->Num() ||
        objects->GetByIndex(object->Index) != object)
      return false;
    const auto name = function->Name.ToString();
    const char *ownerName = nullptr;
    if (name == "ReceiveDrawHUD")
      ownerName = "HUD";
    else if (name == "BlueprintEnterScreen" || name == "OnFsCommand")
      ownerName = "MenuScreen";
    else if (name == "OnSliderGFxMenuObjectChanged")
      ownerName = "DIPresentationProxySlider";
    else if (name == "OnAimDownSightsHandlerStateChanged")
      ownerName = "AimDownSightsStateChangeAction";
    const auto *owner = function->Outer;
    if (!ownerName || !owner || owner->Name.ToString() != ownerName)
      return false;
    if (!knownThread) {
      DWORD expected = 0;
      if (!gameThread.compare_exchange_strong(expected, currentThread))
        return false;
    }
    drawHUD = Resolve("HUD", "ReceiveDrawHUD");
    updateCamera = Resolve("PlayerCameraManager", "BlueprintUpdateCamera");
    endPlay = Resolve("Actor", "ReceiveEndPlay");
    stateChanged = Resolve("AimDownSightsStateChangeAction",
                           "OnAimDownSightsHandlerStateChanged");
    selectedHandler = Resolve("RangedWeaponModulesComponent",
                              "GetSelectedAimDownSightsHandler");
    Menu::ResolveFunctions();
    ready = stateChanged && selectedHandler && drawHUD && endPlay &&
            ResolveMouseTurnScale();
    if (!ready) {
      if (!knownThread)
        Logger::Debug("Reached the game thread. Waiting for ADS reflection.");
      return false;
    }
    Logger::Info("Resolved ADS and lifecycle functions on the game thread.");
  }

  updating = true;
  const bool smoothADS = settings.smoothADS;
  pendingAimRefresh |= configReload.Poll(settings);
  if (settings.smoothADS != smoothADS)
    Menu::InvalidateDescription();
  if (Menu::HandleEvent(object, function, params, settings))
    return true;
  if (function == endPlay) {
    OnActorEndPlay(object);
  } else if (function == stateChanged && params) {
    Logger::Debug("Received AimDownSightsStateChangeAction callback.");
    UpdateADS(static_cast<const ADSParameters *>(params), selectedHandler,
              settings);
    pendingAimRefresh = false;
  } else if (function == drawHUD || function == updateCamera ||
             pendingAimRefresh || RampUpdateDue(settings)) {
    UpdateADS(nullptr, selectedHandler, settings);
    pendingAimRefresh = false;
  }
  return false;
}

void Detour(SDK::UObject *object, SDK::UFunction *function, void *params) {
  struct ResetUpdating {
    ~ResetUpdating() { updating = false; }
  };
  bool refreshMenu = false;
  if (!updating) {
    try {
      const ResetUpdating reset;
      if (!receivedProcessEvent.test(std::memory_order_relaxed) &&
          !receivedProcessEvent.test_and_set(std::memory_order_relaxed))
        Logger::Debug("Received first ProcessEvent call.");
      refreshMenu = Dispatch(object, function, params);
    } catch (const std::exception &error) {
      OutputDebugStringA(error.what());
    }
  }
  original(object, function, params);
  if (refreshMenu) {
    const ResetUpdating reset;
    updating = true;
    try {
      Menu::AfterEvent(object, function, params);
    } catch (const std::exception &error) {
      OutputDebugStringA(error.what());
    }
  }
}

bool HookResult(MH_STATUS status, const char *operation) {
  if (status == MH_OK)
    return true;
  Logger::Error(
      std::format("{} failed: {}", operation, MH_StatusToString(status)));
  return false;
}
} // namespace

bool InstallHooks(Config config) {
  settings = config;
  configReload.Start(settings);
  auto *image = reinterpret_cast<unsigned char *>(GetModuleHandleW(nullptr));
  if (!image)
    return false;
  const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(image);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < sizeof(*dos) ||
      dos->e_lfanew > 0x1000 - sizeof(IMAGE_NT_HEADERS64)) {
    Logger::Error("Could not read the game's executable headers.");
    return false;
  }
  const auto *pe =
      reinterpret_cast<const IMAGE_NT_HEADERS64 *>(image + dos->e_lfanew);
  if (pe->Signature != IMAGE_NT_SIGNATURE ||
      pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
    Logger::Error("Could not read the game's x64 executable headers.");
    return false;
  }

  const auto imageSize = pe->OptionalHeader.SizeOfImage;
  const auto *section = IMAGE_FIRST_SECTION(pe);
  std::optional<EngineOffsets> offsets;
  for (WORD i = 0; i < pe->FileHeader.NumberOfSections; ++i) {
    const auto &code = section[i];
    if (std::memcmp(code.Name, ".text", 6) != 0 ||
        !(code.Characteristics & IMAGE_SCN_MEM_EXECUTE) ||
        code.VirtualAddress >= imageSize ||
        code.Misc.VirtualSize > imageSize - code.VirtualAddress)
      continue;
    offsets = LocateEngineOffsets(
        {image + code.VirtualAddress, code.Misc.VirtualSize},
        code.VirtualAddress, imageSize);
    break;
  }
  if (!offsets) {
    Logger::Error("This game build did not match unique engine signatures. "
                  "DI2ADSFix is disabled.");
    return false;
  }

  auto *target = image + offsets->processEvent;
  auto *objectArray = image + offsets->objectArray;
  MEMORY_BASIC_INFORMATION memory{};
  if (!VirtualQuery(objectArray, &memory, sizeof(memory)) ||
      memory.AllocationBase != image || memory.State != MEM_COMMIT ||
      !(memory.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) ||
      (memory.Protect & PAGE_GUARD) ||
      sizeof(SDK::TUObjectArray) > imageSize - offsets->objectArray) {
    Logger::Error(
        "The signature did not resolve to a writable game object table.");
    return false;
  }

  processEventEntry = target;
  SDK::FName::InitManually(image + offsets->appendName);
  SDK::UObject::GObjects.InitManually(objectArray);
  Logger::Info(std::format("Resolved engine RVAs: ProcessEvent 0x{:X}, names "
                           "0x{:X}, objects 0x{:X}.",
                           offsets->processEvent, offsets->appendName,
                           offsets->objectArray));
  constexpr DWORD startupHookGraceMs = 2000;
  Sleep(startupHookGraceMs);
  const auto init = MH_Initialize();
  if (init != MH_ERROR_ALREADY_INITIALIZED &&
      !HookResult(init, "MH_Initialize"))
    return false;
  if (!HookResult(MH_CreateHook(target, reinterpret_cast<void *>(&Detour),
                                reinterpret_cast<void **>(&original)),
                  "MH_CreateHook"))
    return false;
  if (!HookResult(MH_EnableHook(target), "MH_EnableHook")) {
    MH_RemoveHook(target);
    return false;
  }

  Logger::Info("ProcessEvent hook installed. Waiting for gameplay.");
  return true;
}
} // namespace ADSFix
