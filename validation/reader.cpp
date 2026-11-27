#include "../src/Engine.hpp"
#include <iostream>
int main() {
    for(const int hz:{44100,48000,96000}) {
        ReverseCapture a,b;
        a.prepare(hz); a.length=hz;
        for(int i=0;i<hz;++i) a.tape[i]=.1f*std::sin(i*.031);
        GlitchCycle cycle;cycle.playing=0;cycle.readSpan=cycle.packetPeriod=hz/2;
        PlaybackSlice path;
        bool moving=false;
        int wraps=0,last=-1;
        for(int i=0;i<hz;++i) {
            const float v=path.tick(true,1,cycle,a,b,2,.5,500,hz,0);
            if(!std::isfinite(v))return 1;
            const bool next=path.reader.variable.position>0;
            if(moving && !next) {
                if(last>=0 && std::abs((i-last)-3704.*hz/31250.)>1.) return 2;
                ++wraps;last=i;
            }
            moving=next;
        }
        if(wraps<7 || path.length!=7412)return 3;
        std::cout<<hz<<" Hz, L="<<path.length<<", "<<wraps<<" wraps within 1 host sample of 118.528 ms\n";
    }
}
