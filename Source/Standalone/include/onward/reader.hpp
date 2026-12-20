#pragma once
// Explicit-position reader/handoff equations. Upstream positions and window
// factors remain separate inputs until the full G/F renderer is integrated.
#include "onward/capture.hpp"
#include <array>
#include <type_traits>
#include "onward/generated_state.hpp"
#include <cassert>
#include <cmath>
#include <cstdint>
namespace onward {
struct GlitchRead {
    std::uint32_t primary, length;
    float alternate, baseWeight, alternateWeight;
};
struct FreezeRead {
    std::array<std::uint32_t,2> positions;
    std::array<float,8> factors;
    std::array<float,4> accumulators;
};
template<class View> class ReaderCore {
public:
    explicit ReaderCore(View& state) noexcept : state_(state) {}
    void phase(Engine engine, float left=0.0f, float right=0.0f, float scale=1.0f,float* nextTick=nullptr) {
        const bool glitch=engine==Engine::glitch;
        const std::uint32_t raw=glitch?0x240208f4:0x240208fc;
        const std::uint32_t inc=glitch?0x24028a30:0x24028a38;
        const std::uint32_t common=glitch?0x24028a18:0x24028a1c;
        const std::uint32_t weight=glitch?0x24020904:0x2402090c;
        const std::uint32_t allow=glitch?0x240209cc:0x240209d4;
        const std::uint32_t age=glitch?0x2400009c:0x240000ac;
        const auto advance=[](float first,float last) {
            const float p=first+last;
            return p>1.0f?1.0f:p;
        };
        const float rawL=asFloat(state_.get(raw));
        const float incL=asFloat(state_.get(inc));
        if (glitch) {
            // 44d6..464c: both channels and both clock terms precede the stores.
            const float rawR=asFloat(state_.get(raw+4u));
            const float c=asFloat(state_.get(common));
            const float incR=asFloat(state_.get(inc+4u));
            const float tick=asFloat(state_.get(0x24029f70));
            const float step=asFloat(state_.get(0x24000130));
            const float l=advance(rawL+incL,c);
            const float r=advance(c+rawR,incR);
            state_.put(raw,asBits(l));
            state_.put(raw+4u,asBits(r));
            const float advanced=tick+step;
            state_.put(0x24029f70,asBits(advanced));
            if(nextTick) {
                assert(step==1.0f || step==2.0f);
                *nextTick=advanced;
            }
            state_.put(allow,l>=1.0f?1u:0u);
            state_.put(age,state_.get(age)+1u);
            const auto ageR=state_.get(age+4u);
            state_.put(weight,asBits(l*l*std::fma(-l,2.0f,3.0f)));
            state_.put(weight+4u,asBits(r*r*std::fma(-r,2.0f,3.0f)));
            state_.put(age+4u,ageR+1u);
            state_.put(allow+4u,r>=1.0f?1u:0u);
        } else {
            // 46bc..47a8: retain the old detector values until each update.
            const float incR=asFloat(state_.get(inc+4u));
            const auto leftA=0x240289f8u, rightA=0x240289fcu;
            const float oldL=asFloat(state_.get(leftA));
            const float c=asFloat(state_.get(common));
            const float rawR=asFloat(state_.get(raw+4u));
            const float oldR=asFloat(state_.get(rightA));
            const float absL=std::fabs(left*scale);
            state_.put(0x24028a00u,asBits(absL));
            const std::array<float,2> phases{advance(rawL+incL,c),advance(c+rawR,incR)};
            state_.put(raw,asBits(phases[0]));state_.put(raw+4u,asBits(phases[1]));
            const float squareL=phases[0]*phases[0],smoothL=squareL*std::fma(-phases[0],2.0f,3.0f);
            const float squareR=phases[1]*phases[1],smoothR=squareR*std::fma(-phases[1],2.0f,3.0f);
            state_.put(weight,asBits(smoothL));state_.put(weight+4u,asBits(smoothR));
            state_.put(allow,phases[0]>=1.0f?1u:0u);
            const float nextL=static_cast<float>(std::fma(static_cast<double>(absL-oldL),0.005,static_cast<double>(oldL)));
            state_.put(leftA,asBits(nextL));
            const float absR=std::fabs((state_.get(0x24000818)==0?left:right)*scale);
            state_.put(age,state_.get(age)+1u);
            state_.put(allow+4u,phases[1]>=1.0f?1u:0u);state_.put(age+4u,state_.get(age+4u)+1u);
            state_.put(0x24028a04u,asBits(absR));
            const float nextR=static_cast<float>(std::fma(static_cast<double>(absR-oldR),0.005,static_cast<double>(oldR)));
            state_.put(rightA,asBits(nextR));
        }
    }
    std::array<float,4> glitch(unsigned ear,const GlitchRead& p) {
        return glitch(ear,p,[]{});
    }
    template<class AfterPrimary>
    std::array<float,4> glitch(unsigned ear,const GlitchRead& p,AfterPrimary afterPrimary) {
        std::array<float,4> result{};
        if(!tryGlitch(ear,p,afterPrimary,result))throw std::runtime_error("Glitch sample outside recorded ranges");
        return result;
    }
    template<class AfterPrimary>
    [[nodiscard]] bool tryGlitch(unsigned ear,const GlitchRead& p,AfterPrimary afterPrimary,std::array<float,4>& result) {
        assert(ear<2 && std::isfinite(p.alternate) && p.alternate>=0.0f && p.alternate<2147483520.0f);
        const auto o=ear*4u;
        const auto q=static_cast<std::int32_t>(p.alternate);
        auto next=q+1;
        if (next>static_cast<std::int32_t>(p.length)) next-=static_cast<std::int32_t>(p.length);
        const float fraction=p.alternate-static_cast<float>(q);
        const std::array<std::uint32_t,2> banks {state_.get(0x2402094c+o),state_.get(0x24020944+o)};
        std::array<std::uint32_t,2> bases{};
        std::array<float,2> primarySamples{}, alternateA{}, alternateB{};
        for (unsigned bank=0;bank<2;++bank)
            bases[bank]=0x30000000u+(ear*65534u+banks[bank])*2u;
        // The ARM reader loads both banks at each tap before advancing to the
        // next tap: primary, alternate floor, alternate ceil. Keep that order
        // explicit so the candidate's pool-access trace follows the reference.
        for (unsigned bank=0;bank<2;++bank)
            if(!signedSample(bases[bank]+p.primary*2u,primarySamples[bank]))return false;
        afterPrimary();
        for (unsigned bank=0;bank<2;++bank)
            result[bank]=primarySamples[bank]*p.baseWeight;
        for (unsigned bank=0;bank<2;++bank)
            if(!signedSample(bases[bank]+static_cast<std::uint32_t>(q)*2u,alternateA[bank]))return false;
        for (unsigned bank=0;bank<2;++bank)
            if(!signedSample(bases[bank]+static_cast<std::uint32_t>(next)*2u,alternateB[bank]))return false;
        for (unsigned bank=0;bank<2;++bank) {
            const float delta=alternateB[bank]-alternateA[bank];
            result[bank+2]=std::fma(delta,fraction,alternateA[bank])*p.alternateWeight;
        }
        // The full G caller stores its secondary fade before entering this reader.
        return true;
    }
    std::array<float,4> freeze(unsigned ear,const FreezeRead& p) {
        assert(ear<2);
        const auto o=ear*4u;
        const auto current=state_.get(0x2402096c+o),old=state_.get(0x24020964+o);
        float wa=p.factors[0],wb=p.factors[1];
        for (unsigned j=2;j<8;j+=2) {wa=wa*p.factors[j];wb=wb*p.factors[j+1];}
        const auto base=0x240008acu+ear*16385u*4u;
        return {
            std::fma(wa,freezeSample(base+(current+p.positions[0])*4u),p.accumulators[0]),
            std::fma(wb,freezeSample(base+(current+p.positions[1])*4u),p.accumulators[1]),
            std::fma(wa,freezeSample(base+(old+p.positions[0])*4u),p.accumulators[2]),
            std::fma(wb,freezeSample(base+(old+p.positions[1])*4u),p.accumulators[3])
        };
    }
    // Opt-in observers retain their own event ordering for each accepted sample.
    // In the plain callback, never turn a rejected sample into an operand.
    [[nodiscard]] [[gnu::always_inline]] bool tryFreeze(unsigned slot,unsigned ear,const FreezeRead& p,std::array<float,4>& result) {
        if constexpr (!std::is_same_v<View,GeneratedState> && !requires(View& v,std::uint32_t a,std::uint32_t& x){v.tryObservedFreezeRead(a,x);}) {
            result=freeze(ear,p);
            return true;
        } else {
            assert(ear<2);
            const auto o=ear*4u;
            const std::uint32_t offsets[]{state_.get(0x2402096c+o),state_.get(0x24020964+o)};
            float weights[]{p.factors[0],p.factors[1]};
            for(unsigned j=2;j<8;j+=2) {
                weights[0]*=p.factors[j];weights[1]*=p.factors[j+1];
            }
            const auto base=0x240008acu+ear*16385u*4u;
            for(unsigned bank=0;bank<2;++bank) {
                for(unsigned family=0;family<2;++family) {
                    const auto address=base+(offsets[bank]+p.positions[family])*4u;
                    if constexpr(requires { state_.omitSilentTerm(address,0.f,0.f,result[0]); }) {
                        const auto index=2*bank+family;
                        if(!View::contains(address,4) &&
                           state_.omitSilentTerm(address,weights[family],p.accumulators[index],result[index]))continue;
                    }
                    std::uint32_t word;
                    const bool loaded=[&]{
                        if constexpr(std::is_same_v<View,GeneratedState>) return state_.tryRead(address,word);
                        else return state_.tryObservedFreezeRead(address,word);
                    }();
                    if(!loaded) {
                        state_.noteFreezeFault(slot,ear,bank,family,address,p.positions[family],offsets[bank]);
                        return false;
                    }
                    const auto i=2*bank+family;
                    result[i]=std::fma(weights[family],asFloat(word),p.accumulators[i]);
                }
            }
            return true;
        }
    }
    std::array<float,2> mix(Engine engine,float scale=1.0f) {
        std::array<float,2> result{};
        if(engine==Engine::glitch) {
            // 4494..44ce latch both old sources and weights before either store.
            const float weightL=asFloat(state_.get(0x24020904));
            const float oldL=asFloat(state_.get(0x24029f34));
            const float weightR=asFloat(state_.get(0x24020908));
            const float oldR=asFloat(state_.get(0x24029f3c));
            const float curL=asFloat(state_.get(0x24029f30));
            const float curR=asFloat(state_.get(0x24029f38));
            result[0]=std::fma(curL-oldL,weightL,oldL)*scale;
            result[1]=std::fma(curR-oldR,weightR,oldR)*scale;
            state_.put(0x24029f7c,asBits(result[0]));
            state_.put(0x24029f80,asBits(result[1]));
        } else {
            const float oldL=asFloat(state_.get(0x24029ebc));
            const float oldR=asFloat(state_.get(0x24029ec4));
            const float curL=asFloat(state_.get(0x24029eb8));
            const float curR=asFloat(state_.get(0x24029ec0));
            const float wL=asFloat(state_.get(0x2402090c));
            const float wR=asFloat(state_.get(0x24020910));
            result[0]=std::fma(curL-oldL,wL,oldL);
            result[1]=std::fma(curR-oldR,wR,oldR);
        }
        return result;
    }
private:
    float freezeSample(std::uint32_t address) {const auto raw=state_.get(address);if constexpr(requires {state_.onFreezePoolRead(address,raw);}) state_.onFreezePoolRead(address,raw);return asFloat(raw); }
    bool signedSample(std::uint32_t address,float& out) {
        std::uint32_t q;
        if(!readPool(state_,address,q,2))return false;
        const auto sample=q<32768u?static_cast<std::int32_t>(q):static_cast<std::int32_t>(q)-65536;
        out=static_cast<float>(sample)*65536.0f;return true;
    }
    View& state_;
};
} // namespace onward
