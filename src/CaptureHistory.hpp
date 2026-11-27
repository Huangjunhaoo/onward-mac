#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// Two readers can be live at once. Preserve the preceding version of a
// location when the incoming capture writes over the same source position.
struct CaptureHistory {
    struct Revision { uint64_t generation=0; float sample=0; };
    struct Cell {
        Revision latest, preceding;
        void put(uint64_t id,float x) {
            if(id>latest.generation){preceding=latest;latest={id,x};}
            else if(id==latest.generation)latest.sample=x;
            else if(id>=preceding.generation)preceding={id,x};
        }
        const Revision* lookup(uint64_t id,uint64_t floor)const {
            if(latest.generation<=id && latest.generation>=floor)return &latest;
            if(preceding.generation<=id && preceding.generation>=floor)return &preceding;
            return nullptr;
        }
        float get(uint64_t id,uint64_t floor)const {
            const auto* r=lookup(id,floor);return r ? r->sample : 0.f;
        }
    };

    // Keep actual DI arriving after the currently audible prefix, up to the
    // measured native read limit. A subsequent reader may expose that range.
    struct RawTake {
        std::vector<float> data;
        uint64_t id=0;
        int written=0,pins=0;
        void append(uint64_t writer,float sample) {
            if(id==writer && written<int(data.size()))data[written++]=sample;
        }
    };
    // Two audible/pending banks may each retain a backing take. Four more
    // slots keep the current writer and its predecessors available without a
    // buffer copy or invalidating either live reader on rapid re-grabs.
    RawTake takes[6];
    RawTake* startTake(uint64_t id) {
        RawTake* oldest=nullptr;
        for(auto& take:takes)
            if(!take.pins && (!oldest || take.id<oldest->id))oldest=&take;
        oldest->id=id;oldest->written=0;
        return oldest;
    }
    RawTake* findTake(uint64_t id,uint64_t earliest) {
        if(id<earliest)return nullptr;
        for(auto& take:takes)if(take.id==id)return &take;
        return nullptr;
    }
    std::vector<Cell> samples;
    uint64_t generation=0,floor=1;
    int extent=0,lastCaptureNote=-1,requestedNote=-1;
    uint64_t requestRevision=0;
    bool active=false,hasEdited=false;
    void prepare(int capacity,int rawCapacity){samples.resize(capacity);for(auto& t:takes)t.data.resize(rawCapacity);}
    void observe(bool enabled,int note){
        if(note!=requestedNote){
            if(enabled && active && lastCaptureNote>=0)hasEdited=true;
            requestedNote=note;++requestRevision;
        }
        if(enabled && !active){hasEdited=false;lastCaptureNote=-1;extent=0;floor=generation+1;}
        active=enabled;
    }
};
