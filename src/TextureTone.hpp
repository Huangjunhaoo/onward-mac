#pragma once
#include <algorithm>
#include <cmath>
namespace onwardTone {
// All 65 left-half CC values were measured. Their images follow integer
// divisions of an effective 31.25 kHz grid; do not tie them to the host clock.
inline float sampleRate(float textureReduction,float conditionDepth,float conditionRate) {
    static constexpr int divisor[]={10,10,10,10,10,10,10,9,9,9,8,8,8,7,7,7,6,6,6,6,5,5,5,5,4,4,4,4,4,4,3,3,3,3,3,3,3,3,3,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,1,1,1,1,1,1,1};
    const int cc=std::clamp(int(std::lround(64.f*(1.f-textureReduction))),0,64);
    const float rate=31250.f/divisor[cc];
    return conditionDepth>0 ? std::min(rate,conditionRate) : rate;
}

// The physical right half adds soft compression with make-up gain. Noon is
// exactly transparent; the former pre-gain/trim combination attenuated it.
inline float drive(float x,float amount,float fullBend=18.75f,float upperTrim=0.f) {
    if(amount<1.e-6f)return x;
    amount=std::clamp(amount,0.f,1.f);
    const float bend=fullBend*std::pow(amount,1.10f);
    // On the Freeze return, the upper half of the drive travel rises a
    // little more slowly before reaching the same maximum make-up gain.
    const float upper=std::clamp((amount-32.f/63.f)*(63.f/31.f),0.f,1.f);
    const float trim=upperTrim*16.f*upper*upper*(1.f-upper)*(1.f-upper);
    const float gain=std::pow(10.f,(4.2f*amount+2.22f*amount*amount-trim)/20.f);
    return gain*std::tanh(bend*x)/bend;
}
}
