#include "Config.hpp"
#include "Hooks.hpp"
#include "Logger.hpp"

#include <format>

namespace {
DWORD WINAPI Initialize(void *argument) {
  const auto module = static_cast<HMODULE>(argument);
  try {
    AimScale::Logger::Initialize(module);
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(module, path, _countof(path));
    if (!length || length >= _countof(path)) {
      AimScale::Logger::Error("Could not determine the ASI path.");
      return 1;
    }
    auto ini = std::filesystem::path(path).replace_extension(".ini");
    const auto config = AimScale::Config::Load(ini);
    AimScale::Logger::SetDebug(config.debug);
    AimScale::Logger::Debug("Debug logging enabled for this ASI.");
    if (!config.enabled) {
      AimScale::Logger::Info("DI2AimScale is disabled in the INI.");
      return 0;
    }

    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN |
                                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(module), &pinned)) {
      AimScale::Logger::Error("Could not pin the ASI.");
      return 1;
    }
    AimScale::Logger::Info(
        std::format("ADS multiplier: {}", config.multiplier));
    if (config.adsFov > 0.0f)
      AimScale::Logger::Info(
          std::format("ADS FOV target: {:.2f} degrees.", config.adsFov));
    return AimScale::InstallHooks(config) ? 0 : 1;
  } catch (const std::exception &error) {
    OutputDebugStringA(error.what());
    return 1;
  }
}
} // namespace

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    if (const auto worker =
            CreateThread(nullptr, 0, Initialize, module, 0, nullptr))
      CloseHandle(worker);
    else
      return FALSE;
  }
  return TRUE;
}
