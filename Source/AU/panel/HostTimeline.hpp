#pragma once
// AU host PPQ, independent of the pedal MIDI clock. Split a render span
// just before a division boundary, including one inside a host loop.
struct HostTimeline {
    double start=0, step=0, loopStart=0, loopEnd=0, previous=0;
    bool playing=false, loop=false, valid=false;
    double at(int frame) const noexcept {
        double t=start+frame*step;
        return loop && t>=loopEnd ? loopStart+std::fmod(t-loopEnd,loopEnd-loopStart) : t;
    }
    void begin(const juce::AudioPlayHead::PositionInfo* pos,double rate,float tempo) noexcept {
        playing=tempo>0 && pos && pos->getIsPlaying() && pos->getPpqPosition() &&
                std::isfinite(*pos->getPpqPosition());
        if(!playing){valid=false;return;}
        start=*pos->getPpqPosition();step=tempo/(60.*rate);loop=false;
        if(auto points=pos->getLoopPoints();pos->getIsLooping() && points){
            loopStart=points->ppqStart;loopEnd=points->ppqEnd;
            loop=std::isfinite(loopStart)&&std::isfinite(loopEnd)&&loopEnd>loopStart&&start<loopEnd;
        }
    }
    bool split(int i,int& end,int division) noexcept {
        const auto cell=[&](double q){return std::floor((q+step*1.e-6)*24./division);};
        const double q=at(i);
        const bool jump=!valid||std::abs(q-previous-step)>2.*step||q<previous;
        const bool edge=cell(jump?q-step:previous)!=cell(q);
        const double current=cell(q);
        for(int j=i+1;j<end;++j){
            const double next=at(j);
            if(next<q||cell(next)!=current){end=j;break;}
        }
        valid=true;previous=at(end-1);
        return edge;
    }
};
