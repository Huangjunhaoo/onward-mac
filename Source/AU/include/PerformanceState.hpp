#pragma once
#include "onward/generated_state.hpp"
#include <cmath>
#include <cfenv>
#include <bit>
namespace onward {
// Optional finite-domain reduction for a software instrument only.
// The strict GeneratedState renderer continues to reject an unknown load.
// Never synthesize a memory value, extend an array or advance a cursor here.
struct PerformanceState : GeneratedState {
    struct Reductions {
        uint64_t count=0,firstFrame=0,lastFrame=0;
        uint32_t firstAddress=0,lastAddress=0;
    } reductions;
    uint64_t frame=0;
    bool tryObservedFreezeRead(uint32_t addr,uint32_t& v) noexcept {return tryRead(addr,v);}
    void onFrameEnd(unsigned,const std::array<uint32_t,2>&) noexcept {++frame;}
    bool omitSilentTerm(uint32_t addr,float weight,float accumulator,float& out) noexcept {
        if (contains(addr,4) || weight!=0.f || !std::isfinite(accumulator)
          || (accumulator==0.f && std::signbit(accumulator)) || std::fegetround()!=FE_TONEAREST) return false;
#if defined(__aarch64__)
        uint64_t control;
        __asm__ volatile("mrs %0, fpcr":"=r"(control));
        if(control & ((1ull<<24)|1ull))return false;
#endif
        if(!reductions.count) {reductions.firstFrame=frame;reductions.firstAddress=addr;}
        ++reductions.count;
        reductions.lastFrame=frame;reductions.lastAddress=addr;
        out=accumulator;
        return true;
    }
};
}
