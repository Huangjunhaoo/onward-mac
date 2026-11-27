#include "../src/FreezeEngine.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>
using namespace onward::freeze;
int main(int argc,char** argv) {
    const float octave=argc>1 ? std::strtof(argv[1],nullptr) : .5f;
    auto core=std::make_unique<Engine>(internalRate);
    auto& e=*core;
    e.reader.period={6000,7000};
    e.reader.target={8192,8192};
    e.reader.clock.x=e.reader.clock.y=.99996f;
    Controls c; c.manual=c.held=c.enabled=true;
    c.octave=octave;
    if (argc>3) c.spread=std::atoi(argv[3])!=0;
    if (argc>2) {c.cleanGlitchClock=true; c.period=std::atoi(argv[2]);}
    e.capture.gain=1.f;
    e.capture.validEnd.fill(8192);
    for(auto& bank:e.capture.bank)
        for(int i=0;i<8192;++i) {
            bank[0][i]=float((i*5)%257-128)/256.f;
            bank[1][i]=float((i*7)%251-125)/256.f;
        }
    std::fwrite(e.reader.window.data(),sizeof(float),16384,stdout);
    for(int i=0;i<19000;++i) {
        auto wet=e.internal({},c);
        const float rec[]={e.readOutput.previousInput[0],e.readOutput.previousInput[1],
            wet[0],wet[1],e.reader.clock.x,e.reader.period[0],e.reader.period[1]};
        std::fwrite(rec,sizeof(float),7,stdout); std::fwrite(&e.rng,4,1,stdout);
    }
}
