#pragma once
// Finite RNE post/hold/nonlinear paths. Special values and exp overflow are
// deliberately outside this reconstructed, separately validated contract.
#include "onward/capture.hpp"
#include <cassert>
#include <cmath>
namespace onward {
template<class View> class PostCore {
public:
    explicit PostCore(View& state) noexcept:state_(state) {}
    static float smooth(float old,float target,double k) {
        const float delta=target-old;return static_cast<float>(std::fma(static_cast<double>(delta),k,static_cast<double>(old)));
    }
    static float soft(float x) {const float square=x*x;return ((square+27.0f)*x)/std::fma(square,9.0f,27.0f);}
    static float expm1(float x) {
        const auto bits=asBits(x),a=bits&0x7fffffffu;const bool negative=(bits&0x80000000u)!=0;assert(a<0x7f800000u);
        if(a>0x4195b843u) {if(negative) return -1.0f;assert(a<=0x42b17217u);}
        float z,correction;std::int32_t k;
        if(a>0x3eb17218u) {
            float hi,lo;
            if(a<=0x3f851591u) {hi=negative?x+asFloat(0x3f317180):x-asFloat(0x3f317180);lo=asFloat(negative?0xb717f7d1:0x3717f7d1);k=negative?-1:1;}
            else {k=static_cast<std::int32_t>(x*asFloat(0x3fb8aa3b)+(negative?-0.5f:0.5f));const float fk=static_cast<float>(k);hi=std::fma(-fk,asFloat(0x3f317180),x);lo=fk*asFloat(0x3717f7d1);}
            z=hi-lo;correction=(hi-z)-lo;
        } else if(a<0x33000000u) return x;
        else {z=x;correction=0.0f;k=0;}
        const float half=z*0.5f,square=z*half;
        float p=std::fma(square,asFloat(0xb457edbb),asFloat(0x36867e54));
        for(auto literal:std::array<std::uint32_t,3>{0xb8a670cd,0x3ad00d01,0xbd088889}) p=std::fma(p,square,asFloat(literal));
        const float r=std::fma(p,square,1.0f),t=std::fma(-half,r,3.0f),den=std::fma(-z,t,6.0f);
        float error=((r-t)/den)*square;
        if(k==0) return z-std::fma(z,error,-square);
        error=error-correction;error=std::fma(error,z,-correction)-square;
        if(k==-1) return std::fma(z-error,0.5f,-0.5f);
        if(k==1) return z>=-0.25f?std::fma(z-error,2.0f,1.0f):(error-(z+0.5f))*(-2.0f);
        const auto shift=static_cast<std::uint32_t>(k)*0x800000u;
        if(static_cast<std::uint32_t>(k+1)>57u) {const float y=1.0f-(error-z);return asFloat(asBits(y)+shift)-1.0f;}
        if(k<=22) {const auto constant=0x3f800000u-(0x1000000u>>static_cast<unsigned>(k));return asFloat(asBits(asFloat(constant)-(error-z))+shift);}
        const float small=asFloat(static_cast<std::uint32_t>(127-k)<<23u);return asFloat(asBits((z-(error+small))+1.0f)+shift);
    }
    float nonlinear(float x) {
        const auto bits=asBits(x),a=bits&0x7fffffffu;assert(a<0x7f800000u);
        float y;
        if(a>0x41afffffu) {
            const float one=F(0x24000324);
            y=one-F(0x2400031c);
        } else if(a<0x24000000u) {
            return (F(0x24000324)+x)*x;
        } else if(a>=0x3f800000u) {
            const float q=expm1(asFloat(a)*F(0x24000320));
            const float one=F(0x24000324);
            const float numerator=F(0x24000320);
            const float offset=F(0x24000320);
            y=one-numerator/(offset+q);
        } else {
            const float q=expm1(-(F(0x24000320)*asFloat(a)));
            y=(-q)/(F(0x24000320)+q);
        }
        return asFloat(asBits(y)^(bits&0x80000000u));
    }
    float langevin(float x) {return static_cast<double>(std::fabs(x))<=0.001?nonlinear(x*asFloat(0x3eaaaaab)):1.0f/nonlinear(x)-1.0f/x;}
    void hold(Engine engine,const std::array<float,2>& inputs) {
        const auto base=engine==Engine::glitch?0x24042180u:0x240421a8u,rate=engine==Engine::glitch?0x24029fecu:0x24029ffcu;
        // Both published outputs use the pair latched before either channel is updated.
        const float oldLeft=F(base);
        const float leftPhase=oldLeft+F(rate);
        const std::array<std::uint32_t,2> previous{state_.get(base+0x10),state_.get(base+0x14)};
        const auto sample=[&](unsigned offset,float phase,float saved,float input) {
            if(!(phase>=1.0f)) return saved;
            putF(base+8u+offset,input);
            state_.put(base+offset,0);
            return std::fma(input-saved,-0.5f,input);
        };
        putF(base,leftPhase);
        const float left=sample(0,leftPhase,F(base+8u),inputs[0]);
        const float oldRight=F(base+4u);
        const float rightPhase=oldRight+F(rate+4u);
        putF(base+0x10u,left);
        putF(base+0x18u,inputs[0]);
        const float savedRight=F(base+12u);
        putF(base+4u,rightPhase);
        const float right=sample(4u,rightPhase,savedRight,inputs[1]);
        putF(base+0x14u,right);
        putF(base+0x1cu,inputs[1]);
        state_.put(base+0x20u,previous[0]);
        state_.put(base+0x24u,previous[1]);
    }
    void post(const std::array<float,2>& inputs) {
        // The original reads the oscillator inputs and routing flag before publishing state.
        const float oldPitch=F(0x24029f68);
        const float pitch=smooth(oldPitch,F(0x24029f6c),0.001);
        const float oldFreq=F(0x2404217c);
        const float previousVelocity=F(0x24000138);
        const float freq=smooth(oldFreq,F(0x24000100),0.001);
        const float x=std::fma(freq,previousVelocity,F(0x24042178));
        const auto sameOffset=state_.get(0x24000820)==1;
        const float velocity=std::fma(-freq,x,previousVelocity);
        putF(0x24029f68,pitch);putF(0x2404217c,freq);
        putF(0x24042178,x);putF(0x24000138,velocity);
        const double base=static_cast<double>(pitch)*0.05,leftPart=static_cast<double>(x)*base;
        const float left=static_cast<float>(base+leftPart);
        const double rightPart=static_cast<double>(velocity)*base;const float right=sameOffset?left:static_cast<float>(base+rightPart);
        const float oldBlend=F(0x240007ac);
        const float blend=smooth(oldBlend,F(0x24000780),0.001);
        const float distance=static_cast<float>(std::fabs(static_cast<double>(blend)-0.5)*2.0);
        const auto index=state_.get(0x24042174);assert(index<4096);
        putF(0x2403a054u+index*4u,inputs[0]);putF(0x240007ac,blend);
        const auto following=(index+1u)&4095u;state_.put(0x24042174,following);
        putF(0x2403a054u+(index+0x1013u)*4u,inputs[1]);
        float direct{};
        std::array<float,2> delayed{};const std::array<float,2> offsets{left,right};
        for(unsigned ear=0;ear<2;++ear) {
            const float d=std::fma(offsets[ear],4075.0f,20.0f);assert(std::isfinite(d) && d>-2147483648.0f && static_cast<double>(d)<2147483648.0);
            const auto integer=static_cast<std::int32_t>(d);const auto ix=(following-static_cast<std::uint32_t>(integer))&4095u;
            const float fraction=d-static_cast<float>(integer),a=F(0x2403a054u+(ix+ear*0x1013u)*4u);
            if(ear==0) direct=F(0x240007f8);
            const float b=F(0x2403a054u+(((ix+1u)&4095u)+ear*0x1013u)*4u);
            delayed[ear]=std::fma(a-b,fraction,b);
        }
        const float doubled=blend+blend;const double square=static_cast<double>(doubled)*static_cast<double>(doubled);
        const float fast=blend>0.5f?1.0f:static_cast<float>(std::fma(square,0.8,0.2));const float delta=doubled-1.0f;
        const double slowSquare=static_cast<double>(delta)*static_cast<double>(delta);const float slow=blend<0.5f?0.0f:static_cast<float>(slowSquare*0.5);
        // Keep the stereo tap order, including old values fetched after the first stores.
        std::array<std::array<float,8>,2> old{},next{};
        const auto address=[](unsigned ear,unsigned tap) {return 0x240420ecu+ear*0x40u+tap*4u;};
        const auto load=[&](unsigned ear,unsigned tap) {old[ear][tap]=F(address(ear,tap));};
        const auto store=[&](unsigned ear,unsigned tap) {putF(address(ear,tap),next[ear][tap]);};
        for(unsigned tap : {0u,2u,1u,4u,3u}) {load(0,tap);load(1,tap);}
        load(0,5);
        for(unsigned ear=0;ear<2;++ear) {
            const auto& prev=old[ear];auto& out=next[ear];
            const float contribution=(inputs[ear]-delayed[ear])*direct;
            out[0]=std::fma((delayed[ear]-prev[0])+contribution,fast,prev[0]);
            out[2]=std::fma(out[0]-prev[2],fast,prev[2]);
            out[1]=std::fma(out[0]-prev[1],fast,prev[1]);
        }
        store(0,0);store(1,0);load(1,5);
        store(0,2);store(1,2);store(0,1);
        load(0,6);load(1,7);store(1,1);load(0,7);load(1,6);
        for(unsigned ear=0;ear<2;++ear) {
            const auto& prev=old[ear];auto& out=next[ear];
            out[4]=std::fma(out[2]-prev[4],slow,prev[4]);
            out[3]=std::fma(out[2]-prev[3],fast,prev[3]);
            out[6]=std::fma(out[4]-prev[6],slow,prev[6]);
            out[5]=std::fma(out[4]-prev[5],slow,prev[5]);
            out[7]=std::fma(out[6]-prev[7],slow,prev[7]);
        }
        store(0,4);store(1,4);store(0,3);store(1,3);store(0,6);store(1,6);
        store(0,5);store(1,5);store(1,7);store(0,7);
        const float gain=(distance+1.0f)*F(0x240007fc);
        for(unsigned ear=0;ear<2;++ear) putF(0x2404216cu+ear*4u,(next[ear][2]-next[ear][6])*gain);
    }
private:
    float F(std::uint32_t a) {return asFloat(state_.get(a));}
    void putF(std::uint32_t a,float x) {state_.put(a,asBits(x));}
    View& state_;
};
} // namespace onward



