#pragma once
#include <algorithm>
#include <array>
#include <cmath>

// A new string in a ringing chord can add energy in one register without
// producing a second peak in the broadband envelope.
struct ArpeggioAttack {
    struct Band {
        float b=0,a1=0,a2=0,z1=0,z2=0,energy=0,fast=0,body=0;
        void sample(float input) {
            const float bx=b*input, out=bx+z1;
            z1=z2-a1*out;
            z2=-bx-a2*out;
            energy+=std::abs(out);
        }
    };
    std::array<Band,7> bands{};
    float attackBlend=0,bodyBlend=0,elapsed=2;
    float previousInterval=0, rhythmTimeLeft=0;
    int group=0,lastBand=-1;
    bool inAttack=false;
    void prepare(float fs,float dt) {
        constexpr float hz[]={90,135,202,303,455,682,1023};
        for(size_t i=0;i<bands.size();++i) {
            const float w=6.2831853f*std::min(.4f,hz[i]/fs),alpha=std::sin(w)/6.f;
            auto& band=bands[i];
            band.b=alpha/(1+alpha);band.a1=-2*std::cos(w)/(1+alpha);band.a2=(1-alpha)/(1+alpha);
        }
        attackBlend=-std::expm1(-dt/.008f);bodyBlend=-std::expm1(-dt/.095f);
    }
    void reset() {
        for(auto& b:bands)b.z1=b.z2=b.energy=b.fast=b.body=0;
        group=0;lastBand=-1;elapsed=2;inAttack=false;
        previousInterval=rhythmTimeLeft=0;
    }
    void sample(float x){for(auto& b:bands)b.sample(x);}
    bool update(float floor,int interval,float dt) {
        int risingBand=-1;float largest=0;
        for(size_t k=0;k<bands.size();++k) {
            auto& b=bands[k];
            b.fast+=attackBlend*(b.energy/interval-b.fast);b.energy=0;
            b.body+=bodyBlend*(b.fast-b.body);
            const float growth=b.fast-1.6f*b.body;
            if(growth>floor*.055f && growth>largest){largest=growth;risingBand=int(k);}
        }
        elapsed=std::min(2.f,elapsed+dt);
        rhythmTimeLeft=std::max(0.f,rhythmTimeLeft-dt);
        const bool rising=risingBand>=0;
        bool repeated=false;
        if(rising && !inAttack && elapsed>.075f) {
            if(elapsed>.66f) {
                group=0;previousInterval=rhythmTimeLeft=0;
            } else {
                if(previousInterval>0 && std::abs(elapsed-previousInterval)<.2f*previousInterval)
                    rhythmTimeLeft=2.5f*elapsed; // Allow one undetected pick in the same register.
                previousInterval=elapsed;
            }
            const bool changed=risingBand!=lastBand;
            if(changed)group=std::min(4,group+1);
            repeated=group>=3 && changed;
            lastBand=risingBand;elapsed=0;
        }
        inAttack=rising;
        return repeated;
    }
};
