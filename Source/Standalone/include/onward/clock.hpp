#pragma once
#include "onward/capture.hpp"
#include <cstdint>
namespace onward {
template<class View> class GlitchTickClock {
public:
    explicit GlitchTickClock(View& state) noexcept : state_(state) {}
    void applyScale(std::uint32_t flag) {
        state_.put(0x2400079d,flag,1);state_.put(0x2400082c,flag);
        const float scale=flag==1?1.0f:0.5f;
        state_.put(0x2400012c,asBits(scale));state_.put(0x24000130,asBits(1.0f/scale));
    }
    // body must execute the actual G tick and advance its phase/clock state.
    // A fixture may deliberately supply only the archived entry/schedule/phase
    // slices, but that does not constitute full G render or audio processing.
    template<class Body> std::uint32_t frame(Body&& body) {
        std::uint32_t count=0;
        while (asFloat(state_.get(0x24029f70))<1.0f) {body();++count;}
        state_.put(0x24029f70,asBits(asFloat(state_.get(0x24029f70))-1.0f));
        return count;
    }
private:
    View& state_;
};
} // namespace onward
