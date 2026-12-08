#pragma once

#include <chrono>
#include <filesystem>
#include <optional>

namespace AimScale {
struct Config;

class ConfigReload {
public:
  void Start(const Config &settings);
  bool Poll(Config &settings);

private:
  std::chrono::steady_clock::time_point nextIniCheck{};
  std::optional<std::filesystem::file_time_type> lastIniWrite;
  std::optional<std::filesystem::file_time_type> pendingIniWrite;
};
} // namespace AimScale
