#include "Config.hpp"
#include "Logger.hpp"

#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <optional>
#include <system_error>

namespace AimScale {
namespace {
bool ReadBool(const std::filesystem::path &path, const wchar_t *section,
              const wchar_t *key, bool fallback) {
  wchar_t value[32]{};
  GetPrivateProfileStringW(section, key, fallback ? L"true" : L"false", value,
                           _countof(value), path.c_str());
  if (_wcsicmp(value, L"true") == 0 || wcscmp(value, L"1") == 0)
    return true;
  if (_wcsicmp(value, L"false") == 0 || wcscmp(value, L"0") == 0)
    return false;
  Logger::Warning("Invalid INI boolean. Using its default.");
  return fallback;
}
std::optional<float> ReadFloat(const std::filesystem::path &path,
                               const wchar_t *key, const wchar_t *fallback) {
  wchar_t value[64]{};
  const auto length = GetPrivateProfileStringW(L"Mouse", key, fallback, value,
                                               _countof(value), path.c_str());
  if (length == _countof(value) - 1)
    return std::nullopt;

  char ascii[64]{};
  for (DWORD i = 0; i < length; ++i)
    ascii[i] = value[i] <= 127 ? static_cast<char>(value[i]) : '?';

  float number{};
  const auto [end, status] = std::from_chars(ascii, ascii + length, number);
  if (status != std::errc{} || end != ascii + length || !std::isfinite(number))
    return std::nullopt;
  return number;
}
} // namespace

Config Config::Load(const std::filesystem::path &path, bool createIfMissing) {
  Config config;
  config.path = path;
  std::error_code error;
  if (createIfMissing && !std::filesystem::exists(path, error) && !error) {
    std::ofstream file(path);
    file << "[General]\nEnabled=true\n\n[Mouse]\nADSZoomInMs=180\nADSZoomOutMs="
            "180\nSmoothADS=true\nADSFOV=0\n"
            "\n[Logging]\nDebug=false\n";
    if (!file)
      Logger::Warning("Could not write the default INI.");
  } else if (error) {
    Logger::Warning("Could not query the INI path.");
  }

  config.enabled = ReadBool(path, L"General", L"Enabled", config.enabled);
  config.debug = ReadBool(path, L"Logging", L"Debug", config.debug);
  if (const auto milliseconds = ReadFloat(path, L"ADSZoomInMs", L"180");
      milliseconds && *milliseconds >= 0.0f) {
    config.zoomInSeconds = *milliseconds / 1000.0f;
  } else {
    Logger::Warning(
        "ADSZoomInMs must be a nonnegative finite number. Using 180.");
  }
  if (const auto milliseconds = ReadFloat(path, L"ADSZoomOutMs", L"180");
      milliseconds && *milliseconds >= 0.0f) {
    config.zoomOutSeconds = *milliseconds / 1000.0f;
  } else {
    Logger::Warning(
        "ADSZoomOutMs must be a nonnegative finite number. Using 180.");
  }
  config.smoothADS = ReadBool(path, L"Mouse", L"SmoothADS", true);
  if (const auto fov = ReadFloat(path, L"ADSFOV", L"0");
      fov && (*fov == 0.0f || (*fov >= 5.0f && *fov <= 170.0f))) {
    config.adsFov = *fov;
  } else {
    Logger::Warning("ADSFOV must be 0 (off) or between 5 and 170 degrees.");
  }
  const auto cached = ReadFloat(path, L"MenuADSMultiplier", L"");
  if (cached && *cached > 0.0f)
    config.multiplier = *cached;
  return config;
}

void Config::SetMenuMultiplier(float value) {
  multiplier = value;
  const auto text = std::format(L"{:.6f}", value);
  if (!WritePrivateProfileStringW(L"Mouse", L"MenuADSMultiplier", text.c_str(),
                                  path.c_str()))
    Logger::Warning("Could not save the menu ADS multiplier to the mod INI.");
}
} // namespace AimScale
