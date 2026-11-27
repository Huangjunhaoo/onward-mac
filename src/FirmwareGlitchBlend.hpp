#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// Experimental adapter of the firmware's coefficient matrix and event order.
// Panel values use /127 as a working map; the controller's UART map is unknown.
// The surrounding capture, host clock, voices and post processing remain 0.2.26.
struct FirmwareGlitchBlend {
    struct Coefficients {
        float timing, gate, rate, speed, direction;
        std::array<float,9> nine;
    };
    static Coefficients coefficients(float error,float blend,int type,float route=1) {
        const float e=std::clamp(error/127.f,0.f,1.f), b=std::clamp(blend/127.f,0.f,1.f);
        const float t=(type==0?1.f:b)*route, c=(type==1?1.f:b)*route, p=(type==2?1.f:b)*route;
        const float gate=.9f*(2*e-e*e)*c, rate=std::clamp(1.5f*e-.5f,0.f,1.f)*c;
        const float speed=(e*e*e+e)*.5f*p, direction=(2*e-e*e)*p;
        return {e*t,gate,rate,speed,direction,{e*t,e*t,gate,rate,gate,rate,speed,direction,e*e*p}};
    }
    struct Event {
        float factor=1, conditionRatio=1, q=1, target=1, glide=.9999f;
        bool gateHit=false,rateHit=false,speedHit=false;
        int direction=1;
    };
    static float draw(uint32_t& state) {
        state*=16807u;
        return float(double(state&0x7fffffffu)/2147483648.);
    }
    static Event select(uint32_t& state,const Coefficients& c,float error,bool level=true,int baseDirection=1,bool fast=true,float octaveMix=0) {
        Event r;
        const float u=draw(state);
        if(u<c.timing && level) {
            constexpr float factors[]{.5f,.25f,.125f,.0625f,.03125f};
            r.factor=factors[std::clamp(int(2*(1+c.timing)*draw(state)),0,4)];
        }
        r.gateHit=draw(state)<c.gate;
        if(r.gateHit) {
            // The numerator uses main E, not the blended Condition coefficient.
            const float e=std::clamp(error/127.f,0.f,1.f);
            const float numerator=1+3*e*e*draw(state);
            r.conditionRatio=numerator/(1+5*draw(state));
        }
        r.rateHit=draw(state)<c.rate;
        if(r.rateHit) {
            const float uRate=draw(state);
            r.q=1-(.5f+.5f*c.rate)*(1-(1-uRate)*(1-uRate));
        }
        r.direction=baseDirection;
        if(draw(state)<c.direction)r.direction=draw(state)>.5f ? 1 : 0;
        r.speedHit=draw(state)<c.speed;
        if(r.speedHit) {
            int i=int(draw(state)>=.5f);
            if(draw(state)*std::clamp(error/127.f,0.f,1.f)>.25f)i+=2;
            constexpr float speeds[]{.5f,2.f,.25f,4.f};
            r.target=speeds[i];
            if(octaveMix>.9f && draw(state)>.5f)r.target=1;
            const float glideDraw=draw(state);
            if(octaveMix>.9f && draw(state)>.5f)r.target=1;
            r.glide=(1+int(fast))*(.0005f+.001f*c.speed*glideDraw+.1f*(1-c.speed)*glideDraw*glideDraw*glideDraw);
        }
        return r;
    }
    uint32_t seed=1,maskSeed=0x90c7e531u;
    Event events[2];
    float magnitude[2]{1,1},age=0,period=.5f;
    bool active=false;
    uint64_t count=0;
    void update(bool enabled,bool boundary,bool spread,float error,float blend,int type,float seconds,float dt,bool level,int baseDirection,bool fast,float octaveMix) {
        if(!enabled){active=false;return;}
        if(boundary || !active) {
            const auto c=coefficients(error,blend,type);
            events[0]=select(seed,c,error,level,baseDirection,fast,octaveMix);
            events[1]=spread ? select(seed,c,error,level,baseDirection,fast,octaveMix) : events[0];
#ifdef ONWARD_BLEND_SINGLE_FAMILY_CONTROL
            // Diagnostic only: consume exactly the same event draws as the
            // parallel build, then retain one family. Capture/PRNG histories
            // stay matched. This is NOT the released 0.2.26 renderer.
            const float rank=draw(maskSeed);
            const float alternate=blend/(3.f*127.f);
            const int family=rank<alternate ? (type+1)%3 : rank<2*alternate ? (type+2)%3 : type;
            for(auto& event:events) {
                if(family!=0)event.factor=1;
                if(family!=1){event.gateHit=event.rateHit=false;event.conditionRatio=event.q=1;}
                if(family!=2){event.direction=baseDirection;event.target=1;event.speedHit=false;event.glide=.9999f;}
            }
#endif
            period=std::max(.001f,seconds);age=0;++count;
        } else age+=dt;
        active=true;
        for(int ch=0;ch<2;++ch) {
            // Preserve the event's glide in seconds across host rates/control ticks.
            const float alpha=-std::expm1(31250.f*dt*std::log1p(-std::min(.9999f,events[ch].glide)));
            magnitude[ch]+=alpha*(events[ch].target-magnitude[ch]);
        }
    }
    float ratio(int ch)const {return (events[ch].direction ? 1.f:-1.f)*magnitude[ch];}
    float gateGain(int ch)const {
        const auto& e=events[ch];
        if(!e.gateHit)return 1;
        // Existing voice adapter: reopen after the selected fraction. Full
        // firmware counter/readhead arbitration is deliberately not claimed here.
        const float t=std::clamp((age-period*e.factor*e.conditionRatio)/.0032f,0.f,1.f);
        return t*t*(3-2*t);
    }
    float sampleRate(int ch)const {return 31250.f*(.1f+.9f*events[ch].q);}
};
