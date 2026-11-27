#pragma once

namespace onward::performance {
enum Setting { latch, sidechain, duck, depth, trails, size, error, sustain, texture,
               octave, bounce, sweep, speed, ramp, settingCount };
inline constexpr ParamSpec settings[] = {
    {"latch","LATCH",0,1,1,1,"OFF|ON"}, {"sidechain","SIDECHAIN",0,1,1,0,"OFF|ON"},
    {"duck","DUCK",0,1,1,0,"OFF|ON"}, {"duckDepth","DUCK DEPTH",0,127,1,64,""},
    {"trails","TRAILS",0,1,1,0,"OFF|ON"}, {"rampSize","SIZE",0,1,1,0,"OFF|ON"},
    {"rampError","ERROR",0,1,1,0,"OFF|ON"}, {"rampSustain","SUSTAIN",0,1,1,0,"OFF|ON"},
    {"rampTexture","TEXTURE",0,1,1,0,"OFF|ON"}, {"rampOctave","OCTAVE",0,1,1,0,"OFF|ON"},
    {"bounce","BOUNCE",0,1,1,0,"OFF|ON"}, {"sweep","SWEEP TOP",0,1,1,0,"BOTTOM|TOP"},
    {"rampSpeed","RAMP SPEED",0,127,1,64,""},
    {"rampEnabled","RAMP ENABLE",0,1,1,1,"OFF|ON"}
};
static_assert(std::size(settings)==settingCount);
inline constexpr int controllers[]={73,74,75,26,58,61,62,63,64,65,66,67,20,52};
static_assert(std::size(controllers)==settingCount);
using Options=std::array<float,settingCount>;
using Knobs=std::array<float,std::size(spec)>;
inline bool hasTargets(const Options& p) {
    return p[size] || p[error] || p[sustain] || p[texture] || p[octave];
}

struct Modulation {
    double elapsed=0,lastSampled=0;
    bool running=false;
    void apply(Knobs& p,const Options& controls,double seconds) {
        const bool targets=hasTargets(controls);
        const bool enabled=targets && controls[ramp] && (p[2] || p[3]);
        if(!enabled || !running)elapsed=lastSampled=0;
        running=enabled;
        if(!enabled)return;
        // One-way time is a host control law. Absolute controller timings have
        // not been recovered from the audio MCU.
        const double travel=8.*std::exp2(-6.*controls[speed]/127.);
        if(seconds>0)lastSampled=elapsed;
        const double t=std::fmod(lastSampled,2.);
        const float progress=controls[bounce] ? float(1.-std::abs(1.-t)) : float(std::min(lastSampled,1.));
        elapsed=controls[bounce] ? std::fmod(elapsed+seconds/travel,2.) : std::min(1.,elapsed+seconds/travel);
        constexpr int indices[]={4,16,9,13,12};
        for(int j=0;j<5;++j) {
            if(!controls[size+j])continue;
            const int i=j==0 && p[22]>.5f ? 5 : indices[j];
            const float knob=i==4 ? float(freeSize::positionForMs(p[i])) :
                             (p[i]-spec[i].lo)/(spec[i].hi-spec[i].lo);
            const float end=controls[sweep] ? 1.f : 0.f;
            // Each target travels from the selected endpoint to its knob setting.
            const float v=end+(knob-end)*progress;
            p[i]=i==4 ? float(freeSize::atPosition(v)) : float(std::round(spec[i].lo+v*(spec[i].hi-spec[i].lo)));
        }
    }
};

struct Release {
    float gain=0.f;
    float tick(bool engaged,bool keep,float step) {
        gain=engaged ? 1.f : keep ? std::max(0.f,gain-step) : 0.f;
        return gain;
    }
};

// Input duck gain is applied after the wet sum in the audio block.
struct Ducking {
    float inputLevel=0,amount=0,gain=1;
    float levelStep=0,depthStep=0;
    void prepare(double hostRate) {
        const float ratio=float(31250./hostRate);
        levelStep=float(-std::expm1(ratio*std::log1p(-.0002)));
        depthStep=float(-std::expm1(ratio*std::log1p(-.003)));
    }
    void advance(float input,float targetDepth,bool duckOn) {
        amount+=depthStep*(targetDepth-amount);
        inputLevel+=levelStep*(std::abs(input)-inputLevel);
        const float floor=.5f*(2.f-amount)*(1.f-amount);
        gain=duckOn ? std::max(floor,1.f-100.f*amount*inputLevel) : 1.f;
    }
};
}
