#pragma once
#include <cstdint>

namespace onward::bench {
// R575E fit to the archived period measurements. Host-clock equivalents,
// not an oscillator readback. The two SRCs and the event clock share a ratio.
inline constexpr double tickHz=31251.76;
struct Timebase {
    uint32_t internal,host;
    static constexpr uint64_t up(uint64_t t,uint32_t mul,uint32_t div) noexcept {
        return (t/div)*mul+(t%div*mul+div-1)/div;
    }
    constexpr uint64_t toDSP(uint64_t t) const noexcept {return up(t,internal,host);}
    constexpr uint64_t toHost(uint64_t t) const noexcept {return up(t,host,internal);}
};
constexpr Timebase clockFor(uint32_t hz) noexcept {
    // Nearest bounded fractions, denominator <= 4608. Errors <0.002 Hz.
    return hz==44100 ? Timebase{1187,1675} :
           hz==48000 ? Timebase{2868,4405} :
           hz==96000 ? Timebase{1434,4405} : Timebase{31250,hz};
}
// Purely causal and free running. Both MIDI engines share the same origin.
// Preserve the calibrated mean, never use the phase of a recorded take.
constexpr int64_t nextGrab(int64_t frame,int hz) noexcept {
    constexpr int64_t scale=4000, period=134; // 33.5 ms
    auto stride=period*hz;
    auto phase=(frame%stride)*scale%stride;
    auto wait=phase?stride-phase:0;
    auto rest=(112-period/2)*hz; // 28 ms less half a poll
    return frame+(wait+rest+scale/2)/scale;
}
}
