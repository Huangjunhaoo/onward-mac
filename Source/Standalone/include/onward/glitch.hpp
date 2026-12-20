#pragma once
// Complete reconstructed G-render state equations. Virtual indicator words stay
// inside the View; this code never touches physical GPIO or host device APIs.
#include "onward/consumers.hpp"
#include "onward/reader.hpp"
#include "onward/writer.hpp"
namespace onward {
template<class View> class GlitchCore {
public:
    explicit GlitchCore(View& state) noexcept : state_(state),consumers_(state),random_(state),reader_(state),writer_(state) {}
    bool render(const std::array<float,2>& inputs) {
        const auto ticks=state_.get(0x240421d0);
        const auto mode=state_.get(0x240208bc);
        state_.put(0x240421d0,ticks+1u);
        if(mode==1) {
            const auto incoming=state_.get(0x240208c0);
            const bool changed=incoming!=state_.get(0x240208c4);
            const auto raw=state_.get(changed?0x240208d8:0x240208d4);
            if(changed)state_.put(0x240208d4,raw);
            state_.put(0x240208c4,incoming);
            state_.put(0x24000098,signedWord(raw)>32766?32767u:raw);
        }
        const float current=static_cast<float>(signedWord(state_.get(0x2400008c)));
        const float prior=F(0x24000090);
        float cross=F(0x24000094),primary=0.0f;
        if(current==prior) {
            primary=F(0x24029ef0);
            cross=step(cross,0.01);putF(0x24000094,cross);if(cross>=1.0f) putF(0x24000094,1.0f);
        } else {
            cross=step(cross,0.01,true);putF(0x24000094,cross);
            if(cross<=0.0f) {
                putF(0x24000090,current);state_.put(0x24000094,0);
                for(const auto a:std::array<std::uint32_t,6>{0x24029ef0,0x24029ef4,0x24029f08,0x24029f0c,0x240208c8,0x240208cc}) state_.put(a,0);
            } else primary=F(0x24029ef0);
        }
        const float balance=F(0x240007d8);float mix=1.0f-balance;
        mix=balance>0.5f?mix+mix:1.0f;
        const float targetPitch=F(0x240209a0);
        const float pitch=smooth(F(0x240209a8),targetPitch,0.03);
        putF(0x24029f8c,smooth(F(0x24029f8c),mix,0.001));
        putF(0x240209a8,pitch);
        putF(0x24000874,pitch>0.5f?2.0f:0.5f);
        const double distance=std::fabs(static_cast<double>(pitch)-0.5);
        float shape=static_cast<float>(std::fma(distance,2.125,-0.0625));if(shape<0.0f) shape=0.0f;
        const float blend=shape*shape;putF(0x24000878,blend);
        float rightPrimary,unused;
        if(!voice(0,inputs[0],mode,blend,primary,rightPrimary))return false;
        return voice(1,inputs[1],state_.get(0x240208bc),blend,rightPrimary,unused);
    }
private:
    static std::int32_t signedWord(std::uint32_t x) noexcept {return std::bit_cast<std::int32_t>(x);}
    static std::int32_t trunc(float x) {assert(std::isfinite(x) && static_cast<double>(x)>=-2147483648.0 && static_cast<double>(x)<2147483648.0);return static_cast<std::int32_t>(x);}
    static float step(float x,double k,bool fall=false) {return static_cast<float>(fall?static_cast<double>(x)-k:static_cast<double>(x)+k);}
    static float clamp(float x) noexcept {return x<=0.0f?0.0f:x>=1.0f?1.0f:x;}
    static float smooth(float old,float target,double k) {const float delta=target-old;return static_cast<float>(std::fma(static_cast<double>(delta),k,static_cast<double>(old)));}
    float F(std::uint32_t a) {return asFloat(state_.get(a));}
    void putF(std::uint32_t a,float x) {state_.put(a,asBits(x));}
    void copyRight() {
        if(state_.get(0x24000820)!=1) return;
        for(auto a:{0x24000890u,0x2400007cu,0x24000898u,0x240008a0u})
            state_.put(a+4u,state_.get(a));
        const auto smoothing=state_.get(0x24000084);
        const auto length=state_.get(0x24029f28);
        state_.put(0x24000088,smoothing);
        const auto attenuation=state_.get(0x24000074);
        state_.put(0x24029f2c,length);state_.put(0x24000078,attenuation);
        for(auto a:{0x24029f98u,0x24000064u,0x2400006cu})
            state_.put(a+4u,state_.get(a));
        const auto primary=state_.get(0x24029ef0);
        const auto count=state_.get(0x24000880);
        state_.put(0x24029ef4,primary);
        const auto secondary=state_.get(0x24029f08);
        state_.put(0x24000884,count);
        const auto duration=state_.get(0x24000888);
        state_.put(0x24029f0c,secondary);state_.put(0x2400088c,duration);
        const auto slow=state_.get(0x240008a8,1);
        const auto accumulated=state_.get(0x24029fa0);
        state_.put(0x240008a9,slow,1);state_.put(0x24029fa4,accumulated);
    }
    void indicator() {
        const auto old=state_.get(0x58020814);constexpr std::uint32_t mask=0x4000;
        state_.put(0x58020818,((old&mask)<<16u)|((~old)&mask));
    }
    bool primaryWrap(unsigned ear,std::int32_t& length,std::uint32_t mode,float& window) {
        const auto oldLength=length;
        const auto o=ear*4u;
        state_.put(0x24029ef0+o,0);state_.put(0x24029ef8+o,0);
        const float coefficient=F(0x24000064+o);
        const float accumulated=F(0x24029f98+o)+coefficient;
        state_.put(0x240208b8+ear,0,1);
        putF(0x24029f98+o,accumulated);
        const float quota=oldLength>1000?1.0f/(static_cast<float>(oldLength)-999.0f):1.0f;putF(0x2402a020+o,quota);
        if(accumulated<1.0f) {window=0.0f;return false;}
        state_.put(0x24029f98+o,0);if(mode==1) state_.put(0x240208c8+o,0);
        const float oldSpeed=F(0x24029fa0+o);
        const float speedAccum=oldSpeed+F(0x2400007c+o);putF(0x24029fa0+o,speedAccum);
        if(speedAccum>=1.0f || state_.get(0x240008a8+ear,1)!=0) {state_.put(0x24029fa0+o,0);state_.put(0x24029f08+o,0);state_.put(0x24029f18+o,0);}
        state_.put(0x240008a8+ear,0,1);consumers_.glitchEvent(ear);
        const float factor=F(0x24000064+o);
        length=trunc(static_cast<float>(signedWord(state_.get(0x24029f40)))*factor);
        const auto limit=signedWord(state_.get(0x24029fd0));
        const auto gHeld=F(0x24029fb0+o);
        state_.put(0x24029f28+o,static_cast<std::uint32_t>(length));
        const std::uint32_t increment=limit>100?0u:1u;
        // Both ears use the right handoff flags.
        const bool countG=gHeld==1.0f && F(0x24020908)==1.0f;
        auto gCount=state_.get(0x24029f90+o);
        if(countG) {gCount+=increment;state_.put(0x24029f90+o,gCount);}
        auto fCount=state_.get(0x24029fa8+o);
        if(F(0x24029fb8+o)==1.0f && F(0x24020910)==1.0f) {fCount+=increment;state_.put(0x24029fa8+o,fCount);}
        if(limit<=signedWord(gCount)) state_.put(0x24029fb0+o,0);
        if(limit<=signedWord(fCount)) state_.put(0x24029fb8+o,0);
        if(state_.get(0x240007a5,1)) state_.put(0x24029f90+o,0);
        if(state_.get(0x240007a7,1)) state_.put(0x24029fa8+o,0);
        if(length<804) {
            const float expanded=(F(0x24000858)+1.0f)*2.0f;
            const float u=random_.next("G.short_length.single_redraw");
            const auto source=signedWord(state_.get(0x24029f40));
            const auto index=trunc(expanded*u);
            const float redraw=F(0x24000118u+static_cast<std::uint32_t>(index)*4u);
            length=trunc(static_cast<float>(source)*redraw);
            putF(0x24000064+o,redraw);state_.put(0x24029f28+o,static_cast<std::uint32_t>(length));
        }
        if(ear==0) {
            if(state_.get(0x240208bc)!=1) {indicator();length=signedWord(state_.get(0x24029f28+o));}
        } else {copyRight();length=signedWord(state_.get(0x24029f28+o));}
        window=F(0x24029ef8+o);
        state_.put(0x24000888+o,static_cast<std::uint32_t>(trunc(static_cast<float>(length)*F(0x2400006c+o))));
        return true;
    }
    bool voice(unsigned ear,float input,std::uint32_t mode,float octaveBlend,float primary,float& nextPrimary) {
        const auto o=ear*4u;
        if(!writer_.glitchEar(ear,input))return false;
        float rate=0.0f,secondary=0.0f;
        if(mode!=1 || state_.get(0x240208c8+o)==1) {
            secondary=F(0x24029f08+o);rate=F(0x2400002c+o);
            const float before=primary;primary=primary+1.0f;secondary=secondary+rate;
            putF(0x24029ef0+o,primary);putF(0x24029f08+o,secondary);
            if(mode!=1) state_.put(0x240208c8+o,1);
            else {
                if(before<=401.0f) {putF(0x24029ef8+o,step(F(0x24029ef8+o),0.0025));}
                if(secondary<=402.0f) {secondary=step(secondary,0.0025);putF(0x24029f08+o,secondary);}
            }
        }
        if(static_cast<double>(F(0x24000854))<0.01) {
            rate=F(0x24000874);state_.put(0x240008a0+o,0);state_.put(0x24000084+o,0x3f7ff972);
        } else {
            rate=F(0x2400002c+o);
            const float delta=F(0x2400007c+o)-rate;rate=std::fma(F(0x24000084+o),delta,rate);
        }
        float window=F(0x24029ef8+o);
        auto length=signedWord(state_.get(0x24029f28+o));
        putF(0x2400002c+o,rate);
        bool reload=true;
        const bool falling=static_cast<float>(length-402)<=primary || state_.get(0x240208b8+ear,1)!=0;
        if(falling) {window=step(window,0.0025,true);putF(0x24029ef8+o,window);if(window<0.0f) {reload=primaryWrap(ear,length,mode,window);}}
        else if(state_.get(0x240208c8+o)==1) {window=step(window,0.0025);putF(0x24029ef8+o,window);}
        if(reload) {rate=F(0x2400002c+o);primary=F(0x24029ef0+o);}
        else primary=0.0f;
        const float clampedWindow=clamp(window);if(window<=0.0f || window>=1.0f) putF(0x24029ef8+o,clampedWindow);window=clampedWindow;
        const float square=window*window;float term=std::fma(-window,2.0f,3.0f);
        const float auxiliaryWindow=F(0x24029f00+o);if(auxiliaryWindow<=0.0f || auxiliaryWindow>=1.0f) putF(0x24029f00+o,clamp(auxiliaryWindow));
        const auto count=state_.get(0x24000880+o)+1u;float timing=F(0x24000890+o);state_.put(0x24000880+o,count);
        if(signedWord(count)>=signedWord(state_.get(0x24000888+o)-99u)) {timing=step(timing,0.01);putF(0x24000890+o,timing<=1.0f?timing:1.0f);}
        if(timing<=1.0f) term=term*timing;const float cubic=square*term;
        secondary=F(0x24029f08+o);float other=F(0x24029f18+o);bool otherWrapped=false;
        const float rateExtent=rate*402.0f;
        const float boundary=rate>=1.0f?static_cast<float>(length)-rateExtent:static_cast<float>(length)-402.0f;
        if(secondary>=boundary) {
            other=step(other,0.0025,true);putF(0x24029f18+o,other);
            if(other<0.0f) {secondary=0.0f;other=0.0f;state_.put(0x24029f08+o,0);state_.put(0x24029f18+o,0);otherWrapped=true;}
        } else if(state_.get(0x240208c8+o)==1) {other=step(other,0.0025);putF(0x24029f18+o,other);}
        const float clampedOther=clamp(other);if(!otherWrapped && (other<=0.0f || other>=1.0f)) putF(0x24029f18+o,clampedOther);other=clampedOther;
        auto primaryIndex=trunc(static_cast<float>(length)-primary);
        if(primaryIndex<0) primaryIndex=length;else if(primaryIndex>length) primaryIndex=0;
        const float difference=static_cast<float>(length)-secondary;
        float alternate=difference<0.0f?static_cast<float>(length):difference<=static_cast<float>(length)?difference:0.0f;
        const auto writeCount=state_.get(0x240208e4+o);
        const float oldDirect=F(0x24029f10+o);
        const float direction=F(0x24000898+o);
        const bool overlap=(writeCount-static_cast<std::uint32_t>(primaryIndex)+199u)<=398u;
        bool decrease=false;
        if(direction==1.0f) {primaryIndex=trunc(primary);alternate=secondary;}
        else decrease=overlap && state_.get(0x240209bc+o)==1 && direction==0.0f;
        const float directFade=clamp(step(oldDirect,0.01,decrease));
        const float oldSecondary=F(0x24029f20+o);
        putF(0x24029f10+o,directFade);
        const float baseWeight=directFade*cubic;
        const auto delta=trunc(static_cast<float>(signedWord(writeCount))-alternate);
        const bool secondaryOverlap=(static_cast<std::uint32_t>(delta)+399u)<=798u;
        const float secondaryFade=clamp(step(oldSecondary,0.01,secondaryOverlap && state_.get(0x240209bc+o)==1));putF(0x24029f20+o,secondaryFade);
        const float weighted=cubic*other,alternateWeight=weighted*secondaryFade;
        const GlitchRead params{static_cast<std::uint32_t>(primaryIndex),static_cast<std::uint32_t>(length),alternate,baseWeight,alternateWeight};
        float gain=0.0f;
        std::array<float,4> sources{};
        if(!reader_.tryGlitch(ear,params,[&]{gain=F(0x24029fc0+o);},sources))return false;
        if(state_.get(0x240007a4,1)!=0) {
            const bool fall=F(0x24029fb0+o)==0.0f && state_.get(0x24000814)==0 && state_.get(0x240007a5,1)==0;
            gain=fall?gain-F(0x24028a28):gain+F(0x24028a18);
        } else if(state_.get(0x240007aa,1)==0) gain=step(gain,0.01,true);
        else gain=gain-F(0x24028a2c);
        putF(0x24029fc0+o,clamp(gain));
        float blend=octaveBlend+F(0x240008a0+o);if(blend>=1.0f) blend=1.0f;
        const float rightPrimary=ear==0?F(0x24029ef4):0.0f;
        for(unsigned bank=0;bank<2;++bank) {const float d=sources[bank+2]-sources[bank];putF(0x24029f30u+ear*8u+bank*4u,std::fma(blend,d,sources[bank]));}
        nextPrimary=rightPrimary;return true;
    }
    View& state_;
    ConsumerCore<View> consumers_;
    RandomCore<View> random_;
    ReaderCore<View> reader_;
    WriterCore<View> writer_;
};
} // namespace onward

