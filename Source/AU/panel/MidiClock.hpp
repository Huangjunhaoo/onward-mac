#pragma once
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdint>

class MidiClock065 {
    double fs=48000, current=0;
    int64_t previous=-1, last=-1;
    std::array<double,24> periods{};
    int count=0,index=0;
    int64_t pulse=0,nextSongPulse=0;
    bool songMode=false,running=false,anchorNext=false,absolutePosition=false,confirmTempo=false;
    uint64_t revision=0,transportEpoch=0;
    double longestTick()const{return fs*60./(20.*24)*1.1;}
public:
    void reset(double rate) {
        *this=MidiClock065{};
        fs=rate;
    }
    void start() {
        nextSongPulse=0;
        absolutePosition=true;
        resume();
    }
    void resume() {songMode=true;running=true;anchorNext=true;confirmTempo=true;count=index=0;}
    void stop() {songMode=true;running=false;anchorNext=false;}
    void locate(int sixteenths) {
        nextSongPulse=int64_t(sixteenths)*6;
        songMode=true;anchorNext=true;absolutePosition=true;
    }
    uint64_t transportRevision() const {return transportEpoch;}
    uint64_t phaseRevision() const {return revision;}
    bool hasSongPhase() const {return absolutePosition && running && !anchorNext;}
    void tick(int64_t frame,double predictedQuarter=-1) {
        const bool newStream=previous<0 || frame>=expiresAt();
        const bool anchor=songMode && running && anchorNext;
        const bool reconnect=previous>=0 && frame-previous>longestTick();
        if(newStream || anchor || reconnect)++revision;
        if(anchor)++transportEpoch;
        if(newStream){
            confirmTempo=true;count=index=0;
            if(!anchor)absolutePosition=false;
        }
        if(reconnect && !anchor && predictedQuarter>=0) {
            // Clock alone carries no song position. Preserve the coasted
            // beat count and align the nearest pulse to the returning wire.
            pulse=std::llround(predictedQuarter*24.);
            if(!songMode || running)nextSongPulse=pulse+1;
            absolutePosition=false;
        } else if(songMode && running) {
            pulse=nextSongPulse;
            nextSongPulse=pulse+1;
            anchorNext=false;
        } else {
            // With bare F8 the measured pedal counts the first pulse as 1/24.
            // A stopped transport can send idle clocks without advancing SPP.
            if(newStream)pulse=0;
            ++pulse;
            if(!songMode)nextSongPulse=pulse+1;
        }
        if(previous>=0) {
            const double gap=double(frame-previous);
            if(gap>=fs*60/(300.*24)*.9 && gap<=longestTick()) {
                if(count && std::abs(gap-periods[(index+23)%24])>gap*.18)count=index=0;
                periods[index]=gap;index=(index+1)%24;count=std::min(24,count+1);
                // Live can catch up after an SPP with a short burst of 2x
                // clocks. Count their positions, but wait for a full stable
                // quarter before changing the audio period.
                if(count==24) {
                    double sum=0;
                    for(int i=0;i<count;++i)sum+=periods[i];
                    current=std::clamp(fs*60*count/(24*sum),20.,300.);
                    if(confirmTempo){++revision;confirmTempo=false;}
                }
            } else {
                count=index=0;
                // A brief gap should not replace a known source tempo
                // with the local knob while the receiver fills its meter.
                if(!reconnect || newStream)current=0;
            }
        }
        previous=last=frame;
    }
    bool divisionEdge(int clocks) const noexcept {
        return clocks>0 && (!songMode||running) && pulse%clocks==0;
    }
    // Split at the first sample outside the receiver's existing hold time.
    int64_t expiresAt() const noexcept {return last<0 ? -1 : last+static_cast<int64_t>(std::ceil(fs*.75));}
    float bpm(int64_t frame) const {return (!songMode||running) && last>=0 && frame-last<fs*.75?float(current):0.f;}
    double quarterPosition(int64_t frame,float tempo) const {
        if(last<0 || frame-last>=fs*.75)return -1;
        const double tickFrames=fs*60./(std::max(20.f,tempo)*24.);
        // The next F8 owns its grid edge. A slower incoming tempo must not
        // synthesize an extra edge before that pulse arrives. After Stop,
        // the current bank can coast when a transport stops sending clocks.
        const double progress=(frame-last)/tickFrames;
        const bool coasting=(songMode && !running) || frame-last>longestTick();
        const double fraction=coasting ? progress : std::min(progress,.999999);
        return (double(pulse)+fraction)/24.;
    }
    static double divisionPhaseFromQuarter(double quarter,int clocks) {
        if(quarter<0)return -1;
        const double phase=quarter*24./clocks;
        return phase-std::floor(phase);
    }
    double divisionPhase(int64_t frame,float tempo,int clocks) const {
        return divisionPhaseFromQuarter(quarterPosition(frame,tempo),clocks);
    }
    double quarterPhase(int64_t frame,float tempo) const {return divisionPhase(frame,tempo,24);}
};
