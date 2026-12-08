#include "Offsets.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace ADSFix {
namespace {

// Start 16 bytes into both functions so another ASI's entry detour does not
// hide them. Negative entries mask RIP-relative displacements.
constexpr int processEventPattern[] = {
    0x00, 0x00, 0x00, 0x48, 0x8d, 0x6c, 0x24, 0x30, 0x48, 0x89,
    0x9d, 0x18, 0x01, 0x00, 0x00, 0x48, 0x8b, 0x05, -1,   -1,
    -1,   -1,   0x48, 0x33, 0xc5, 0x48, 0x89, 0x85, 0xb0, 0x00,
    0x00, 0x00, 0x8b, 0x41, 0x0c, 0x45, 0x33, 0xf6, 0x3b, 0x05};
constexpr int appendNamePattern[] = {
    0x01, 0x48, 0x8b, 0xda, 0x8b, 0xf8, 0x44, 0x0f, 0xb7, 0xc0, 0xc1, 0xef,
    0x10, 0x48, 0x8b, 0xf1, 0x80, 0x3d, -1,   -1,   -1,   -1,   0x00, 0x89,
    0x7c, 0x24, 0x30, 0x44, 0x89, 0x44, 0x24, 0x34, 0x74, 0x09, 0x4c, 0x8d,
    0x05, -1,   -1,   -1,   -1,   0xeb, 0x16, 0x48, 0x8d, 0x0d, -1,   -1,
    -1,   -1,   0xe8, 0xc9, 0xc5, 0xff, 0xff, 0x4c, 0x8b, 0xc0};
constexpr int objectArrayPattern[] = {
    0xc8, 0x0f, 0xb7, 0xc0, 0x2b, 0xc2, 0xc1, 0xf9, 0x10, 0x48, 0x63, 0xd1,
    0x48, 0x8b, 0x0d, -1,   -1,   -1,   -1,   0x4c, 0x8b, 0x04, 0xd1, 0x48,
    0x98, 0x48, 0x8d, 0x0c, 0x40, 0x49, 0x8d, 0x14, 0xc8, 0xeb, 0x02, 0x33};

std::optional<std::size_t> FindUnique(std::span<const unsigned char> code,
                                      std::span<const int> pattern) {
  const auto match = [&](auto first) {
    return std::search(first, code.end(), pattern.begin(), pattern.end(),
                       [](unsigned char byte, int expected) {
                         return expected < 0 || byte == expected;
                       });
  };
  const auto first = match(code.begin());
  if (first == code.end() || match(first + 1) != code.end())
    return std::nullopt;
  return static_cast<std::size_t>(first - code.begin());
}

} // namespace

std::optional<EngineOffsets>
LocateEngineOffsets(std::span<const unsigned char> code, std::size_t codeRva,
                    std::size_t imageSize) {
  constexpr std::size_t entryPrefix = 16;
  constexpr std::size_t objectDisplacement = 15;
  const auto processEvent = FindUnique(code, processEventPattern);
  const auto appendName = FindUnique(code, appendNamePattern);
  const auto objectInstruction = FindUnique(code, objectArrayPattern);
  if (!processEvent || !appendName || !objectInstruction ||
      *processEvent < entryPrefix || *appendName < entryPrefix)
    return std::nullopt;

  std::int32_t displacement{};
  std::memcpy(&displacement,
              code.data() + *objectInstruction + objectDisplacement,
              sizeof(displacement));
  const auto nextInstruction = static_cast<std::int64_t>(
      codeRva + *objectInstruction + objectDisplacement + sizeof(displacement));
  const auto objectArray = nextInstruction + displacement;
  if (objectArray < 0 || static_cast<std::uint64_t>(objectArray) >= imageSize)
    return std::nullopt;

  return EngineOffsets{codeRva + *processEvent - entryPrefix,
                       codeRva + *appendName - entryPrefix,
                       static_cast<std::size_t>(objectArray)};
}

} // namespace ADSFix
