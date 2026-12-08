#pragma once

#include <filesystem>

namespace ADSFix {
struct Config {
  bool enabled = true;
  static constexpr float defaultMultiplier = 1.0f;
  float multiplier = defaultMultiplier;
  float adsFov = 0.0f;
  float zoomInSeconds = 0.18f;
  float zoomOutSeconds = 0.18f;
  bool debug = false;
  bool smoothADS = true;
  std::filesystem::path path;

  void SetMenuMultiplier(float value);

  static Config Load(const std::filesystem::path &path,
                     bool createIfMissing = true);
};
} // namespace ADSFix
