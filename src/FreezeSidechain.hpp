#pragma once

// Evaluated in Freeze's internal clock domain. 0x08004960..0x080049a4
// carries the right reset through the same 512-frame history as the Glitch bus.
struct FreezeSidechain {
    struct Envelope {
        float phase=1.f, step=1.f;
        bool falling=false;
        float tick(bool reset,double period,float floor) {
            if(reset) falling=true;
            if(falling) {
                phase=float(double(phase)-.001);
                if(phase<0.f) {
                    phase=0.f;
                    falling=false;
                    // 0x0800508e / 0x080050ba: D - current reset flag + 1.
                    step=1.f/std::max(1.f,float(std::round(period))-float(reset)+1.f);
                }
            } else {
                phase=std::min(1.f,phase+step);
            }
            const float q=1.f-phase;
            const float curve=std::fma(-q,q*q,1.f);
            return std::fma(curve,1.f-floor,floor);
        }
    };
    std::array<Envelope,2> envelope{};
    std::array<bool,512> rightResets{};
    std::array<bool,2> pending{};
    unsigned write=0;

    void queue(bool left,bool right) {
        pending[0]|=left;
        pending[1]|=right;
    }
    Stereo tick(bool spread,const std::array<double,2>& period,float depth) {
        rightResets[write]=pending[1];
        const bool right=rightResets[(write-(spread ? 500u : 0u))&511u];
        write=(write+1)&511u;
        const float floor=.5f*(2.f-depth)*(1.f-depth);
        const Stereo gain{envelope[0].tick(pending[0],period[0],floor),
                          envelope[1].tick(right,period[1],floor)};
        pending={};
        return gain;
    }
};
