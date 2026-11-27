#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

// The AU host provides the song position of the first frame of a render call.
// Feed this position to the existing Glitch clock when there is no MIDI clock.
class HostTimeline {
    bool rolling=false, wasHost=false, jumped=false, canLoop=false;
    double start=0, step=0, expected=0, lastHost=0, offset=0, loopStart=0, loopEnd=0;
    uint64_t hostRevision=0;

    double quarterAt(int frame) const {
        const double q=start+frame*step;
        if(canLoop && q>=loopEnd)
            return loopStart+std::fmod(q-loopEnd,loopEnd-loopStart);
        return q;
    }
public:
    void begin(const juce::AudioPlayHead::PositionInfo* pos,double rate,double tempo,int frames) {
        const bool previous=rolling;
        rolling=false;
        if(!pos || !pos->getIsPlaying() || !pos->getPpqPosition())return;
        start=*pos->getPpqPosition();
        if(!std::isfinite(start) || !std::isfinite(tempo) || tempo<=0 || rate<=0)return;
        rolling=true;
        step=tempo/(60.*rate);
        jumped=!previous || std::abs(start-expected)>2.*step;
        canLoop=false;
        if(auto loop=pos->getLoopPoints();pos->getIsLooping() && loop){
            loopStart=loop->ppqStart;
            loopEnd=loop->ppqEnd;
            canLoop=std::isfinite(loopStart) && std::isfinite(loopEnd) &&
                    loopEnd>loopStart && start<loopEnd;
        }
        // Negative positions denote 'no external clock' in the shared DSP.
        // Twelve quarters are an integer multiple of every supported division.
        const double lowest=canLoop ? std::min(start,loopStart) : start;
        if(jumped || lowest+offset<0)
            offset=lowest<0 ? 12.*std::ceil(-lowest/12.) : 0.;
        expected=quarterAt(frames);
    }

    void resolve(int frame,double& quarter,uint64_t& revision,uint64_t& transport) {
        const bool useHost=rolling && quarter<0;
        if(useHost){
            const double position=quarterAt(frame);
            if(!wasHost || (frame==0 && jumped) || position+step*.5<lastHost)
                ++hostRevision;
            lastHost=position;
            quarter=position+offset;
            // The grid cell in the shared scheduler already tolerates roundoff near a
            // beat. Give its fractional phase the same side of the boundary. Otherwise
            // a beat just below 13.0 can be published as cell 13 with phase ~1.0.
            const double pulse=quarter*24.;
            const double nearest=std::round(pulse);
            if(std::abs(pulse-nearest)<=24.*step*1.e-7)
                quarter=nearest/24.;
        }else if(wasHost){
            ++hostRevision;
        }
        wasHost=useHost;
        revision+=hostRevision;
        transport+=hostRevision;
    }
};
