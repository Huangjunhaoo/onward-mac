#pragma once
#include "CaptureHistory.hpp"
#include <vector>
#include <algorithm>

// The fresh prefix, previously valid tail and window visible to the reader
// have distinct lifetimes. Changing a control never erases their contents.
struct ReverseCapture {
    std::vector<float> tape;
    int length=0,head=0;
    int continuation=0,continuationLimit=0,bestOrigin=0;
    double slidingEnergy=0.,bestEnergy=0.;
    double absoluteSum=0.,squareSum=0.;
    float soundingFraction(double span) const {
        // Equal-amplitude samples occupying k frames of the slice give k/span.
        // Silence and input gain do not require a detection threshold.
        return squareSum>0. ? float(std::min(1.,absoluteSum*absoluteSum/(std::max(1.,span)*squareSum))) : 0.f;
    }
    float readPhrase(double position,int origin)const {
        if(origin<=0 || origin>continuation)return read(position);
        if(position<0. || position>=length)return 0.f;
        const int end=length+origin;
        const int localIndex=int(position);
        const int index=localIndex+origin;
        const float fraction=float(position-localIndex);
        return tape[index]+fraction*(tape[std::min(index+1,end-1)]-tape[index]);
    }
    bool writing=false;
    int noteAtStart=-1;double beatsAtStart=1;
    CaptureHistory* history=nullptr;
    uint64_t generation=0,floor=0,requestRevision=0;
    bool sizeHandoff(const CaptureHistory& h)const {
        return h.active && (changedSize || requestRevision!=h.requestRevision);
    }
    int inherited=0,visibleTail=0;
    CaptureHistory::RawTake* recording=nullptr;
    CaptureHistory::RawTake* backing=nullptr;
    void releaseBacking(){
        if(backing){--backing->pins;backing=nullptr;}
    }
    void chooseTail(bool usePrevious){
        releaseBacking();
        const uint64_t age=usePrevious ? 1 : 2;
        if(hadPreviousTake && generation>age)backing=history->findTake(generation-age,floor);
        if(backing)++backing->pins;
    }
    bool tailStaged=false,changedSize=false,hadPreviousTake=false;
    void prepare(int capacity){tape.resize(capacity);}
    void begin(CaptureHistory& h,int note,double readBeats){
        noteAtStart=note;beatsAtStart=readBeats;
        history=&h;writing=false;requestRevision=h.requestRevision;
        changedSize=h.active && h.lastCaptureNote>=0 && h.lastCaptureNote!=note;
        inherited=h.active ? h.extent : 0;
        hadPreviousTake=generation>=h.floor && length>0;
        generation=h.active ? ++h.generation : 0;
        releaseBacking();
        recording=generation ? h.startTake(generation) : nullptr;
        if(generation)h.lastCaptureNote=note;
        floor=h.floor;visibleTail=0;tailStaged=false;
    }
    void openRead(int limit) {
        if(tailStaged)visibleTail=std::min(limit,inherited);
        // The bank's complete prefix is offered on one read and its backing
        // interval is made available at the following read boundary.
        if(!writing && inherited>length)tailStaged=true;
    }
    int available()const{return std::max(length,visibleTail);}
    float at(int index)const {
        if(index<length)return tape[index];
        if(backing && index<backing->written){
            if(const auto* native=history->samples[index].lookup(generation,backing->id))return native->sample;
            return backing->data[index];
        }
        return history->samples[index].get(generation,floor);
    }
    struct Samples {
        const ReverseCapture& bank;
        int size()const{return int(bank.tape.size());}
        float operator[](int i)const{return i<bank.available() ? bank.at(i) : 0.f;}
    };
    Samples samples()const{return {*this};}
    float read(double position) const {
        const int end=available();
        if(position<0 || position>=end)return 0.f;
        const int index=int(position);
        const float fraction=float(position-index);
        const float x=at(index), next=at(std::min(index+1,end-1));
        return x+fraction*(next-x);
    }
    void copyRange(int start,int end,float* out)const {
        const int nativeEnd=std::clamp(length,start,end);
        std::copy(tape.begin()+start,tape.begin()+nativeEnd,out);
        for(int i=nativeEnd;i<end;++i)out[i-start]=at(i);
    }
    float run(float x,bool write){
        if(recording && history->active && floor==history->floor)recording->append(generation,std::clamp(x,-.5f,.5f));
        if(write){
            if(!writing){length=0;continuation=bestOrigin=0;slidingEnergy=bestEnergy=0.;absoluteSum=squareSum=0.;}
            writing=true;
            if(length<int(tape.size())){
                const float sample=std::clamp(x,-.5f,.5f);
                tape[length]=sample;
                absoluteSum+=std::abs(sample);
                squareSum+=double(sample)*sample;
                if(generation){
                    history->samples[length].put(generation,sample);
                    if(floor==history->floor)history->extent=std::max(history->extent,length+1);
                }
                ++length;
            }
            return 0;
        }
        if(length>0 && continuation<continuationLimit && length+continuation<int(tape.size())){
            // A complete beat includes the input heard while its wet output
            // rests. Keep a contiguous playback aperture: letting its trailing
            // edge in discards an equal amount of signal at the leading edge.
            const double trailing=std::clamp(x,-.5f,.5f);
            const double leading=tape[continuation];
            tape[length+continuation++]=float(trailing);
            slidingEnergy+=trailing*trailing-leading*leading;
            if(slidingEnergy>bestEnergy){
                bestEnergy=slidingEnergy;
                bestOrigin=continuation;
            }
        }
        if(writing){head=std::max(0,length-1);writing=false;}
        if(!length)return 0;
        if(head>=available())head=available()-1;
        const float out=at(head);
        if(--head<0)head=available()-1;
        return out;
    }
};
