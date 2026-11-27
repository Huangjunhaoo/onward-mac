#pragma once
#include "FloorProfile.hpp"
#include <array>
#include <cmath>
#include <cstdint>

// Wet-path lines and broadband residue measured with the DI silent.
class DigitalFloor {
    static constexpr int tableSize=512;
    using Table=std::array<float,tableSize>;
    Table tables[2][3]{};
    double phase[3]{},step[3]{};
    struct Band {
        float b=0,a1=0,a2=0,x1=0,x2=0,y1=0,y2=0;
        float process(float x){
            const float y=b*(x-x2)-a1*y1-a2*y2;
            x2=x1;x1=x;y2=y1;y1=y;return y;
        }
    };
    Band filters[4]{};
    uint32_t seed=0x463BB31Du;
    float noiseScale=1;
public:
    void prepare(float fs){
        constexpr double pi=3.14159265358979323846;
        constexpr int counts[]={14,3,1};
        constexpr double fundamental[]={1000.,4482.,7992.};
        constexpr double center[]={750.,1700.,4200.,9400.};
        int first=0;
        for(int g=0;g<3;++g){
            step[g]=fundamental[g]/fs;
            for(int voice=0;voice<2;++voice){
                for(int i=0;i<tableSize;++i){
                    double value=0;
                    for(int j=0;j<counts[g];++j){
                        const auto& p=onwardFloor::partials[voice][first+j];
                        if((j+1)*fundamental[g]<.47*fs)
                            value+=p.peak*std::cos(2*pi*(j+1)*i/tableSize+p.phase);
                    }
                    tables[voice][g][i]=float(value);
                }
            }
            first+=counts[g];
        }
        noiseScale=std::sqrt(fs/48000.f);
        for(int i=0;i<4;++i){
            if(center[i]>.36*fs)continue;
            const double w=2*pi*center[i]/fs;
            const double beta=std::tan(w/(2*.8)),gain=1./(1.+beta);
            filters[i].b=float(1.-gain);
            filters[i].a1=float(-2.*gain*std::cos(w));
            filters[i].a2=float(2.*gain-1.);
        }
    }
    float process(float glitch,float freeze){
        if(glitch+freeze<1.e-8f)return 0.f;
        float voices[2]{};
        for(int g=0;g<3;++g){
            const double pos=phase[g]*tableSize;
            const int i=int(pos),next=(i+1)%tableSize;
            for(int v=0;v<2;++v){
                const auto& t=tables[v][g];
                voices[v]+=t[i]+float(pos-i)*(t[next]-t[i]);
            }
            phase[g]+=step[g];phase[g]-=std::floor(phase[g]);
        }
        for(int i=0;i<4;++i){
            seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
            const float white=(float(seed>>8)/16777216.f-.5f)*3.4641016f;
            const float y=filters[i].process(white)*noiseScale;
            for(int v=0;v<2;++v)voices[v]+=onwardFloor::noiseGains[v][i]*y;
        }
        return voices[0]*glitch+voices[1]*freeze;
    }
};
