#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "FirColor.hpp"

// Keep the crusher clock independent of the host rate. A host-clocked hold
// produced extra pitched images that are absent in the physical recordings.
class TextureReducer {
    static constexpr int taps=32, phases=1024, capacity=128;
    double hostRate=48000, clock=0, extensionClock=0;
    onwardColor::Fir antiAlias;
    int64_t hostFrame=0, nextInternal=0;
    float previous=0, held=0;
    std::array<float,capacity> history{},cleanHistory{};
    std::vector<float> kernels;
public:
    float alignedClean=0;
    void prepare(float fs) {
        hostRate=fs;antiAlias.prepareAA(fs);clock=extensionClock=0;hostFrame=nextInternal=0;previous=held=alignedClean=0;history={};cleanHistory={};
        kernels.resize(phases*taps);
        const double cutoff=std::min(.475,.45*hostRate/31250.);
        constexpr double pi=3.14159265358979323846;
        for(int p=0;p<phases;++p) {
            double total=0;
            for(int j=0;j<taps;++j) {
                const double x=j-15-double(p)/phases;
                const double window=std::abs(x)>=16?0:.42+.5*std::cos(pi*x/16)+.08*std::cos(2*pi*x/16);
                const double v=std::abs(x)<1e-10?2*cutoff:std::sin(2*pi*cutoff*x)/(pi*x);
                kernels[p*taps+j]=float(v*window);total+=v*window;
            }
            for(int j=0;j<taps;++j)kernels[p*taps+j]/=float(total);
        }
    }
    float tick(float input,float sampleRate,bool enabled,float nominalRate=-1) {
        input=antiAlias.tick(input);
        const double position=double(hostFrame)*31250./hostRate;
        const int64_t last=int64_t(std::floor(position));
        while(nextInternal<=last) {
            const float f=float(std::clamp(double(nextInternal)*hostRate/31250.-double(hostFrame-1),0.,1.));
            const float x=previous+f*(input-previous);
            const double nominal=nominalRate<0 ? sampleRate : nominalRate;
            clock+=std::clamp(nominal,100.,31250.)/31250.;
            const bool update=clock>=1;
            if(update)clock-=std::floor(clock);
            if(nominalRate<0) {
                extensionClock=clock;
                if(update)held=x;
            } else {
                extensionClock+=std::clamp(double(sampleRate),100.,31250.)/31250.;
                if(extensionClock>=1){extensionClock-=std::floor(extensionClock);held=x;}
            }
            history[size_t(nextInternal)%capacity]=held;cleanHistory[size_t(nextInternal)%capacity]=x;++nextInternal;
        }
        previous=input;++hostFrame;
        if(!enabled)return 0;
        const double point=position-16;
        const int64_t whole=int64_t(std::floor(point));
        const int phase=std::clamp(int((point-whole)*phases),0,phases-1);
        const float* kernel=kernels.data()+phase*taps;
        float out=0;alignedClean=0;
        for(int j=0;j<taps;++j){const int64_t index=whole+j-15;if(index>=0){out+=kernel[j]*history[size_t(index)%capacity];alignedClean+=kernel[j]*cleanHistory[size_t(index)%capacity];}}
        return out;
    }
};
