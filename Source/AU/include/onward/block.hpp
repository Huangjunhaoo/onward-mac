#pragma once
// Original-style 32-frame callback reconstruction over explicit local state.
// PCM32-scale internal samples are normalized only at the documented wet/output
// stages. Boundary writes and idle maintenance scheduling belong to the caller.
#include "onward/glitch.hpp"
#include "onward/freeze.hpp"
#include "onward/trigger.hpp"
#include "onward/post.hpp"
#include "onward/control.hpp"
namespace onward {
template<class View> class BlockCore {
public:
    explicit BlockCore(View& state) noexcept:state_(state),glitch_(state),freeze_(state),trigger_(state),post_(state),control_(state),capture_(state),reader_(state) {}
    [[nodiscard]] bool process32(unsigned offsetWords) {
        assert(offsetWords==0 || offsetWords==64);
        if constexpr(requires{state_.partialFrames;state_.partialLevel;}) {
            const auto first=state_.partialFrames;
            state_.partialFrames=0;
            return processRange(offsetWords,first,32,state_.partialLevel);
        }
        float level=0.0f;
        return processRange(offsetWords,0,32,level);
    }
    // The caller provides the register carried across adjacent slices.
    [[nodiscard]] bool processRange(unsigned offsetWords,unsigned first,unsigned last,float& level) {
        assert((offsetWords==0||offsetWords==64)&&first<=last&&last<=32);
        for(unsigned i=first;i<last;++i) {
            if constexpr(requires {state_.onFrameBegin(i);}) state_.onFrameBegin(i);
            if(i==0)level=F(0x24020990);
            const auto input=[&](unsigned ear){
                return std::bit_cast<std::int32_t>(state_.get(0x38000000u+(offsetWords+2u*i+ear)*4u));
            };
            std::array<std::uint32_t,2> output{};
            if(!runFrame(input,level,output)) {
                if constexpr(requires{state_.noteFailedFrame(i);}) state_.noteFailedFrame(i);
                return false;
            }
            for(unsigned ear=0;ear<2;++ear) state_.put(0x38000200u+(offsetWords+2u*i+ear)*4u,output[ear]);
            if constexpr(requires {state_.onFrameEnd(i,output);}) state_.onFrameEnd(i,output);
        }
        return true;
    }
    // Preserve the standalone single-frame API outside the callback.
    std::array<std::uint32_t,2> frame(const std::array<std::int32_t,2>& pcm) {
        std::array<std::uint32_t,2> result{};
        if(!tryFrame(pcm,result)) throw std::runtime_error("Freeze sample outside recorded ranges");
        return result;
    }
    [[nodiscard]] bool tryFrame(const std::array<std::int32_t,2>& pcm,std::array<std::uint32_t,2>& output) {
        float level=F(0x24020990);
        return runFrame([&](unsigned ear){return pcm[ear];},level,output);
    }
private:
    // The callback keeps the final mix level in a register across each block.
    template<class Input> bool runFrame(Input input,float& level,std::array<std::uint32_t,2>& output) {
        constexpr float inverse=0x1p-31f,pcmScale=0x1p31f;
        const float oldF=F(0x24020998);
        const float transition=F(0x24000844),transitionSquare=transition*transition;
        float enableF=clamp(oldF+(state_.get(0x240007a6,1)?0.01f:-0.01f));
        const float oldG=F(0x24020994);
        putF(0x24020998,enableF);
        const float enableG=clamp(oldG+(state_.get(0x240007a4,1)?0.01f:-0.01f));
        const float lastR=F(0x240421f8);
        const float hpR=F(0x24042200);
        const float hpL=F(0x240421fc);
        const float targetLevel=F(0x2402098c);
        const float targetSide=F(0x240007b4);
        const float priorParameter=F(0x240007cc);
        const float targetParameter=F(0x240007c8);
        const float lastL=F(0x240421f4);
        putF(0x24020994,enableG);
        const float side=PostCore<View>::smooth(F(0x24000740),targetSide,0.003);
        float tick=F(0x24029f70);
        const float rate=F(0x2400012c);
        putF(0x24000740,side);
        putF(0x240007cc,PostCore<View>::smooth(priorParameter,targetParameter,0.003));
        const std::array<float,2> raw{static_cast<float>(input(0)),static_cast<float>(input(1))};
        putF(0x24020990,PostCore<View>::smooth(level,targetLevel,0.01));
        const std::array<float,2> last{lastL,lastR},priorHp{hpL,hpR};
        std::array<float,2> processed{},gInputs{};
        for(unsigned ear=0;ear<2;++ear) {
            const float delta=raw[ear]-last[ear];
            const float hp=static_cast<float>(std::fma(static_cast<double>(priorHp[ear]),0.999,static_cast<double>(delta)));
            putF(0x240421f4+ear*4u,raw[ear]);
            putF(0x240421fc+ear*4u,hp);
            processed[ear]=PostCore<View>::soft(hp*inverse)*pcmScale;
            gInputs[ear]=processed[ear]*enableG;
        }
        const bool rendered=tick<1.0f;
        while(tick<1.0f) {
            const std::array<float,2> previous{F(0x24029f74),F(0x24029f78)};
            std::array<float,2> args{};
            for(unsigned ear=0;ear<2;++ear) {
                args[ear]=std::fma(gInputs[ear]-previous[ear],tick,previous[ear]);
                state_.put(0x24029f84+ear*4u,state_.get(0x24029f7c+ear*4u));
            }
            observe(Engine::glitch,args);if(!glitch_.render(args))return false;reader_.mix(Engine::glitch,inverse);
            capture_.schedule(Engine::glitch);reader_.phase(Engine::glitch,0.0f,0.0f,1.0f,&tick);
        }
        if(rendered)enableF=F(0x24020998);
        const std::array<float,2> fInputs{processed[0]*enableF,processed[1]*enableF};
        const float residual=tick-1.0f,fraction=residual*rate;
        std::array<float,2> gNormal{};
        for(unsigned ear=0;ear<2;++ear) {
            const float next=F(0x24029f7c+ear*4u);
            const float previous=F(0x24029f84+ear*4u);
            gNormal[ear]=std::fma(previous-next,fraction,next);
        }
        putF(0x24029f70,residual);
        putF(0x24029f74,gInputs[0]);
        putF(0x24029f78,gInputs[1]);
        observe(Engine::freeze,fInputs);if(!freeze_.render(fInputs)) return false;
        reader_.phase(Engine::freeze,processed[0],processed[1],inverse);trigger_.process();capture_.schedule(Engine::freeze);
        const float priorShape=F(0x24029fe8);
        const float shape=PostCore<View>::smooth(priorShape,F(0x24029fe4),0.005);
        const float tG=F(0x24029fd8),blendG=tG>4.0f?1.0f:tG-3.0f;
        putF(0x24029fe8,shape);
        const float targetTexture=std::fma(shape,60.0f,3.0f),complement=1.0f-shape,curve=std::fma(complement,shape-1.0f,1.0f),targetShapeGain=1.0f/std::fma(curve,9.0f,1.0f);
        const std::array<float,2> nonG{post_.langevin(tG*gNormal[0]),post_.langevin(tG*gNormal[1])};
        const float gainG=F(0x24029fe0);
        std::array<float,2> gShaped{};
        for(unsigned ear=0;ear<2;++ear) {
            const float x=gNormal[ear],inner=std::fma(gainG,nonG[ear],-x);
            gShaped[ear]=std::fma(inner,blendG,x);
        }
        post_.hold(Engine::glitch,gShaped);
        const double firstG=static_cast<double>(F(0x24029f8c))*1.25;
        const float coefficientG=static_cast<float>(firstG*static_cast<double>(transitionSquare));
        const float heldL=F(0x240421a0);
        const float parameter=F(0x240007cc);
        const auto oldIndex=state_.get(0x240208d0),following=(oldIndex+1u)&511u;
        assert(oldIndex<512);
        const float heldR=F(0x240421a4);
        const float wetR=F(0x24029fc4);
        const float wetL=F(0x24029fc0);
        std::array<float,2> gWet{(heldL*wetL)*coefficientG,(heldR*wetR)*coefficientG};
        const auto phaseL=state_.get(0x24029ef0);
        const auto phaseR=state_.get(0x24029ef4);
        const float degree=parameter*F(0x240007d0);
        const float a=static_cast<float>(std::bit_cast<std::int32_t>(1u-state_.get(0x2400083c)));
        state_.put(0x240208d0,following);
        state_.put(0x2402a018,phaseL);
        const float b=static_cast<float>(std::bit_cast<std::int32_t>(1u-state_.get(0x24000834)));
        const auto delayedIndex=(following-state_.get(0x24029f4c))&511u;
        putF(0x20000000u+oldIndex*4u,gWet[1]);
        state_.put(0x20000800u+oldIndex*4u,phaseR);
        gWet[1]=transitionSquare*F(0x20000000u+delayedIndex*4u);
        const float rightPhase=F(0x20000800u+delayedIndex*4u);
        putF(0x2402a01c,rightPhase);
        const float baseG=(std::fma(-a,parameter,2.0f)*std::fma(-a,parameter,1.0f))*0.5f;
        const float baseF=(std::fma(-parameter,b,2.0f)*std::fma(-parameter,b,1.0f))*0.5f;
        std::array<float,2> fHandoff{};
        float tF=0.0f;
        for(unsigned ear=0;ear<2;++ear) {
            const auto o=ear*4u;
            const float duck=phaseDuck(ear,ear==0?asFloat(phaseL):rightPhase,baseG);
            const float oldEnv=F(0x24000848+o);
            const float env=PostCore<View>::smooth(oldEnv,F(0x24028a00+o),0.0002);
            putF(0x24029ee8u+o,duck);
            const float y=degree*env,candidate=1.0f-y,factor=baseF>=candidate?baseF:y>0.0f?candidate:1.0f;
            if(ear==1) {
                fHandoff=reader_.mix(Engine::freeze);
                tF=F(0x24029fd4);
            }
            putF(0x24000848+o,env);
            putF(0x24029ed8+o,factor);
        }
        const float blendF=tF>4.0f?1.0f:tF-3.0f,scale=tF*inverse;
        const std::array<float,2> nonF{post_.langevin(scale*fHandoff[0]),post_.langevin(scale*fHandoff[1])};
        const float amount=F(0x24029fdc)*3.0f;
        std::array<float,2> fShaped{};
        for(unsigned ear=0;ear<2;++ear) {
            const float x=scale*fHandoff[ear],inner=std::fma(nonF[ear],amount,-x);
            fShaped[ear]=std::fma(inner,blendF,x);
        }
        post_.hold(Engine::freeze,fShaped);
        const double firstF=static_cast<double>(F(0x24029ed0))*0.6;
        const float coefficientF=static_cast<float>(firstF*static_cast<double>(transitionSquare));
        const float heldFR=F(0x240421cc);
        const float heldFL=F(0x240421c8);
        const float duckL=F(0x24029ee8);
        const float duckR=F(0x24029eec);
        std::array<float,2> fWet{((heldFL*duckL)*F(0x24029fc8))*coefficientF,((heldFR*duckR)*F(0x24029fcc))*coefficientF};
        if constexpr(requires {state_.trimFreeze(fWet);})state_.trimFreeze(fWet);
        // 5088 jumps directly to the route comparison with the committed value.
        std::uint32_t route=0;
        if(!control_.tick(&route))route=state_.get(0x240007e0);
        std::array<float,2> postInput{},parallel{};
        if(route==1) {putF(0x24029fd8,targetTexture);putF(0x24029fe0,targetShapeGain);putF(0x24029fdc,1.0f);putF(0x24029fd4,3.0f);postInput=gWet;parallel=fWet;}
        else if(route==2) {for(unsigned ear=0;ear<2;++ear) postInput[ear]=gWet[ear]+fWet[ear];putF(0x24029fd4,targetTexture);putF(0x24029fd8,targetTexture);putF(0x24029fdc,targetShapeGain);putF(0x24029fe0,targetShapeGain);}
        else if(route==3) {postInput=fWet;parallel=gWet;putF(0x24029fe0,1.0f);putF(0x24029fd4,targetTexture);putF(0x24029fdc,targetShapeGain);putF(0x24029fd8,3.0f);}
        post_.post(postInput);
        const float outRight=F(0x24042170);
        const float outLeft=F(0x2404216c);
        level=F(0x24020990);
        const float scalar=(F(0x24000094)*pcmScale)*transitionSquare;
        for(unsigned ear=0;ear<2;++ear) {const float x=(parallel[ear]+(ear?outRight:outLeft))*level,y=(scalar*F(0x24029ed8u+ear*4u))*PostCore<View>::soft(x);assert(std::isfinite(y) && static_cast<double>(y)>=-2147483648.0 && static_cast<double>(y)<2147483648.0);output[ear]=static_cast<std::uint32_t>(static_cast<std::int32_t>(y));}
        return true;
    }
private:
    static float clamp(float x) noexcept {return x<=0.0f?0.0f:x>=1.0f?1.0f:x;}
    void observe(Engine engine,const std::array<float,2>& args) {if constexpr(requires {state_.onRenderCall(engine,args);}) state_.onRenderCall(engine,args);}
    float phaseDuck(unsigned ear,float primary,float base) {
        const auto o=ear*4u,address=0x24029ee0u+o,flag=0x2402a00cu+ear;float x=0.0f;bool falling;
        if(ear)x=F(address);
        if(primary==1.0f) {state_.put(flag,1,1);falling=true;} else falling=state_.get(flag,1)!=0;
        // 4edc/4ede latch the left flag and envelope. An already active
        // release re-enters 49be, which reloads the same envelope.
        if(!ear && primary!=1.0f)x=F(address);
        if(!ear && falling)x=F(address);
        if(falling) {
            x=static_cast<float>(static_cast<double>(x)-0.001);
            if(x<0.0f) {state_.put(address,0);const auto length=state_.get(0x24029f28u+o);const float n=static_cast<float>(std::bit_cast<std::int32_t>(length)),den=ear==0?(n-primary)+1.0f:(n+1.0f)-primary;putF(0x2402a010u+o,1.0f/den);state_.put(flag,0,1);return base;}
        } else {x=x+F(0x2402a010u+o);if(x>1.0f) {putF(address,1.0f);return 1.0f;}}
        putF(address,x);const float complement=1.0f-x,square=complement*complement,curve=std::fma(-complement,square,1.0f);return std::fma(curve,1.0f-base,base);
    }
    float F(std::uint32_t a) {return asFloat(state_.get(a));}
    void putF(std::uint32_t a,float x) {state_.put(a,asBits(x));}
    View& state_;
    GlitchCore<View> glitch_;FreezeCore<View> freeze_;TriggerCore<View> trigger_;PostCore<View> post_;ControlCore<View> control_;CaptureCore<View> capture_;ReaderCore<View> reader_;
};
} // namespace onward
