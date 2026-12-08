#pragma once

#include <cstddef>
#include <optional>
#include <span>

namespace AimScale {

struct EngineOffsets {
  std::size_t processEvent;
  std::size_t appendName;
  std::size_t objectArray;
};

std::optional<EngineOffsets> LocateEngineOffsets(
    std::span<const unsigned char> code, std::size_t codeRva,
    std::size_t imageSize);

} // namespace AimScale
