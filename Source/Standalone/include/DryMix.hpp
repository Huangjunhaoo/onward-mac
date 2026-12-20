#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace study {
// The dry VCA is separate from the wet DSP. R535 supplies the static targets.
// R572 identified an approximately exponential transition in log attenuation,
// with the time constant set by the attenuation at the start of the move.
class DryMix {
    struct Move { uint64_t at; float value; };
    // 9.25 ms is <10 increments at the internal 32/31250 mapper cadence.
    std::array<Move,16> moves{};
    unsigned head=0, count=0, route=0;
    uint64_t serial=0;
    bool calibrated=false, following=false;
    float commanded=0, target=0;
    double currentLog=0, targetLog=0, rateStep=0;
    static constexpr double silence=0.00017496857425984747; // measured R535 dry endpoint
    static double levelLog(float v) noexcept {
        return std::log(silence+(1.-silence)*std::clamp(double(v),0.,1.));
    }
    void start(float gain,float to,unsigned hz) noexcept {
        target=to;
        currentLog=levelLog(gain);
        targetLog=levelLog(to);
        const double tauMs=2.6041-0.0447*currentLog;
        rateStep=-std::expm1(-1000./(hz*tauMs));
        following=true;
    }
public:
    struct Point {
        float level=0;
        unsigned active=0;
        uint64_t revision=0;
        bool timing=false;
    };
    void reset(Point p) noexcept {
        count=head=0;
        route=p.active;serial=p.revision;calibrated=p.timing;
        commanded=target=p.level;following=false;
    }
    bool step(Point p,uint64_t now,unsigned hz,float smooth,float& gain) noexcept {
        if(route!=p.active || !p.active)reset(p);
        else {
            if(!p.timing && calibrated && count){
                head=count=0;
                start(gain,p.level,hz);
            }
            if(p.level!=commanded){
                if(p.timing && p.revision!=serial){
                    if(count>=moves.size())return false;
                    const uint64_t delay=(uint64_t(hz)*925+50000)/100000;
                    moves[(head+count)%moves.size()]={now+delay,p.level};
                    ++count;
                } else {
                    head=count=0;
                    start(gain,p.level,hz);
                }
                commanded=p.level;
            }
            calibrated=p.timing;serial=p.revision;
            while(count && moves[head].at<=now){
                start(gain,moves[head].value,hz);
                head=(head+1)%moves.size();--count;
            }
        }
        if(following){
            currentLog+=rateStep*(targetLog-currentLog);
            if(std::abs(targetLog-currentLog)<1.e-7){
                gain=target;following=false;
            } else {
                const float g=float((std::exp(currentLog)-silence)/(1.-silence));
                gain=std::clamp(g,std::min(gain,target),std::max(gain,target));
            }
        } else gain+=smooth*(target-gain);
        return true;
    }
};
}
