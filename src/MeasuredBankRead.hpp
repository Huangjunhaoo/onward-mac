#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Captured-bank geometry measured at500ms/FAST. State selection is separate.
struct MeasuredBankRead {
    // At a 1500 ms repeat interval the pedal's captured audio still occupies
    // about 1048 ms, including its edges. Longer intervals retain the rest.
    static constexpr float maximumCaptureMs=1048.f;
    double rate=48000, start=0, end=1, frameSeconds=.5;
    double ratio=1, deviation=0, tau=.03, windowFactor=1;
    double rise=.0134,fall=.0135,outerFall=.016;
    double windowSpan=1,activeSpan=1;
    std::array<double,40> edges{};
    int edgeCount=0;
    void configure(double fs,double bankStart,double bankEnd) {
        rate=fs;start=bankStart;end=bankEnd;
    }
    double distance(double age)const {
        return std::abs(ratio)*age-deviation*tau*(-std::expm1(-age/tau));
    }
    void state(double wantedRatio,double initialSpeedDeviation=0,double timeConstant=.03,double factor=1) {
        ratio=wantedRatio;tau=std::max(.001,timeConstant);
        windowFactor=std::clamp(factor,.0625,1.);
        deviation=std::clamp(initialSpeedDeviation,-8.,std::abs(ratio)-.01);
        const double bankSpan=end-start;
        windowSpan=bankSpan*windowFactor;
        if(windowFactor<1)windowSpan=std::max(1./rate,windowSpan-.00008);
        activeSpan=std::min(frameSeconds,windowSpan/windowFactor);
        const double active=activeSpan,span=windowSpan;
        edges[0]=0;edgeCount=1;
        for(int wrap=1;wrap<38;++wrap) {
            const double target=wrap*span;
            if(distance(active)<=target+1.e-9)break;
            double lo=0,hi=active;
            for(int i=0;i<48;++i){double mid=(lo+hi)*.5;if(distance(mid)<target)lo=mid;else hi=mid;}
            edges[edgeCount++]=(lo+hi)*.5;
        }
        edges[edgeCount++]=active;
    }
    static double curve(double t) {t=std::clamp(t,0.,1.);return t*t*(3-2*t);}
    template<class Samples>
    static float interpolate(const Samples& input,double point) {
        const int index=std::clamp(int(point),0,int(input.size())-2);
        const float u=float(std::clamp(point-index,0.,1.));
        return input[index]+u*(input[index+1]-input[index]);
    }
    template<class Samples>
    static float sampleHost(const Samples& input,double point) {
        const int i=int(point);
        if(i<1 || i+2>=int(input.size()))return interpolate(input,point);
        const float u=float(point-i);
        const float a=input[i-1],b=input[i],c=input[i+1],d=input[i+2];
        return b+.5f*u*((c-a)+u*(2*a-5*b+4*c-d+u*(3*(b-c)+d-a)));
    }
    template<class Samples>
    float readSource(const Samples& input,double seconds,bool pedalGrid) const {
        if(!pedalGrid || rate<=31250)return interpolate(input,seconds*rate);
        // Slow playback exposes the spacing of the stored samples in the
        // treble. Reconstruct the read at the pedal's measured sample rate.
        const double position=seconds*31250;
        const int i=int(position);
        const double step=rate/31250;
        const float a=sampleHost(input,i*step),b=sampleHost(input,(i+1)*step);
        return a+float(position-i)*(b-a);
    }
    template<class Samples>
    float sample(const Samples& input,double age,double* sourcePosition=nullptr,double* envelope=nullptr,bool pedalGrid=false)const {
        if(age<0 || age>=activeSpan) {
            if(sourcePosition)*sourcePosition=-1;if(envelope)*envelope=0;return 0;
        }
        double previous=0,next=edges[edgeCount-1];
        for(int i=1;i<edgeCount;++i)if(age<edges[i]){previous=edges[i-1];next=edges[i];break;}
        // Interior TIMING wraps share the contour measured on the tagged
        // and sustained pedal tones. The outer edges belong to the beat.
        const double up=previous==0?.010:(windowFactor<1?.00762:rise);
        const double down=next==activeSpan?outerFall:(windowFactor<1?.01294:fall);
        const double halfGap=windowFactor<1?std::min(.00056,.02*windowSpan):0.;
        const double gain=curve((age-previous-(previous>0?halfGap:0.))/up)
                         *curve((next-age-(next<activeSpan?halfGap:0.))/down);
        const double traveled=std::fmod(std::max(0.,distance(age)),windowSpan);
        const double source=ratio>0?start+traveled:start+windowSpan-traveled;
        if(sourcePosition)*sourcePosition=source;if(envelope)*envelope=gain;
        return float(gain)*readSource(input,source,pedalGrid);
    }
};
