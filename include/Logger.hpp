
#pragma once

#include <Windows.h>

#include <filesystem>
#include <mutex>
#include <string_view>

namespace AimScale {
enum class LogLevel { Debug, Info, Warning, Error };

class Logger final {
public:
  Logger() = delete;

  static bool Initialize(HMODULE module);

  static void Log(std::string_view message, LogLevel level = LogLevel::Info);

  static void SetDebug(bool enabled);
  static void Debug(std::string_view message);
  static void Info(std::string_view message);
  static void Warning(std::string_view message);
  static void Error(std::string_view message);

private:
  static std::filesystem::path logPath_;
  static std::mutex mutex_;

  static const char *GetLevelName(LogLevel level);
};
} // namespace AimScale
