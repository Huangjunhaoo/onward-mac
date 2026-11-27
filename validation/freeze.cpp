#include "../src/FreezeEngine.hpp"
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace onward::freeze;
static void check(bool ok,const char* message) {if(!ok)throw std::runtime_error(message);}
int main() {
    {
        SpreadMode mode;
        check(mode.beginFrame(false)==1.f && !mode.spread,"start in restored spread mode");
        int ticks=0;
        while (!mode.spread && ticks<1100) {
            mode.beginFrame(true);
            mode.endFrame(true);
            ++ticks;
        }
        check(ticks>=1000 && ticks<=1001 && mode.gain==0.f,"commit spread only at silence");
        for (int i=0;i<1100;++i) mode.endFrame(true);
        check(mode.gain==1.f,"restore routed output gain");
        for (int i=0;i<37;++i) mode.endFrame(false);
        for (int i=0;i<50;++i) mode.endFrame(true);
        check(mode.spread && mode.gain==1.f,"reversing an uncommitted toggle restores the active mode");
    }
    ReadOutput output;
    check(output.process({2.f,-4.f},1.f)==Stereo{0,0},"read output uses the previous stage");
    check(output.process({},1.f)==Stereo{1,-2},"stereo adjacent-sample average");
    check(output.process({},1.f)==Stereo{1,-2},"second sample of the impulse response");
    check(output.process({},1.f)==Stereo{},"no extra wet tail");
    output={};
    for(int i=0;i<3;++i)check(output.process({1,2},.4f)==Stereo{},"fractional refresh waits");
    check(output.phase==0.f && output.process({},.4f)==Stereo{.5f,1.f},"refresh clears the phase");
    check(output.process({},.4f)==Stereo{1.f,2.f},"held sample on a nonrefreshing frame");
    {
        onward::HeldRead reader;
        auto& head=reader.heads[0][0][3];head.restart(6017,.205f);
        auto sample=[](int,int){return 0.f;};
        auto step=[](int,int,int){return 1.f;};
        reader.tick(sample,false,true,.5f,.4f,step,0,false,false);
        check(head.length==6017,"moving ERROR away from zero preserves each open window");
        reader.tick(sample,false,true,.5f,.4f,step,0,false,true);
        check(head.length==6017,"returning to zero preserves an open window");
    }
    auto guard=[](int distance,bool primary,bool recording,float initial) {
        onward::Head head; head.step=2.f; head.writeGuard=initial;
        head.followWriter(1000,1000+distance,recording,primary);
        return head.writeGuard;
    };
    check(guard(399,true,true,.5f)==.495f && guard(-400,true,true,.5f)==.505f,"pitch-scaled primary guard");
    check(guard(-199,false,true,.5f)==.495f && guard(200,false,true,.5f)==.505f,"secondary guard");
    check(guard(0,true,false,.999f)==1.f && guard(0,false,true,.001f)==0.f,"guard release and limits");
    Controls c;c.enabled=true;c.manual=true;c.held=true;
    Capture rec;rec.request(false,1);
    int waited=0;
    while(rec.takes==0 && waited<300){rec.advance({.2f,-.2f},c);++waited;}
    check(waited>=250 && waited<=252 && rec.written[rec.active]==1,"faded switch and count reset");
    for(int n=1;n<8192;++n)rec.advance({.2f,-.2f},c);
    check(!rec.recording && rec.read(0,4096)==.2f && rec.read(1,4096)==-.2f,"written stereo bank");
    rec.request(true);
    while(rec.takes==1)rec.advance({.4f,-.4f},c);
    check(rec.read(0,4096)>0.f && rec.read(0,4096)<.2f,"crossfade starts between distinct banks");
    for(int n=0;n<2000;++n)rec.advance({.4f,-.4f},c);
    check(rec.read(0,1000)==.4f && rec.read(0,4096)==0.f,"cold second bank is silent ahead of cursor");
    while(rec.recording)rec.advance({.4f,-.4f},c);
    c.held=false;
    rec.request(true);
    while(rec.takes==2)rec.advance({0.f,0.f},c);
    check(rec.bank[rec.active][0][4096]==.2f,"third capture retains first bank");
    for(int i=1;i<4096;++i)rec.advance({0.f,0.f},c);
    check(rec.read(0,4096)==.2f && rec.read(1,4096)==-.2f,"third pass reads two-passes-old material ahead");
    rec.advance({1.f,-1.f},c);
    check(rec.read(0,4096)==.5f && rec.read(1,4096)==-.5f,"full window replaces retained bank sample");
    const int edge=8000;
    while(rec.written[rec.active]<edge)rec.advance({0.f,0.f},c);
    const float oldCell=rec.bank[rec.active][0][edge],weight=rec.writeWindow*rec.writeGain;
    rec.advance({0.f,0.f},c);
    check(oldCell>0 && weight>0 && weight<1 &&
          std::abs(rec.read(0,edge)-oldCell*(1.f-weight))<1.e-6f,"window retains resident cell on overwrite");
    std::cout<<"request to first write: "<<waited<<" internal frames, stereo and progressive handoff pass\n";

    // The original dispatch routine assigns the relative-rise event one
    // pass and the level event two, with the relative-rise branch first.
    auto event=[](float level,float base,int age,bool automatic) {
        AttackDetector a;
        a.level=a.follower={level,level};a.baseline={base,base};a.age={age,age};
        return a.tick({level,level},2.f,1200,automatic);
    };
    check(event(.01f,1.f,0,true)==2,"level chooses two write passes");
    check(event(.01f,.005f,3000,true)==1,"relative rise priority");
    check(event(.0008f,.0003f,2399,true)==0 && event(.0008f,.0003f,2400,true)==1,"strict twice-period guard");
    check(event(.01f,1.f,0,false)==0,"manual disables automatic dispatch");
    Controls play;play.enabled=true;play.period=1200;play.sustainCycles=2;
    Capture cy;cy.request(false,2);
    while(!cy.recording)cy.advance({},play);
    check(cy.gain<=play.fadeStep,"no full-gain jump on first capture");
    while(cy.passesLeft==2)cy.advance({.2f,-.2f},play);
    check(cy.recording && cy.written[cy.active]==0 && cy.takes==1,"second pass reuses selected bank");
    cy.request(true); check(!cy.requested,"busy explicit grab ignored by firmware");
    while(cy.recording)cy.advance({.4f,-.4f},play);
    check(cy.bank[cy.active][0][4096]==.4f && cy.bank[cy.active][1][4096]==-.4f,"second pass stores later input");
    cy.gain=.13f;cy.sustained=false;cy.requested=true;cy.writeGain=0.f;
    cy.advance({},play);
    check(std::abs(cy.gain-.135f)<1.e-6f,"bank switch preserves audible gain and adds one fade step");
    for(float old=cy.gain;cy.gain<1.f;old=cy.gain) {
        cy.advance({},play);
        check(cy.gain-old<=play.fadeStep+1.e-6f,"gain slew bound");
    }

    for(int rate:{44100,48000,96000}) {
        auto e=std::make_unique<Engine>(rate);
        c.held=false;
        double monoLeft=0,leak=0;
        for(int n=0;n<rate*2;++n) {
            if(n==rate/10)e->grab=true;
            if(n==rate/2)c.held=true;
            Stereo input{n<rate/2 ? float(.2*std::sin(n*6.2831853*220./rate)):0.f,0.f};
            auto out=e->process(input,c);
            if(n>rate){monoLeft+=out[0]*out[0];leak+=out[1]*out[1];}
        }
        check(monoLeft>0 && leak==0 && e->capture.takes==1,"held stereo isolation");
        c.enabled=false;
        for(int n=0;n<rate/20;++n)e->process({},c);
        check(e->capture.validEnd[0]==0 && e->capture.validEnd[1]==0 &&
              e->capture.read(0,4096)==0.f,"bypass invalidates retained audio");
        c.enabled=true;
        std::cout<<rate<<" Hz, left-only capture, held tail RMS "<<std::sqrt(monoLeft/rate)<<", right leakage 0\n";
    }
}
