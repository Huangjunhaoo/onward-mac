#pragma once
// Independent capture writer reconstruction. Explicit processed-float inputs,
// cached prior sample, per-ear counters and caller-supplied maintenance order.
// Preconditions for this finite reference scope: activity0/1, valid pool
// indices/lengths and finite Glitch result within signed32 conversion range.
#include "onward/capture.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>

namespace onward {
template<class View> class WriterCore {
public:
    explicit WriterCore(View& state) noexcept : state_(state) {}
    bool freeze(const std::array<float,2>& inputs) {
        const float window=asFloat(state_.get(0x24028a10));
        const float gain=asFloat(state_.get(0x2402092c));
        return freezePair(inputs,window,gain,[]{},[]{});
    }
    // The two ears share one length snapshot. The first prefetch overlaps
    // right-ear setup and the second follows both smoothed-length writes.
    template<class AfterCounter,class BeforePrefetch>
    bool freezePair(const std::array<float,2>& inputs,float window,float gain,
                    AfterCounter afterCounter,BeforePrefetch beforePrefetch) {
        const auto threshold=state_.get(0x24029ec8)-402u;
        const auto activeL=state_.get(0x240209c4);
        const auto nL=state_.get(0x240208dc);
        state_.put(0x240208dc,nL+1u);
        const float mixL=asFloat(state_.get(0x2402097c));
        afterCounter();
        const float cachedL=asFloat(state_.get(0x2402091c));
        const auto offsetL=state_.get(0x2402095c);
        std::uint32_t left,right;
        if(!writeFreeze(0,inputs[0],nL,offsetL,window,gain,activeL,mixL,cachedL,threshold,left))return false;

        const float cachedR=asFloat(state_.get(0x24020920));
        const float mixR=asFloat(state_.get(0x24020980));
        std::uint32_t sampleL;
        if(!readPool(state_,left,sampleL))return false;
        const float gainR=asFloat(state_.get(0x24020930));
        state_.put(0x2402091c,sampleL);
        const float windowR=asFloat(state_.get(0x24028a14));
        const auto activeR=state_.get(0x240209c8);
        const auto offsetR=state_.get(0x24020960);
        const auto nR=state_.get(0x240208e0);
        if(!writeFreeze(1,inputs[1],nR,offsetR,windowR,gainR,activeR,mixR,cachedR,threshold,right))return false;
        beforePrefetch();
        std::uint32_t sampleR;
        if(!readPool(state_,right,sampleR))return false;
        state_.put(0x24020920,sampleR);
        return true;
    }
    bool glitch(const std::array<float,2>& inputs) {
        return glitchEar(0,inputs[0]) && glitchEar(1,inputs[1]);
    }
    // Full G interleaves each ear's writer with that ear's read/cycle work.
    bool glitchEar(unsigned ear,float input) {
        assert(ear<2);
        const auto o=4u*ear;
        // 1c70..1cb0 sample the two gain factors before the cursor.
        const float window=asFloat(state_.get(0x24028a08+o));
        const float gain=asFloat(state_.get(0x24020924+o));
        const auto n=state_.get(0x240208e4+o),next=n+1u;
        const auto activity=state_.get(0x240209bc+o);
        const float cached=asFloat(state_.get(0x24020914+o));
        const auto offset=state_.get(0x2402093c+o);
        assert(activity<=1);
        const float weightedGain=window*gain;
        const float weight=weightedGain*static_cast<float>(activity);
        const float difference=input-cached;
        const float output=std::fma(difference,weight,cached);
        assert(std::isfinite(output) && static_cast<double>(output)>=-2147483648.0 && static_cast<double>(output)<2147483648.0);
        const auto encoded=static_cast<std::uint32_t>(static_cast<std::int32_t>(output))>>16u;
        const auto base=0x30000000u+(ear*65534u+offset)*2u;
        state_.put(0x240208e4+o,next);
        if(!writePool(state_,base+n*2u,encoded,2))return false;
        // Glitch prefetches BEFORE its possible counter reset. Cache remains
        // a prior observation across a bank switch or background modification.
        std::uint32_t q;
        if(!readPool(state_,base+next*2u,q,2))return false;
        const auto threshold=state_.get(0x24029f44+o)-404u;
        const auto sample=q<32768u ? static_cast<std::int32_t>(q) : static_cast<std::int32_t>(q)-65536;
        state_.put(0x24020914+o,asBits(static_cast<float>(sample)*65536.0f));
        // 0x08001cfa CMP then BLT is signed. In particular a cold cached
        // length0 gives threshold-404, not the unsigned value4294966892.
        const bool falling=std::bit_cast<std::int32_t>(next)>=std::bit_cast<std::int32_t>(threshold);
        const float nextWindow=static_cast<float>(static_cast<double>(window)+(falling ? -0.0025 : 0.0025));
        state_.put(0x24028a08+o,asBits(nextWindow));
        if (falling && nextWindow<0.0f) {
            state_.put(0x24029f44+o,state_.get(0x24029f40));
            state_.put(0x240209bc+o,0);
            state_.put(0x240208e4+o,0);
        }
        const float clampedWindow=nextWindow<=0.0f ? 0.0f : nextWindow>=1.0f ? 1.0f : nextWindow;
        if(nextWindow<=0.0f || nextWindow>=1.0f) state_.put(0x24028a08+o,asBits(clampedWindow));
        return true;
    }
private:
    // Return the address computed from the latched bank and post-wrap cursor.
    bool writeFreeze(unsigned ear,float input,std::uint32_t n,std::uint32_t offset,
                              float window,float gain,std::uint32_t activity,float mix,
                              float cached,std::uint32_t threshold,std::uint32_t& address) {
        assert(ear<2 && activity<=1);
        const auto o=ear*4u;
        auto next=n+1u;
        const float weightedGain=window*gain;
        const float weight=weightedGain*static_cast<float>(activity);
        const float difference=std::fma(input,mix,-cached);
        const float output=std::fma(difference,weight,cached);
        const auto base=0x240008acu+(ear*16385u+offset)*4u;
        if(!writePool(state_,base+n*4u,asBits(output)))return false;
        if(ear==1) state_.put(0x240208dc+o,next);
        if(mix<1.0f) state_.put(0x2402097c+o,asBits(mix+asFloat(state_.get(0x24029ecc))));
        const bool falling=std::bit_cast<std::int32_t>(next)>=std::bit_cast<std::int32_t>(threshold);
        const float nextWindow=static_cast<float>(static_cast<double>(window)+(falling ? -0.0025 : 0.0025));
        state_.put(0x24028a10+o,asBits(nextWindow));
        if(falling && nextWindow<0.0f) {
            const auto limit=state_.get(0x240000b4+o);
            const auto passes=state_.get(0x24020974+o)+1u;
            state_.put(0x24020974+o,passes);
            if(passes==limit || state_.get(0x240007a6,1)==0) {
                state_.put(0x2402097c+o,asBits(1.0f));
                state_.put(0x240209c4+o,0);
            }
            state_.put(0x240208dc+o,0);
            next=0;
        }
        if(nextWindow<=0.0f || nextWindow>=1.0f)
            state_.put(0x24028a10+o,asBits(nextWindow<=0.0f?0.0f:1.0f));
        address=base+next*4u;return true;
    }
    View& state_;
};
} // namespace onward
