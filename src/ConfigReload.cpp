#include "ConfigReload.hpp"
#include "Config.hpp"
#include "Logger.hpp"

#include <format>

namespace AimScale {
void ConfigReload::Start(const Config &settings) {
  std::error_code iniError;
  const auto iniWrite =
      std::filesystem::last_write_time(settings.path, iniError);
  if (!iniError)
    lastIniWrite = iniWrite;
}

bool ConfigReload::Poll(Config &settings) {
  const auto now = std::chrono::steady_clock::now();
  if (now < nextIniCheck)
    return false;
  nextIniCheck = now + std::chrono::milliseconds(400);

  std::error_code error;
  const auto writeTime = std::filesystem::last_write_time(settings.path, error);
  if (error || lastIniWrite == writeTime) {
    pendingIniWrite.reset();
    return false;
  }

  if (pendingIniWrite != writeTime) {
    pendingIniWrite = writeTime;
    return false;
  }

  auto updated = Config::Load(settings.path, false);
  const auto afterRead = std::filesystem::last_write_time(settings.path, error);
  if (error || afterRead != writeTime)
    return false;

  lastIniWrite = writeTime;
  pendingIniWrite.reset();
  const bool smoothChanged = settings.smoothADS != updated.smoothADS;
  const bool aimChanged = smoothChanged || settings.adsFov != updated.adsFov;
  const bool changed = aimChanged || settings.debug != updated.debug ||
                       settings.zoomInSeconds != updated.zoomInSeconds ||
                       settings.zoomOutSeconds != updated.zoomOutSeconds;
  settings.adsFov = updated.adsFov;
  settings.smoothADS = updated.smoothADS;
  settings.zoomInSeconds = updated.zoomInSeconds;
  settings.zoomOutSeconds = updated.zoomOutSeconds;
  settings.debug = updated.debug;
  Logger::SetDebug(settings.debug);
  if (changed) {
    Logger::Info(std::format("Reloaded INI. ADSFOV={:.2f}, SmoothADS={}, zoom "
                             "in/out={:.0f}/{:.0f} ms.",
                             settings.adsFov, settings.smoothADS,
                             settings.zoomInSeconds * 1000.0f,
                             settings.zoomOutSeconds * 1000.0f));
  }
  return aimChanged;
}
} // namespace AimScale
