#pragma once
// SDIV/MLS arithmetic under explicitly selected software DIV_0_TRP=0 policy.
// This does not establish the original pedal CCR. Never evaluate C++ division
// by zero or INT_MIN/-1. Positive-denominator cases retain native remainder.
#include <cstdint>
#include <limits>
namespace onward {
constexpr std::int32_t remainderNoDivideTrap(std::int32_t numerator,std::int32_t denominator) noexcept {
    if(denominator==0) return numerator; // SDIV quotient0; MLS preserves numerator.
    if(numerator==std::numeric_limits<std::int32_t>::min() && denominator==-1) return 0;
    return numerator%denominator;
}
// The Freeze inner-window path executes signed VCVT then extracts
// the low 14 bits. C++ casts outside the representable range are undefined.
constexpr std::int32_t signedTruncation(float x) noexcept {
    if (x != x) return 0;
    if (x >= 0x1p31f) return std::numeric_limits<std::int32_t>::max();
    if (x <= -0x1p31f) return std::numeric_limits<std::int32_t>::min();
    return static_cast<std::int32_t>(x);
}
} // namespace onward
