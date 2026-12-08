#include "Config.hpp"
#include "Hooks.hpp"
#include "Logger.hpp"

#include <format>

namespace {
DWORD WINAPI Initialize(void *argument) {
  const auto module = static_cast<HMODULE>(argument);
  try {
    ADSFix::Logger::Initialize(module);
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(module, path, _countof(path));
    if (!length || length >= _countof(path)) {
      ADSFix::Logger::Error("Could not determine the ASI path.");
      return 1;
    }
    auto ini = std::filesystem::path(path).replace_extension(".ini");
    const auto config = ADSFix::Config::Load(ini);
    ADSFix::Logger::SetDebug(config.debug);
    ADSFix::Logger::Debug("Debug logging enabled for this ASI.");
    if (!config.enabled) {
      ADSFix::Logger::Info("DI2ADSFix is disabled in the INI.");
      return 0;
    }

    // Keep the detour and its trampoline reachable until process exit.
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN |
                                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(module), &pinned)) {
      ADSFix::Logger::Error("Could not pin the ASI.");
      return 1;
    }
    ADSFix::Logger::Info(std::format("ADS multiplier: {}", config.multiplier));
    if (config.adsFov > 0.0f)
      ADSFix::Logger::Info(
          std::format("ADS FOV target: {:.2f} degrees.", config.adsFov));
    return ADSFix::InstallHooks(config) ? 0 : 1;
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
