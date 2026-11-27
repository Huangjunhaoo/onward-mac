#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Keep a separate slice clock for the half/quarter-length Timing reads.
// Changing a read length must not feed unrecorded/zero delay memory back into
// the capture. Shorter slices keep their pitch; longer ones use actual input.
struct ErrorLoop {
    struct Bank { std::vector<float> data;int recorded=0,target=0; };
    std::array<Bank,2> banks;
    int newest=-1,playing=-1;
    double phase=0,span=1;
    void prepare(int capacity) {for(auto& b:banks)b.data.resize(capacity);}
    void captured(int index,float base) {
        auto& b=banks[index];b.recorded=0;
        b.target=std::min(int(b.data.size()),int(std::ceil(base)));
        newest=index;
    }
    void record(float x) {
        for(auto& b:banks)if(b.recorded<b.target)b.data[b.recorded++]=x;
    }
    // TIMING may subdivide a beat. Neither its seam nor the number of
    // captured frames establishes the start of the next beat.
    float readScheduled(int bank,double offset,double period,double factor) {
        playing=bank;
        span=std::max(1.,period*factor);
        phase=std::fmod(offset,span);
        if(bank<0 || offset>=period)return 0;
        const auto& b=banks[bank];
        const int i=int(phase);
        if(i<0 || i>=b.recorded)return 0;
        return b.data[i]+float(phase-i)*(b.data[std::min(i+1,b.recorded-1)]-b.data[i]);
    }
    float tick(double base,double factor) {
        if(playing<0){
            if(newest<0 || banks[newest].recorded<base)return 0;
            playing=newest;phase=0;span=base;
        }
        const auto& active=banks[playing];
        const double requested=std::max(1.,base*factor);
        const double available=active.recorded>=requested?requested:std::min(base,double(std::max(1,active.recorded-1)));
        if(std::abs(span-available)>.5){span=available;phase=std::fmod(phase,std::max(1.,span));}
        if(phase>=span){
            phase-=span;
            if(newest>=0 && banks[newest].recorded>=base)playing=newest;
            const auto& b=banks[playing];
            span=std::min(double(b.recorded-1),std::max(1.,base*factor));
            if(span<base*.99 && factor>=1)span=base;
            phase=std::fmod(phase,std::max(1.,span));
        }
        const auto& b=banks[playing];
        const int index=std::min(std::max(0,b.recorded-2),int(phase));
        const float u=float(phase-std::floor(phase));
        const float sample=b.data[index]+u*(b.data[index+1]-b.data[index]);
        phase+=1;
        return sample;
    }
    float edgeSeconds(float rate) const {
        return float(std::max(0.,std::min(phase,span-phase)))/rate;
    }
};
