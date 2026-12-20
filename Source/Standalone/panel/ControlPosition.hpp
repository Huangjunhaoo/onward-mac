#pragma once
#include <algorithm>
#include <cstdint>

namespace onward::controlPosition {
// Shared by the local packet producer and the position scale. The bench
// evidence is for the control response, not a readback of a hardware link.
inline constexpr std::uint8_t frameMarker = 0xc4;

// A seven-bit position selects an even code. Use the nearest lower
// representable position if that code is reserved for framing. Apply
// only to knob positions, before any curve or multi-byte period packing.
// Direct time values, sync divisions, flags and signal samples are raw.
constexpr std::uint8_t encode(int position) noexcept {
    auto code = 2 * std::clamp(position, 0, 127);
    return static_cast<std::uint8_t>(code - (code == frameMarker));
}
}
