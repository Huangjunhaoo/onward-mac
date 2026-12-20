#pragma once
// Outer F phase uses an unmasked signed fixed14 index. Negative fractional
// phase reads preceding local words exactly as the original ADD/VLDR.
// Inner grain-window lookup remains separately masked/checked by its caller.
#include "onward/capture.hpp"
#include <cassert>
namespace onward {
constexpr std::uint32_t outerWindowAddress(std::int32_t index) noexcept {
    return 0x2402a028u+static_cast<std::uint32_t>(index)*4u;
}
template<class View> float outerWindow(View& state,std::int32_t index) {
    assert(index>-16384 && index<16384);
    return asFloat(state.get(outerWindowAddress(index)));
}
} // namespace onward
