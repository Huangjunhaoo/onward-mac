#pragma once
// Six G/F shared-RNG consumers. Full render timing, zero-bin hit detection and
// retries belong to their callers. All state is per View, including RNG state.
#include "onward/random.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <span>
namespace onward {
struct SpeedLabels {const char* side;const char* extent;const char* octave;};
inline constexpr SpeedLabels directSpeed {"speed.side","speed.extent","speed.octave_override"};
inline constexpr SpeedLabels glitchSpeed {"G.speed.side","G.speed.extent","G.speed.octave_override"};
inline constexpr SpeedLabels primarySpeed {"F.primary.speed.side","F.primary.speed.extent","F.primary.speed.octave_override"};
inline constexpr SpeedLabels secondarySpeed {"F.secondary.speed.side","F.secondary.speed.extent","F.secondary.speed.octave_override"};
template<class View> class ConsumerCore {
public:
    explicit ConsumerCore(View& state) noexcept : state_(state),random_(state) {}
    float condition(float x,const char* purpose="condition.shape") {
        const float u=random_.next(purpose);
        const double half=static_cast<double>(x)*0.5;
        const double halfscale=half+0.5;
        const float complement=1.0f-u;
        const float square=complement*complement;
        const float shape=1.0f-square;
        const double product=halfscale*static_cast<double>(shape);
        return static_cast<float>(1.0-product);
    }
    float speed(Engine engine,const SpeedLabels& labels=directSpeed) {
        unsigned index=random_.next(labels.side)<0.5f?0u:1u;
        const float extentDraw=random_.next(labels.extent);
        const float extent=extentDraw*F(0x24000734);
        if(extent>0.25f) {
            index+=2;
            if(engine==Engine::freeze && index==3) {
                const float prior=F(0x24029eb4);
                putF(0x24029eb4,prior+prior);
            }
        }
        const float octave=F(engine==Engine::freeze?0x2400087c:0x24000878);
        if(static_cast<double>(octave)>0.9) {
            if(random_.next(labels.octave)>0.5f) index=4;
        }
        return F((engine==Engine::freeze?0x24000034u:0x2400004cu)+index*4u);
    }
    void glitchEvent(unsigned ear) {
        assert(ear<2);const auto o=ear*4u;
        float u=random_.next("G.condition.gate"),prob=F(0x24000858),coefficient=1.0f;
        if(u<prob && F(0x24029fc0+o)!=0.0f) {
            u=random_.next("G.condition.index");
            const float expanded=(prob+1.0f)*2.0f;
            const auto index=positiveTrunc(expanded*u);
            coefficient=F(0x24000104u+index*4u);
        }
        putF(0x24000064+o,coefficient);
        u=random_.next("G.timing.gate");float timing=1.0f;
        if(u<F(0x24000850)) {
            const float amount=F(0x24000734);
            state_.put(0x24000880+o,0);state_.put(0x24000890+o,0);
            const float square=amount*amount;
            const float extent=square*3.0f;
            const float numeratorDraw=random_.next("G.timing.numerator");
            const float numerator=std::fma(numeratorDraw,extent,1.0f);
            const float denominatorDraw=random_.next("G.timing.denominator");
            const float denominator=std::fma(denominatorDraw,5.0f,1.0f);
            timing=numerator/denominator;
        } else putF(0x24000890+o,1.0f);
        putF(0x2400006c+o,timing);
        u=random_.next("G.attenuation.gate");prob=F(0x24000860);
        const float attenuation=u<prob?condition(prob,"G.attenuation.shape"):1.0f;
        putF(0x24000074+o,attenuation);
        u=random_.next("G.direction.gate");float direction;
        if(u<F(0x2400085c)) direction=random_.next("G.direction.value")>0.5f?1.0f:0.0f;
        else direction=static_cast<float>(signedWord(state_.get(0x24000824)));
        putF(0x24000898+o,direction);
        u=random_.next("G.speed.gate");prob=F(0x24000854);
        if(u>=prob) {
            state_.put(0x240008a0+o,0);state_.put(0x2400007c+o,state_.get(0x24000874));
            state_.put(0x24000084+o,0x3f7ff972);return;
        }
        float rate=speed(Engine::glitch,glitchSpeed);putF(0x2400007c+o,rate);
        u=random_.next("G.speed.step");
        if(static_cast<double>(F(0x24000878))>0.9) {
            if(random_.next("G.speed.rate_override")>0.5f) {rate=1.0f;putF(0x2400007c+o,rate);}
        }
        // The step uses a second probability sample after the optional override.
        prob=F(0x24000854);
        const double ud=u,pd=prob,complement=static_cast<double>(1.0f-prob);
        const double square=ud*ud,curved=square*0.1,base=pd*0.001;
        const double blend=std::fma(complement,curved,base);
        const float step=static_cast<float>(std::fma(ud,blend,0.0005));
        const float mode=static_cast<float>(signedWord(state_.get(0x2400082c)+1u));
        putF(0x240008a0+o,1.0f);putF(0x24000084+o,mode*step);
        if(rate<1.0f) state_.put(0x240008a8+ear,1,1);
    }
    void primary(unsigned slot,unsigned ear) {
        assert(slot<50 && ear<2);const auto o=ear*4u,index=ear*50u+slot;
        if(slot==0) {
            float u=random_.next("F.primary.length.gate"),prob=F(0x2400086c),length;
            if(u<prob) {
                const double draw=random_.next("F.primary.length.value");
                const double scale=std::fma(static_cast<double>(prob),-0.8,1.0);
                const double extent=static_cast<double>(signedWord(state_.get(0x24029ec8)))*scale;
                length=static_cast<float>(std::fma(extent,draw,200.0));
            } else length=static_cast<float>(signedWord(state_.get(0x24029ec8)));
            putF(0x24028d68+o,length);
            u=random_.next("F.primary.rate.gate");prob=F(0x24000870);
            const float rate=u<prob?condition(prob,"F.primary.rate.shape"):1.0f;
            putF(0x240000f8+o,rate);
        }
        const auto period=positiveTrunc(F(0x24028d60+o));
        const float initialPosition=F(0x24029eb0)*static_cast<float>(period);
        state_.put(0x24028bd0u+index*4u,period);
        putF(0x24029540u+index*4u,initialPosition);
        putF(0x24028f00u+index*4u,1.0f/static_cast<float>(period+1u));
        const float conditionDraw=random_.next("F.primary.condition.gate");
        putF(0x24029b80u+index*4u,conditionDraw>=F(0x24000868)?1.0f:0.0f);
        const float speedDraw=random_.next("F.primary.speed.gate"),prob=F(0x24000864);
        const float rate=speedDraw<prob?speed(Engine::freeze,primarySpeed):1.0f;
        const bool linked=state_.get(0x24000820)==1;
        putF(0x240299f0u+index*4u,rate);
        if(linked) {
            const auto left=slot*4u,right=(slot+50u)*4u;
            const auto mirror=[&](std::uint32_t base){state_.put(base+right,state_.get(base+left));};
            mirror(0x24028f00);mirror(0x24029860);
            // The left period and position are both read before either right write.
            const auto leftPeriod=state_.get(0x24028bd0u+left);
            const auto leftPosition=state_.get(0x24029540u+left);
            state_.put(0x24028bd0u+right,leftPeriod);
            state_.put(0x24029540u+right,leftPosition);
            mirror(0x24029b80);mirror(0x240299f0);
            state_.put(0x240000fc,state_.get(0x240000f8));
        }
    }
    void secondary(unsigned slot,unsigned ear,float incoming) {
        assert(slot<50 && ear<2);const auto index=ear*50u+slot;
        const float draw=random_.next("F.secondary.speed.gate"),prob=F(0x24000864);
        const float rate=draw<prob?speed(Engine::freeze,secondarySpeed):incoming;
        const auto period=state_.get(0x24028bd0u+index*4u);assert(signedWord(period)>=0);
        putF(0x24029860u+index*4u,rate);
        const float position=static_cast<float>(signedWord(period))*F(0x24029eb0);
        const auto conditionWord=state_.get(0x24029b80u+index*4u);
        putF(0x240296d0u+index*4u,position);
        state_.put(0x24029d10u+index*4u,conditionWord);
        const bool linked=state_.get(0x24000820)==1;
        putF(0x24029090u+index*4u,1.0f/static_cast<float>(signedWord(period+1u)));
        state_.put(0x24028d70u+index*4u,period);
        if(linked) state_.put(0x24029860u+(slot+50u)*4u,state_.get(0x24029860u+slot*4u));
    }
    // Caller supplies immutable reset words; this is the202-word copy operation,
    // not a whole boot implementation or embedded firmware image.
    void copyInitial(std::span<const std::uint32_t,202> words) {
        for(unsigned i=0;i<202;++i) state_.put(0x24000000u+i*4u,words[i]);
    }
private:
    static std::int32_t signedWord(std::uint32_t word) noexcept {return std::bit_cast<std::int32_t>(word);}
    static std::uint32_t positiveTrunc(float value) {
        assert(std::isfinite(value) && static_cast<double>(value)>=0.0 && static_cast<double>(value)<2147483648.0);
        return static_cast<std::uint32_t>(static_cast<std::int32_t>(value));
    }
    float F(std::uint32_t address) {return asFloat(state_.get(address));}
    void putF(std::uint32_t address,float value) {state_.put(address,asBits(value));}
    View& state_;
    RandomCore<View> random_;
};
} // namespace onward
