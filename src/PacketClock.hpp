#pragma once
#include <cstdint>
#include <cmath>

// The F8 count remains the timing authority. A sounding packet adopts the
// requested division at its next return. Retain that pulse as the phase origin.
struct PacketClock {
    double pulse=0.,next=0.;
    int requested=-1,ticks=24;
    // Consecutive read boundaries publish the write selection and the
    // addressable tail independently. This history survives a bank swap.
    int active=-1,completed=-1,mature=-1;
    uint64_t epoch=0,count=0;
    bool capturedPhase=false,valid=false;
    bool step(bool synced,bool grid,int note,bool sounding,uint64_t transport) {
        if(!synced || epoch!=transport){
            capturedPhase=valid=false;
            active=completed=mature=-1;
        }
        epoch=transport;
        if(synced && valid && sounding && note!=requested)capturedPhase=true;
        requested=note;
        const bool returned=capturedPhase ? pulse+1.e-8>=next : grid;
        if(returned){
            double start=capturedPhase?next:std::round(pulse);
            if(pulse-start>=ticks)start=std::floor(pulse);
            next=start+ticks;
            mature=completed;
            completed=active;
            active=note;
            valid=synced;
            ++count;
        }
        return returned;
    }
};
