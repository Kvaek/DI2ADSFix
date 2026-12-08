
#include "Logger.hpp"

#include <atomic>
#include <format>
#include <fstream>
#include <string>

namespace AimScale {
namespace {
std::atomic_bool debugEnabled{false};
}
std::filesystem::path Logger::logPath_;
std::mutex Logger::mutex_;

bool Logger::Initialize(HMODULE module) {
  std::lock_guard lock(mutex_);

  wchar_t modulePath[32768]{};

  const DWORD length = GetModuleFileNameW(
      module, modulePath, static_cast<DWORD>(_countof(modulePath)));

  if (length == 0 || length >= _countof(modulePath))
    return false;

  logPath_ = std::filesystem::path(modulePath);
  logPath_.replace_extension(".log");

  // Start a fresh log for each game session.
  std::ofstream file(logPath_, std::ios::trunc);

  return file.is_open();
}

void Logger::Log(std::string_view message, LogLevel level) {
  std::lock_guard lock(mutex_);

  if (level == LogLevel::Debug && !debugEnabled.load(std::memory_order_relaxed))
    return;

  SYSTEMTIME time{};
  GetLocalTime(&time);

  const std::string entry = std::format(
      "[{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}] "
      "[DI2AimScale] [{}] {}\n",
      time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
      time.wSecond, time.wMilliseconds, GetLevelName(level), message);

  // Debugger / DebugView output.
  OutputDebugStringA(entry.c_str());

  // Persistent file output.
  if (!logPath_.empty()) {
    std::ofstream file(logPath_, std::ios::app);

    if (file.is_open())
      file << entry;
  }
}

void Logger::SetDebug(bool enabled) {
  debugEnabled.store(enabled, std::memory_order_relaxed);
}

void Logger::Debug(std::string_view message) { Log(message, LogLevel::Debug); }

void Logger::Info(std::string_view message) { Log(message, LogLevel::Info); }

void Logger::Warning(std::string_view message) {
  Log(message, LogLevel::Warning);
}

void Logger::Error(std::string_view message) { Log(message, LogLevel::Error); }

const char *Logger::GetLevelName(LogLevel level) {
  switch (level) {
  case LogLevel::Debug:
    return "DEBUG";
  case LogLevel::Info:
    return "INFO";
  case LogLevel::Warning:
    return "WARN";
  case LogLevel::Error:
    return "ERROR";
  default:
    return "UNKNOWN";
  }
}
} // namespace AimScale
