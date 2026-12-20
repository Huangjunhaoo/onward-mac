#pragma once
#include "onward/capture.hpp"
#include <cassert>
#include <cmath>
namespace onward {
template<class View> class TriggerCore {
public:
    explicit TriggerCore(View& state) noexcept : state_(state),capture_(state) {}
    void process() {
        Word index=0;
        for (unsigned ear=0;ear<2;++ear) {
            const Kind event=detect(ear,index);
            if (event!=Kind::none) index=automatic(ear,event);
        }
        Word g=state_.get(0x240007a4,1);
        state_.put(0x240289f4,(index+1u)&4095u);
        Word edge=0;
        if (changed(g,0x240421d4,0x240007a8,edge)) {
            if (oldEnough(0)) {
                capture_.request(Engine::glitch,2);
                g=state_.get(0x240007a4,1);
            }
            edge=state_.get(0x240007a8,1);
        }
        Word f=state_.get(0x240007a6,1);
        state_.put(0x240421d4,g);
        state_.put(0x240421d8,edge);
        if (changed(f,0x240421dc,0x240007a9,edge)) {
            if (state_.get(0x240209c4)==0) {
                capture_.request(Engine::freeze,2);
                f=state_.get(0x240007a6,1);
            }
            edge=state_.get(0x240007a9,1);
        }
        state_.put(0x240421dc,f);
        state_.put(0x240421e0,edge);
    }
private:
    using Word=std::uint32_t;
    enum class Kind {none,rising,amplitude};
    static std::int32_t signedWord(Word x) noexcept {return std::bit_cast<std::int32_t>(x);}
    bool changed(Word enable,Word history,Word address,Word& edge) {
        if (enable!=0 && state_.get(history)!=1) return true;
        const auto previous=state_.get(history+4u);
        edge=state_.get(address,1);
        return previous!=edge;
    }
    bool oldEnough(Word o) {
        const auto age=signedWord(state_.get(0x2400009c+o));
        return age>signedWord(state_.get(0x24029f5c+o));
    }
    float F(Word a) {return asFloat(state_.get(a));}
    void putF(Word a,float x) {state_.put(a,asBits(x));}
    Kind detect(unsigned ear,Word& index) {
        const auto o=ear*4u;
        const float old=F(0x240421e4+o);
        const float env=F(0x240289f8+o);
        const float delta=env-old;
        const float smoothed=static_cast<float>(std::fma(static_cast<double>(delta),0.05,static_cast<double>(old)));
        float base,factor;
        Word timer;
        // Left fetches the ring head. Right inherits it or the reload after a left event.
        if (ear==0) index=state_.get(0x240289f4);
        else base=F(0x2400013c+o);
        assert(index<4096);
        const float added=env+F(0x240289ec+o);
        if (ear==0) timer=state_.get(0x240000a4)+1u;
        else factor=F(0x240209b4);
        const bool enabled=state_.get(0x240007e8)==1;
        if (ear==0) {
            state_.put(0x240000a4,timer);
            base=F(0x2400013c);
        }
        putF(0x240421e4+o,smoothed);
        const auto ring=0x240209ecu+(ear*4096u+index)*4u;
        const float total=added-F(ring);
        putF(ring,env);
        putF(0x240289ec+o,total);
        float mean=total*(1.0f/4096.0f);
        if (static_cast<double>(mean)<0.001) mean=0.001f;
        if (ear==0) factor=F(0x240209b4);
        putF(0x240421ec+o,mean);
        assert(std::isfinite(base) && base>0.0f);
        const float difference=smoothed-base,ratio=difference/base;
        if (ear==1) {
            timer=state_.get(0x240000a4+o)+1u;
            state_.put(0x240000a4+o,timer);
        }
        Kind kind=Kind::none;
        if (ratio>0.0f && signedWord(timer)>signedWord(state_.get(0x24029f54)<<1u)) {
            if (enabled) kind=Kind::rising;
        } else if (enabled && factor*mean<env) kind=Kind::amplitude;
        if (kind!=Kind::none) {
            putF(0x2400013c+o,smoothed);
        }
        return kind;
    }
    Word automatic(unsigned ear,Kind kind) {
        const auto o=ear*4u;
        bool eligible;
        if (ear==0) {
            const auto limit=signedWord(state_.get(0x24029f5c));
            state_.put(0x240000a4,0);
            eligible=limit<signedWord(state_.get(0x2400009c));
        } else {
            state_.put(0x240000a4+o,0);
            eligible=oldEnough(o);
        }
        if (eligible && state_.get(0x240209bc+o)==0 && state_.get(0x240007a5,1)==0 && state_.get(0x240007a4,1)!=0)
            capture_.request(Engine::glitch,state_.get(0x24000818)==0?2u:ear);
        if (state_.get(0x240209c4+o)==0 && state_.get(0x240007a7,1)==0 && state_.get(0x240007a6,1)!=0) {
            state_.put(0x240000b4+o,kind==Kind::amplitude?2u:1u);
            const bool linked=state_.get(0x24000818)==0;
            capture_.request(Engine::freeze,linked?2u:ear);
            if (linked) {
                const auto passes=state_.get(0x240000b4);
                const auto index=state_.get(0x240289f4);
                state_.put(0x240000b8,passes);
                return index;
            }
        }
        return state_.get(0x240289f4);
    }
    View& state_;
    CaptureCore<View> capture_;
};
} // namespace onward

