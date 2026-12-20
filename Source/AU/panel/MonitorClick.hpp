#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

// PPQ is always counted in quarter notes. The click follows the host's meter,
// including bar offsets and loop wraps, and is mixed after the wet/dry path.
struct MonitorClick {
    double sampleRate=48000, spacing=0, next=0, hz=1000;
    int age=-1,beat=0,numerator=4;
    float gain=0;
    void reset(double fs){sampleRate=fs;age=-1;spacing=0;}
    void begin(const juce::AudioPlayHead::PositionInfo* pos,bool enabled,float db){
        spacing=0;
        if(!enabled||!pos||!pos->getIsPlaying()||!pos->getPpqPosition()||!pos->getBpm()){
            age=-1;return;
        }
        auto sig=pos->getTimeSignature().orFallback(juce::AudioPlayHead::TimeSignature{4,4});
        numerator=std::max(1,sig.numerator);
        const double bpm=*pos->getBpm(),ppq=*pos->getPpqPosition();
        if(!std::isfinite(bpm)||bpm<=0||!std::isfinite(ppq)){age=-1;return;}
        const double beatLength=4./std::max(1,sig.denominator);
        spacing=sampleRate*60.*beatLength/bpm;
        const double beatPos=(ppq-pos->getPpqPositionOfLastBarStart().orFallback(0.))/beatLength;
        const double upcoming=std::ceil(beatPos-.499999/spacing);
        next=std::round((upcoming-beatPos)*spacing);
        beat=int(std::fmod(upcoming,numerator)+numerator)%numerator;
        gain=juce::Decibels::decibelsToGain(db,-60.f);
    }
    float sample(int frame){
        if(spacing<=0)return 0;
        if(frame>=next){age=0;hz=beat==0?1500.:1000.;beat=(beat+1)%numerator;next+=spacing;}
        if(age<0)return 0;
        double t=age++/sampleRate;if(t>=.024){age=-1;return 0;}
        double env=(1-t/.024);return gain*float(std::sin(juce::MathConstants<double>::twoPi*hz*t)*std::min(1.,t/.001)*env*env);
    }
};
