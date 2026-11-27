#pragma once
#include "FreeSizeScale.hpp"
#include <algorithm>

// Distinguish the valley between two picked notes from a shallow dip in a
// connected phrase. Level is the existing Glitch input-envelope follower.
struct PickWindow {
    enum class Articulation { none, picked, connected };
    float elapsed=0, peak=0, minimum=0, quietTime=0;
    bool running=false, pending=false, connected=false, falling=false, released=false;
    unsigned shallowDips=0;
    int band=0;
    float size=0;

    Articulation observe(float level,float floor,bool attack,float dt) {
        elapsed=std::min(120.f,elapsed+dt);
        peak=std::max(level,peak*(1.f-2.f*dt));
        if (running && level<.64f*peak) {
            minimum=falling ? std::min(minimum,level) : level;
            falling=true;
            if (level<.46f*peak) {
                quietTime=std::min(.02f,quietTime+dt);
                released|=quietTime>=.013f;
            }
        }
        if (!falling || level<=1.65f*minimum || level<=floor || (!attack && level<=.58f*peak))
            return Articulation::none;
        const auto event=released ? Articulation::picked :
            (minimum<.56f*peak ? Articulation::connected : Articulation::none);
        falling=released=false;
        quietTime=0;
        return event;
    }

    // A bank becomes writable after a whole number of slices plus a measured
    // handoff offset (milliseconds). SLOW shares the first USER band.
    static float duration(float sizeMs,int band) {
        static constexpr float offset[][5]={
            {5.6f,7.6f,9.7f,6.2f,7.4f},
            {13.6f,10.2f,9.95f,12.35f,6.56f},
            {-3.27f,5.03f,15.52f,-1.98f,14.53f}
        };
        static constexpr float size[]={float(onward::freeSize::atCC(80)),float(onward::freeSize::atCC(96)),float(onward::freeSize::atCC(127))};
        const int row=sizeMs<=size[1] ? 0 : 1;
        const float t=std::clamp((sizeMs-size[row])/(size[row+1]-size[row]),0.f,1.f);
        const float handoff=offset[row][band]+t*(offset[row+1][band]-offset[row][band]);
        return .001f*((8-band)*sizeMs+handoff);
    }
};
