#pragma once
#include <algorithm>
#include <cmath>
#include <array>
#include <vector>
namespace onwardMotion {
// Glitch and Freeze use the same measured motion law. MIDI Error rate is
// independent of the Vibrato LFO; Chorus keeps its fixed slow cycle.
inline float activeSpan(float sizeMs,bool sync){return std::max(20.f,sizeMs-(sync?25.6f:0.f));}
inline float vibratoRate(float sizeMs,bool sync) {return std::clamp(250.f/activeSpan(sizeMs,sync),.03f,12.f);}
inline float vibratoDepth(float sizeMs,bool sync) {
    return std::clamp(1.31f+.004876f*activeSpan(sizeMs,sync),.15f,12.f);
}
inline constexpr float chorusRate=.4974f,chorusDepth=1.311f,chorusBase=1.9665f;
inline constexpr float chorusVoice=.75f;
inline float vibratoBase(float sizeMs,bool sync){return vibratoDepth(sizeMs,sync)+.5f;}
// Crossfade complete voices. Switching a single modulated read head jumps its
// phase even when the old wet gain is still up, which made mode changes click.
class Voice {
    std::vector<float> buffer;int head=0,target=1;float fs=48000,progress=1;
    std::array<float,3> weight{0,1,0},start{0,1,0};
    float depth=0,base=4;
    float read(float ms)const{
        float offset=std::clamp(ms*fs*.001f,0.f,float(buffer.size()-3));int i=int(offset),a=head-i;if(a<0)a+=int(buffer.size());int b=a?a-1:int(buffer.size())-1;return buffer[a]+(offset-i)*(buffer[b]-buffer[a]);
    }
public:
    void prepare(float rate){fs=rate;buffer.assign(int(std::ceil(rate*.064f))+4,0);head=0;target=1;progress=1;weight=start={0,1,0};depth=0;base=4;}
    bool hasChorusWeight()const{return weight[2]>0.f;}
    float tick(float input,float phase,int mode,float sizeMs,bool sync){
        return tick(input,phase,phase,mode,sizeMs,sync);
    }
    float tick(float input,float vibratoPhase,float chorusPhase,int mode,float sizeMs,bool sync,float centerMs=chorusBase,float delayBias=0.f){
        buffer[head]=input;
        depth+=(vibratoDepth(sizeMs,sync)-depth)*std::min(1.f,1.f/(.005f*fs));
        base+=(vibratoBase(sizeMs,sync)-base)*std::min(1.f,1.f/(.005f*fs));
        mode=std::clamp(mode,0,2);if(mode!=target){start=weight;target=mode;progress=0;}
        const float w=progress*progress*(3.f-2.f*progress);
        for(int i=0;i<3;++i)weight[i]=start[i]+w*((i==target?1.f:0.f)-start[i]);
        progress=std::min(1.f,progress+1.f/(.012f*fs));
        float y=weight[0]*read(base+vibratoPhase*depth)+weight[1]*input+weight[2]*chorusVoice*((1.f-delayBias)*input+(1.f+delayBias)*read(centerMs+chorusPhase*chorusDepth));
        if(++head==int(buffer.size()))head=0;return y;
    }
};
}
