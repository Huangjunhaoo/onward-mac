#pragma once
// Complete internal P[0..13] mapper, declared P7 hidden-slot index0..6.
// Names describe numerical consumers, not an inferred panel/MIDI CC identity.
// Virtual GPIO words stay in local View; no physical peripheral is touched.
#include "onward/capture.hpp"
#include <cassert>
#include <cmath>
namespace onward {
template<class View> class MapperCore {
public:
    explicit MapperCore(View& state) noexcept:state_(state) {}
    void map() {
        // Preserve the order of observable reads, including repeated access
        // after a write. A plain view can optimize redundant loads.
        const auto packet=[&](unsigned i){return state_.get(0x24000718u+i,1);};
        for(unsigned j=1;j<7;++j) putF(0x24000724u+j*4u,normal(static_cast<std::int32_t>(packet(j))));
        const auto slot=packet(7);assert(slot<=6);state_.put(0x24000744u+slot*4u,packet(8));
        for(unsigned j=0;j<6;++j) putF(0x2400076cu+j*4u,normal(signedWord(state_.get(0x24000744u+j*4u))));
        for(unsigned j=0;j<3;++j) state_.put(0x24000784u+j*4u,(packet(9)>>(2u*j))&3u);
        for(unsigned j=0;j<3;++j) state_.put(0x24000790u+j*4u,(state_.get(0x2400075c)>>(2u*j))&3u);
        for(unsigned bit=0;bit<7;++bit) state_.put(0x2400079cu+bit,(packet(10)>>bit)&1u,1);
        state_.put(0x240007a3,(packet(11)>>7u)&1u,1);
        constexpr std::array<std::uint32_t,6> flags{0x240007a6,0x240007a7,0x240007a4,0x240007a5,0x240007a8,0x240007a9};
        for(unsigned bit=0;bit<6;++bit) state_.put(flags[bit],(packet(11)>>bit)&1u,1);
        constexpr std::array<std::array<std::uint32_t,2>,12> copies{{{0x24000728,0x240007b8},{0x2400072c,0x240007bc},{0x24000730,0x240007c0},{0x24000734,0x240007d4},{0x24000738,0x240007c4},{0x2400073c,0x240007b4},{0x24000784,0x240007ec},{0x24000788,0x240007dc},{0x2400078c,0x240007f4},{0x24000790,0x24000800},{0x24000794,0x2400080c},{0x24000798,0x240007e4}}};
        for(const auto& pair:copies) state_.put(pair[1],state_.get(pair[0]));
        const float u=1.0f-F(0x2400076c),squareU=u*(1.0f-F(0x2400076c)),sumU=(1.0f-F(0x2400076c))+squareU;const double sensitivity=static_cast<double>(sumU)*1.25;putF(0x240209b4,static_cast<float>(sensitivity+1.0));
        state_.put(0x24029f54,state_.get(0x24029f40));state_.put(0x24029f58,state_.get(0x24029ec8));
        const float complementU=1.0f-F(0x2400076c);
        float x=complementU+complementU;if(x>1.0f) x=1.0f;putF(0x240209b8,x*x+1.0f);
        x=static_cast<float>(static_cast<double>(F(0x24000770))*D(0x3ff199999999999aull));putF(0x240007d8,x);if(F(0x240007d8)>1.0f) putF(0x240007d8,1.0f);
        state_.put(0x240007c8,state_.get(0x24000774));state_.put(0x240007b0,state_.get(0x2400077c));
        constexpr std::array<std::array<std::uint32_t,2>,7> staged{{{0x240007a3,0x24000818},{0x240007a2,0x2400081c},{0x240007a0,0x24000838},{0x2400079f,0x24000830},{0x2400079e,0x24000828},{0x2400079d,0x2400082c},{0x2400079c,0x240007e8}}};
        for(const auto& pair:staged) state_.put(pair[1],state_.get(pair[0],1));
        constexpr std::array<std::array<std::uint32_t,2>,6> changes{{{0x24000824,0x24000828},{0x24000820,0x2400081c},{0x240007f0,0x240007f4},{0x24000834,0x24000830},{0x2400083c,0x24000838},{0x240007e0,0x240007e4}}};
        for(const auto& pair:changes) {
            const auto before=state_.get(pair[0]);
            if(before!=state_.get(pair[1])) state_.put(0x24000840,1,1);
        }
        const auto lowByte=packet(12);
        const auto word=lowByte|(packet(13)<<8u);
        state_.put(0x240208bc,packet(1)&3u);
        state_.put(0x2400008c,(packet(1)>>2u)&1u);
        state_.put(0x240208b4,(packet(1)>>3u)&1u,1);
        state_.put(0x240007aa,(packet(1)>>4u)&1u,1);
        const auto edge=state_.get(0x240208b4,1);
        if(edge!=state_.get(0x240208b5,1)) {state_.put(0x240208b8,1,1);state_.put(0x240208b9,1,1);}
        state_.put(0x240208b5,state_.get(0x240208b4,1),1);
        if(state_.get(0x240208bc)==0) {state_.put(0x2400008c,1);pinMode(14,1);state_.put(0x24000098,word);}
        else if(state_.get(0x240208bc)==1) {pinMode(14,0);if(state_.get(0x24000028)==1) {state_.put(0x24000098,31250);state_.put(0x24000028,0);}}
        else if(state_.get(0x240208bc)==2) {state_.put(0x2400008c,1);state_.put(0x24000098,word);pinMode(14,1);}
        if(signedWord(state_.get(0x24000098))<1000) state_.put(0x24000098,1000);
        if(signedWord(state_.get(0x24000098))>32766) state_.put(0x24000098,32766);
        const bool normalClock=state_.get(0x2400082c)==1;const float factor=normalClock?1.0f:2.0f,inverseScale=normalClock?1.0f:0.5f;putF(0x2400012c,inverseScale);putF(0x24000130,1.0f/F(0x2400012c));
        state_.put(0x24029f40,state_.get(0x24000098));
        const auto length=[&](){return signedWord(state_.get(0x24029f40));};
        if(length()>=32768) state_.put(0x24029f40,32767);
        if(length()>0) putF(0x24029f64,1.0f/static_cast<float>(length()));
        else putF(0x24029f64,0.0f);
        if(state_.get(0x240007f0)==1) {
            const double product=static_cast<double>(length())*D(0x3fe8f5c28f5c28f6ull),quotient=product/D(0x40dfffc000000000ull);putF(0x24029f6c,static_cast<float>(quotient+D(0x3fc999999999999aull)));putF(0x24000100,static_cast<float>(static_cast<double>(F(0x24029f64))*D(0x3ff921fb54442d18ull)));
        } else if(state_.get(0x240007f0)==2) {
            const float fraction=static_cast<float>(length())/asFloat(0x46fffe00);const double product=static_cast<double>(fraction)*D(0x3fee666666666666ull);putF(0x24029f6c,static_cast<float>(product+D(0x3fa999999999999aull)));putF(0x24000100,static_cast<float>(static_cast<double>(F(0x24029f64))*D(0x3fe921fb54442d18ull)));
        } else if(state_.get(0x240007f0)==3) {state_.put(0x24029f6c,0x3e4ccccd);state_.put(0x24000100,0x38d1b717);}
        if(static_cast<double>(F(0x24029f6c))>0.99) state_.put(0x24029f6c,0x3f7d70a4);if(F(0x24000100)>=1.0f) putF(0x24000100,1.0f);
        state_.put(0x2402099c,static_cast<std::uint32_t>(trunc(static_cast<float>(length())*factor)));state_.put(0x24029ec8,8192);putF(0x24029ecc,1.0f/static_cast<float>(state_.get(0x24029ec8)));
        // Old condition is consumed before this invocation computes new868.
        const float oldCondition=F(0x24000868),oldSquare=oldCondition*F(0x24000868),oldCube=oldSquare*F(0x24000868);
        const float part=static_cast<float>(static_cast<double>(oldCube)*D(0x3f1a36e2eb1c432dull));putF(0x24029eb4,static_cast<float>(static_cast<double>(part)+D(0x3f10a569b17481b2ull)));state_.put(0x2403a050,1);
        x=F(0x240007bc)*asFloat(0x40100000);putF(0x2402098c,x);if(F(0x2402098c)>=1.125f) putF(0x2402098c,asFloat(0x3f900000));
        const auto count=trunc(F(0x240007c4)*16.0f+2.0f);
        state_.put(0x24029fd0,static_cast<std::uint32_t>(count));
        if(signedWord(state_.get(0x24029fd0))>16) state_.put(0x24029fd0,10000);
        float fade;
        if(state_.get(0x240007dc)==1) fade=F(0x24029f64)*0.125f;
        else if(state_.get(0x240007dc)==2) {
            const auto index=trunc(F(0x240007b0)*8.0f);assert(index>=0 && index<=8);
            const auto reciprocal=F(0x24029f64);
            fade=reciprocal/F(0x240000bcu+static_cast<std::uint32_t>(index)*4u);
            if(static_cast<double>(fade)>0.005) fade=asFloat(0x3ba3d70a);
        } else fade=asFloat(0x3ba3d70a);
        const auto multiplier=state_.get(0x24029fd0);
        const auto product=multiplier*static_cast<std::uint32_t>(length());
        float sustain=1.0f/static_cast<float>(signedWord(product));
        if(signedWord(state_.get(0x24029fd0))>32) sustain=0.0f;
        if(state_.get(0x2400080c)==1) {state_.put(0x24000810,1);state_.put(0x24000814,0);putF(0x24028a18,fade);state_.put(0x24028a1c,0x3ba3d70a);state_.put(0x24028a20,0);putF(0x24028a24,sustain);}
        else if(state_.get(0x2400080c)==2) {state_.put(0x24000810,0);state_.put(0x24000814,0);putF(0x24028a18,fade);putF(0x24028a1c,fade);putF(0x24028a20,sustain);putF(0x24028a24,sustain);}
        else if(state_.get(0x2400080c)==3) {state_.put(0x24000810,0);state_.put(0x24000814,1);putF(0x24028a1c,fade);state_.put(0x24028a18,0x3ba3d70a);putF(0x24028a20,sustain);state_.put(0x24028a24,0);}
        // Deliberately double .005 comparison, not f32 .005 equality.
        putF(0x24028a28,static_cast<double>(F(0x24028a18))==0.005?F(0x24029f64):F(0x24028a18));putF(0x24028a2c,F(0x24029f64)*0.125f);putF(0x24028a18,F(0x24028a18)*factor);
        if(state_.get(0x240007a7,1)) state_.put(0x24028a20,0);if(state_.get(0x240007a5,1)) state_.put(0x24028a24,0);
        const float texture=F(0x2400073c),breakpoint=asFloat(0x3f0f1e3c),slope=1.0f/(1.0f-breakpoint),bias=(-slope)*breakpoint;
        const float textureProduct=texture*slope,rawTexture=textureProduct+bias;putF(0x24029fe4,rawTexture);
        if(F(0x24029fe4)<=0.0f) putF(0x24029fe4,0.0f);else if(F(0x24029fe4)>=1.0f) putF(0x24029fe4,1.0f);
        const float lowBreak=asFloat(0x3ee5cb97),lowSlope=1.0f/lowBreak,lowProduct=F(0x2400073c)*lowSlope,lowBias=(-lowSlope)*0.0f,low=clamp(lowProduct+lowBias);
        state_.put(0x240209b0,state_.get(0x24000780));float gLow,fLow;
        if(state_.get(0x240007e4)==1) {putF(0x240209a4,0.5f);state_.put(0x240209a0,state_.get(0x240007c0));gLow=low;fLow=1.0f;}
        else if(state_.get(0x240007e4)==2) {state_.put(0x240209a4,state_.get(0x240007c0));state_.put(0x240209a0,state_.get(0x240007c0));gLow=fLow=low;}
        else {state_.put(0x240209a4,state_.get(0x240007c0));putF(0x240209a0,0.5f);gLow=1.0f;fLow=low;}
        for(unsigned engine=0;engine<2;++engine) {
            const auto source=engine==0?0x24000074u:0x240000f8u,target=engine==0?0x24029fecu:0x24029ffcu,inverse=engine==0?0x24029ff4u:0x2402a004u;const float amount=engine==0?gLow:fLow;
            for(unsigned o:std::array<unsigned,2>{0,4}) {const float old=F(source+o),y=old==1.0f?amount*amount:F(source+o),coefficient=1.0f-asFloat(0x3dcccccd),part=coefficient*y,rate=part+asFloat(0x3dcccccd);putF(target+o,rate);putF(inverse+o,1.0f/F(target+o));}
        }

        if(state_.get(0x24000800)==1) {state_.put(0x24000804,0);state_.put(0x24000808,1);}else if(state_.get(0x24000800)==2) {state_.put(0x24000804,1);state_.put(0x24000808,1);}else if(state_.get(0x24000800)==3) {state_.put(0x24000804,1);state_.put(0x24000808,0);}
        const auto error=[&](){return F(0x24000734);};
        putF(0x24000858,error());putF(0x2400086c,error());
        const auto curve=[&]() {
            const float a=1.0f-error();
            const float b=1.0f-error();
            return 1.0f-a*b;
        };
        for(unsigned j=0;j<2;++j) {
            const auto off=j*0x18u,attenuation=0x24000860u+0x10u*j;
            putF(0x24000850u+off,static_cast<float>(static_cast<double>(curve())*D(0x3feccccccccccccdull)));
            putF(attenuation,static_cast<float>(static_cast<double>(error())*1.5-0.5));
            if(F(attenuation)<=0.0f) putF(attenuation,0.0f);
            else if(F(attenuation)>=1.0f) putF(attenuation,1.0f);
        }
        const float first=error(),square=first*error(),cube=square*error();
        const double firstPlay=static_cast<double>(cube)*0.5,secondPlay=static_cast<double>(error())*0.5;
        putF(0x24000854,static_cast<float>(firstPlay+secondPlay));
        putF(0x2400085c,curve());
        const float a=error();putF(0x24000864,a*error());
        const float blend=F(0x24000778);
        if(state_.get(0x240007ec)==1) for(auto address:std::array<std::uint32_t,7>{0x24000850,0x24000860,0x24000868,0x24000870,0x24000854,0x2400085c,0x24000864}) putF(address,F(address)*blend);
        else if(state_.get(0x240007ec)==2) for(auto address:std::array<std::uint32_t,5>{0x24000858,0x2400086c,0x24000854,0x2400085c,0x24000864}) putF(address,F(address)*blend);
        else for(auto address:std::array<std::uint32_t,6>{0x24000858,0x2400086c,0x24000850,0x24000860,0x24000868,0x24000870}) putF(address,F(address)*blend);
        constexpr std::array<std::array<std::uint32_t,2>,9> masks{{
            {0x24000808,0x24000858},{0x24000804,0x2400086c},{0x24000808,0x24000850},
            {0x24000808,0x24000860},{0x24000804,0x24000868},{0x24000804,0x24000870},
            {0x24000808,0x24000854},{0x24000808,0x2400085c},{0x24000804,0x24000864}}};
        for(const auto& pair:masks) {
            const float enabled=static_cast<float>(signedWord(state_.get(pair[0])));
            putF(pair[1],enabled*F(pair[1]));
        }
    }
private:
    static double D(std::uint64_t bits) noexcept {return std::bit_cast<double>(bits);}
    static std::int32_t signedWord(std::uint32_t bits) noexcept {return std::bit_cast<std::int32_t>(bits);}
    static std::int32_t trunc(float x) {assert(std::isfinite(x) && static_cast<double>(x)>=-2147483648.0 && static_cast<double>(x)<2147483648.0);return static_cast<std::int32_t>(x);}
    static float normal(std::int32_t raw) {return static_cast<float>(static_cast<double>(raw)*D(0x3f7010106e623351ull));}
    static float clamp(float x) noexcept {return x<=0.0f?0.0f:x>=1.0f?1.0f:x;}
    float F(std::uint32_t a) {return asFloat(state_.get(a));}
    void putF(std::uint32_t a,float x) {state_.put(a,asBits(x));}
    void pinMode(unsigned pin,unsigned mode) {
        if constexpr(requires {state_.onVirtualPinMode(pin,mode);}) state_.onVirtualPinMode(pin,mode);
        const auto mask=3u<<(pin*2u),old=state_.get(0x58020800);state_.put(0x58020800,(old&~mask)|((mode&3u)<<(pin*2u)));
    }
    View& state_;
};
} // namespace onward

