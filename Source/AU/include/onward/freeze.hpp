#pragma once
// Complete reconstructed F renderer. Window table and pool belong to View;
// their initialization is explicit and separate from real-time rendering.
#include "onward/consumers.hpp"
#include "onward/reader.hpp"
#include "onward/writer.hpp"
#include "onward/integer.hpp"
#include "onward/window_lookup.hpp"
namespace onward {
template<class View> class FreezeCore {
public:
    explicit FreezeCore(View& state) noexcept : state_(state),consumers_(state),random_(state),reader_(state),writer_(state) {}
    [[nodiscard]] bool render(const std::array<float,2>& inputs) {
        const float balance=F(0x240007d8);
        const float previousPitch=F(0x240209ac);
        const float pitch=smooth(previousPitch,F(0x240209a4),0.01);
        const float oldGain=F(0x24029ed0);
        const float leftWindow=F(0x24028a10);
        const float leftGain=F(0x2402092c);
        putF(0x240209ac,pitch);
        const float target=balance<0.5f?balance+balance:1.0f;putF(0x24029ed0,smooth(oldGain,target,0.001));
        const float rate=pitch>0.5f?2.0f:0.5f;
        const double distance=std::fabs(static_cast<double>(pitch)-0.5);
        float shape=static_cast<float>(std::fma(distance,2.125,-0.0625));if(shape<0.0f) shape=0.0f;
        const float blend=shape*shape;
        const double coefficient=std::fma(static_cast<double>(F(0x2400086c)),0.001,0.0001);
        if(!writer_.freezePair(inputs,leftWindow,leftGain,[&]{putF(0x2400087c,blend);},[&]{
            const std::array<float,2> old{F(0x24028d60),F(0x24028d64)};
            const std::array<float,2> targets{F(0x24028d68),F(0x24028d6c)};
            for(unsigned ear=0;ear<2;++ear) {
                const float delta=targets[ear]-old[ear];
                putF(0x24028d60+ear*4u,static_cast<float>(std::fma(coefficient,static_cast<double>(delta),static_cast<double>(old[ear]))));
            }
        }))return false;
        const float u=random_.next("F.frame.unconditional");putF(0x24029eac,u);
        const float baseIncrement=F(0x24029eb4);
        const float oldNoise=F(0x24029ea8);const double first=-0.5-static_cast<double>(oldNoise),delta=first+static_cast<double>(u);
        const float noise=static_cast<float>(std::fma(delta,0.01,static_cast<double>(oldNoise)));putF(0x24029ea8,noise);
        const double noiseSquare=static_cast<double>(noise)*static_cast<double>(noise);
        putF(0x24029eb0,static_cast<float>(std::fma(noiseSquare,3.176,0.205)));
        const float increment=static_cast<float>(std::fma(static_cast<double>(noise),0.0005,static_cast<double>(baseIncrement)));
        std::array<float,2> phases{};
        for(unsigned i=0;i<2;++i) {float x=F(0x24029ea0u+i*4u)+increment;if(x>=1.0f) x=0.0f;putF(0x24029ea0u+i*4u,x);phases[i]=x;}
        Accumulators accum{};
        // 2c82 latches spacing for the frame. 2f32 tests the live count
        // after each slot; only a continuing loop reloads both phases.
        const float spacing=F(0x24029ed4);
        float offset=0.0f;
        for(unsigned slot=0;;++slot) {
            const auto count=signedWord(state_.get(0x240000f4));
            assert(count<=50);
            if(static_cast<std::int32_t>(slot)>=count) break;
            if(slot) {
                phases[0]=F(0x24029ea0);
                phases[1]=F(0x24029ea4);
            }
            const auto o=slot*4u;
            float speedB=rate;
            if(static_cast<double>(F(0x24000864))<0.01) {
                putF(0x24029928u+o,rate);putF(0x24029860u+o,rate);
                putF(0x240299f0u+o,1.0f);putF(0x24029ab8u+o,1.0f);
            } else speedB=F(0x24029860u+o);
            const float posA=F(0x24029540u+o);
            const float posB=F(0x240296d0u+o);
            const float speedA=F(0x240299f0u+o);
            std::array<std::int32_t,2> indices{};
            std::array<float,2> fractions{};
            for(unsigned family=0;family<2;++family) {
                const float sum=phases[family]+offset;
                fractions[family]=sum-static_cast<float>(trunc(sum));
                indices[family]=trunc(fractions[family]*16384.0f);
            }
            putF(0x24028a40u+o,fractions[0]);
            putF(0x24029540u+o,posA+speedA);
            putF(0x24028b08u+o,fractions[1]);
            putF(0x240296d0u+o,posB+speedB);
            const std::array<float,2> windows{outerWindow(state_,indices[0]),outerWindow(state_,indices[1])};
            if(!voice(slot,0,rate,indices,windows,accum)) return false;
            // Right positions advance only after all left reads succeed.
            const float rightA=F(0x24029608u+o);
            const float rightSpeedB=F(0x24029928u+o);
            const float rightB=F(0x24029798u+o);
            const float rightSpeedA=F(0x24029ab8u+o);
            putF(0x24029798u+o,rightB+rightSpeedB);
            putF(0x24029608u+o,rightA+rightSpeedA);
            if(!voice(slot,1,rate,indices,windows,accum)) return false;
            offset=offset+spacing;
        }
        std::array<std::array<float,2>,2> mixed{};
        for(unsigned ear=0;ear<2;++ear) {
            for(unsigned bank=0;bank<2;++bank) {
                const float a=accum[ear][bank][0],b=accum[ear][bank][1];
                mixed[ear][bank]=std::fma(blend,b-a,a);
            }
        }
        // 3320..3326 snapshot the shared flags once. Right gain is loaded
        // before storing left, but the right slope is loaded afterwards.
        const auto enabled=state_.get(0x240007a6,1);
        const auto mode=state_.get(0x24000810);
        const auto release=state_.get(0x240007aa,1);
        const auto adjust=[&](unsigned o,float gain) {
            if(enabled) {
                const float slope=F(0x24028a1c);
                const bool fall=mode==0 && state_.get(0x240007a7,1)==0 && F(0x24029fb8+o)==0.0f;
                return clamp(fall?gain-slope:gain+slope);
            }
            return clamp(release?gain-F(0x24028a2c):step(gain,0.01,true));
        };
        const float left=adjust(0,F(0x24029fc8));
        const float right=F(0x24029fcc);
        putF(0x24029fc8,left);
        putF(0x24029eb8,mixed[0][0]);putF(0x24029ebc,mixed[0][1]);
        const float adjustedRight=adjust(4,right);
        putF(0x24029ec4,mixed[1][1]);putF(0x24029ec0,mixed[1][0]);
        putF(0x24029fcc,adjustedRight);
        return true;
    }
private:
    using Accumulators=std::array<std::array<std::array<float,2>,2>,2>;
    static std::int32_t signedWord(std::uint32_t x) noexcept {return std::bit_cast<std::int32_t>(x);}
    static std::int32_t trunc(float x) {assert(std::isfinite(x) && static_cast<double>(x)>=-2147483648.0 && static_cast<double>(x)<2147483648.0);return static_cast<std::int32_t>(x);}
    static float step(float x,double k,bool fall=false) {return static_cast<float>(fall?static_cast<double>(x)-k:static_cast<double>(x)+k);}
    static float clamp(float x) noexcept {return x<=0.0f?0.0f:x>=1.0f?1.0f:x;}
    static float smooth(float old,float target,double k) {const float delta=target-old;return static_cast<float>(std::fma(static_cast<double>(delta),k,static_cast<double>(old)));}
    float F(std::uint32_t a) {return asFloat(state_.get(a));}
    void putF(std::uint32_t a,float x) {state_.put(a,asBits(x));}
    [[gnu::always_inline]] float table(std::int32_t index) {assert(index>=0 && index<16384);return F(0x2402a028u+static_cast<std::uint32_t>(index)*4u);}
    float innerWindow(float reciprocal,std::int32_t position) {
        const float first=reciprocal*16384.0f,scaled=first*static_cast<float>(position);
        return table(static_cast<std::int32_t>(static_cast<std::uint32_t>(signedTruncation(scaled))&16383u));
    }
    [[gnu::always_inline]] bool voice(unsigned slot,unsigned ear,float rate,const std::array<std::int32_t,2>& indices,const std::array<float,2>& windows,Accumulators& accum) {
        const auto o=(slot+ear*50u)*4u;
        // A zero fixed14 index is a hit on every invocation, not only a wrap edge.
        if(indices[0]==0) consumers_.primary(slot,ear);
        if(indices[1]==0) consumers_.secondary(slot,ear,rate);
        // Each ear reads the write cursor once. The active flag is read
        // separately for each family only within its own fade region.
        const float positionA=F(0x24029540u+o);
        float speed=0.0f;
        if(ear==0) speed=F(0x240299f0u+o);
        const auto periodA=signedWord(state_.get(0x24028bd0u+o));
        if(ear==1) speed=F(0x240299f0u+o);
        const float oldA=F(0x24029220u+o);
        assert(periodA>=0);
        // Keep the numerator at period zero under the DIV_0_TRP=0 contract.
        const auto a=remainderNoDivideTrap(trunc(positionA),periodA);
        const float innerA=innerWindow(F(0x24028f00u+o),a);
        const auto write=state_.get(0x240208dcu+ear*4u);
        const float limit=speed>=1.0f?speed*200.0f:200.0f;
        const auto diff=static_cast<std::int64_t>(signedWord(write))-a;
        const bool fallA=limit>static_cast<float>(diff<0?-diff:diff) && state_.get(0x240209c4u+ear*4u)==1;
        const float fadeA=clamp(step(oldA,0.005,fallA));
        const float positionB=F(0x240296d0u+o);
        const float oldB=F(0x240293b0u+o);
        const auto periodB=signedWord(state_.get(0x24028d70u+o));
        putF(0x24029220u+o,fadeA);
        assert(periodB>=0);
        const auto b=remainderNoDivideTrap(trunc(positionB),periodB);
        const float reciprocalB=F(0x24029090u+o);
        const float conditionA=F(0x24029b80u+o);
        const float innerB=innerWindow(reciprocalB,b);
        const bool fallB=(write-static_cast<std::uint32_t>(b)+199u)<=398u && state_.get(0x240209c4u+ear*4u)==1;
        const float fadeB=clamp(step(oldB,0.005,fallB));
        putF(0x240293b0u+o,fadeB);
        const float conditionB=F(0x24029d10u+o);
        // Inactive parity still performs both condition loads and fade updates.
        if(!(slot%2u==ear || state_.get(0x24000820)==1)) return true;
        const FreezeRead read{{static_cast<std::uint32_t>(a),static_cast<std::uint32_t>(b)},
            {windows[0],windows[1],conditionA,conditionB,innerA,innerB,fadeA,fadeB},
            {accum[ear][0][0],accum[ear][0][1],accum[ear][1][0],accum[ear][1][1]}};
        std::array<float,4> result{};
        if(!reader_.tryFreeze(slot,ear,read,result)) return false;
        for(unsigned bank=0;bank<2;++bank) for(unsigned family=0;family<2;++family) accum[ear][bank][family]=result[bank*2u+family];
        return true;
    }
    View& state_;
    ConsumerCore<View> consumers_;
    RandomCore<View> random_;
    ReaderCore<View> reader_;
    WriterCore<View> writer_;
};
} // namespace onward


