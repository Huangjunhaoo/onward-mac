#pragma once
#include "FreezeRead.hpp"

namespace onward::freeze {
using Stereo=std::array<float,2>;
#include "FreezeEffects.hpp"
#include "FreezeSidechain.hpp"
constexpr double internalRate=31250.;
// Causal, precomputed polyphase FIR for the host/internal-rate bridge.
struct Converter {
    static constexpr int taps=32, phases=256;
    std::array<std::array<float,taps>,phases+1> table{};
    std::array<Stereo,taps> ring{};
    int head=0;
    void prepare(double from,double to) {
        double cutoff=.94*std::min(1.,to/from);
        constexpr double pi=3.14159265358979323846;
        for(int p=0;p<=phases;++p) {
            double sum=0;
            for(int k=0;k<taps;++k) {
                double x=k-15.-double(p)/phases;
                double win=.42-.5*std::cos(2*pi*k/(taps-1))+.08*std::cos(4*pi*k/(taps-1));
                double sinc=std::abs(x)<1e-10 ? cutoff : std::sin(pi*cutoff*x)/(pi*x);
                table[p][k]=float(win*sinc); sum+=table[p][k];
            }
            for(auto& v:table[p]) v=float(v/sum);
        }
    }
    void push(Stereo pair) { head=(head+1)%taps; ring[head]=pair; }
    Stereo read(double delay) const {
        const auto& coeff=table[std::clamp(int(delay*phases+.5),0,phases)];
        Stereo sum{};
        for(int k=0;k<taps;++k) {
            const auto& s=ring[(head+taps-k)%taps];
            for(int ear=0;ear<2;++ear) sum[ear]+=s[ear]*coeff[k];
        }
        return sum;
    }
};


// 0x08003690. The two paths share the saved level and age. Both are
// updated on a recognized event, even if the recorder is currently busy.
struct AttackDetector {
    Stereo level{}, follower{}, baseline{1.f,1.f};
    std::array<int,2> age{65534,65534};
    std::array<Stereo,4096> history{};
    Stereo sum{};
    int pos=0;
    int tick(Stereo input, float multiplier, int period, bool automatic) {
        int passes=0;
        for(int ear=0;ear<2;++ear) {
            level[ear]=float(std::fma(double(std::abs(input[ear])-level[ear]),.005,double(level[ear])));
            follower[ear]=float(std::fma(double(level[ear]-follower[ear]),.05,double(follower[ear])));
            sum[ear]=(sum[ear]+level[ear])-history[pos][ear];
            history[pos][ear]=level[ear];
            const float mean=std::max(.001f,sum[ear]*(1.f/4096));
            // Age only has to distinguish values above twice the largest D.
            age[ear]=std::min(age[ear]+1,65535);
            // For a nonnegative baseline this is the ordered test
            // (follower-baseline)/baseline > 0, including a zero baseline.
            const bool relativeRise=follower[ear]>baseline[ear] && age[ear]>2*period;
            // Preserve the tested sensitivity of the Standalone input. The
            // raw firmware uses level here; that tap opens on the quiet first
            // pick of fixed-pick-A with this host input scale.
            const bool aboveMean=follower[ear]>mean*multiplier;
            if(automatic && (relativeRise || aboveMean)) {
                baseline[ear]=follower[ear];
                age[ear]=0;
                // Linked requests are visited left then right. A relative
                // rise takes priority over the mean test in each channel.
                passes=relativeRise ? 1 : 2;
            }
        }
        pos=(pos+1)%4096;
        return passes;
    }
};

struct Controls {
    float octave=.5f, error=0.f, speedChance=0.f, condition=0.f;
    float textureRate=1.f, drive=0.f, eq=.5f, timingChance=0.f,rateChance=0.f;
    int animate=1;
    std::array<double,2> sidePeriod{8192,8192};
    float sideDepth=0;
    float triggerMultiplier=1.94f, fadeStep=.005f;
    int period=8192, sustainCycles=10000;
    bool enabled=false, manual=false, held=false;
    bool cleanGlitchClock=false, spread=true, effectsAssigned=true;
};

struct Capture {
    static constexpr int capacity=8192;
    std::array<std::array<FreezeBank,2>,2> bank{};
    std::array<int,2> written{};
    std::array<int,2> validEnd{};
    int active=0;
    bool recording=false, requested=false;
    float writeGain=1.f, writeWindow=0.f, handoff=1.f, gain=0.f, fadeStep=.005f;
    unsigned takes=0;
    int targetPasses=2, passesLeft=0;
    int sustainAge=0;
    float cyclePhase=0.f;
    bool sustained=false;
    float inputMix=1.f;
    void request(bool explicitGrab,int autoPasses=0) {
        if(recording) return;
        if(!explicitGrab && autoPasses==0) return;
        if(autoPasses) targetPasses=autoPasses;
        requested=true;
        sustainAge=0;
    }
    void advance(Stereo in,const Controls& c) {
        if(requested && !recording && handoff>=1.f) {
            writeGain=float(double(writeGain)-.004);
            if(writeGain<0.f) {
                active=1-active; written[active]=0;
                recording=true; requested=false; writeGain=writeWindow=handoff=0;
                inputMix=c.held ? 1.f : 0.f;
                passesLeft=targetPasses;
                sustained=true; sustainAge=0; ++takes;
            }
        } else writeGain=std::min(1.f,float(double(writeGain)+.004));
        if(recording) {
            int& count=written[active];
            // 0x0800299c..29b4 and 0x08002a0c..2a6a. The next cell is
            // prefetched by the pedal. Within a pass this equals its stored value.
            const float weight=writeGain*writeWindow;
            for(int ear=0;ear<2;++ear) {
                float& cell=bank[active][ear][count];
                const float retained=count<validEnd[active] ? cell : 0.f;
                cell=std::fma(weight,std::fma(in[ear],inputMix,-retained),retained);
            }
            inputMix=std::min(1.f,inputMix+1.f/capacity);
            ++count;
            validEnd[active]=std::max(validEnd[active],count);
            writeWindow=std::min(1.f,float(double(writeWindow)+(count<capacity-402 ? .0025 : -.0025)));
            if(writeWindow<0.f) {
                writeWindow=0.f;
                if(--passesLeft>0) count=0;
                else recording=false;
            }
        }
        fadeStep=c.fadeStep;
        handoff=std::min(1.f,handoff+fadeStep);
        // 0x0800230a..2374 counts completed cycles while the bank and
        // handoff are active. HOLD keeps the age at zero.
        cyclePhase+=1.f/c.period;
        if(cyclePhase>=1.f) {
            cyclePhase=0.f;
            if(sustained && handoff>=1.f && c.sustainCycles<=100 && !c.held)
                sustained=++sustainAge<c.sustainCycles;
        }
        if(c.held) sustainAge=0;
        // The bank-switch routine sets its activity flag, not the audible
        // gain (0x24029fc8). 0x08003326..336a slews that gain from its
        // current value on every frame, including the first frame of a grab.
        gain=(sustained || c.held) ? std::min(1.f,gain+fadeStep)
                                   : std::max(0.f,gain-fadeStep);
    }
    float read(int ear,int index)const {
        const int previous=1-active;
        const float old=index<validEnd[previous] ? bank[previous][ear][index] : 0.f;
        const float fresh=index<validEnd[active] ? bank[active][ear][index] : 0.f;
        if(handoff>=1.f) return fresh;
        float amount=handoff*handoff*(3.f-2.f*handoff);
        return std::fma(amount,fresh-old,old);
    }
};

// 0x08001990 returns the previous stage through 0x240421c8/cc.
// At the neutral rate it still averages adjacent inputs on each refresh.
struct ReadOutput {
    Stereo previousInput{}, stage{};
    float phase=0,rightPhase=0;
    Stereo process(Stereo input,float rate) {return process(input,Stereo{rate,rate});}
    Stereo process(Stereo input,Stereo rates) {
        const Stereo output=stage;
        for(int ear=0;ear<2;++ear) {
            float& progress=ear==0 ? phase : rightPhase;
            progress+=rates[ear];
            if(progress>=1.f) {
                progress=0;
                stage[ear]=std::fma(-.5f,input[ear]-previousInput[ear],input[ear]);
                previousInput[ear]=input[ear];
            } else stage[ear]=previousInput[ear];
        }
        return output;
    }
};

// Input to the Freeze sample pool, 0x080043ac..0x08004446.
// Keep the accepted host attack detector on its existing input tap.
struct CaptureInput {
    Stereo previous{}, highpass{};
    Stereo process(Stereo input) {
        for (int ear=0; ear<2; ++ear) {
            const float delta=input[ear]-previous[ear];
            previous[ear]=input[ear];
            const float z=float(std::fma(double(highpass[ear]), .999, double(delta)));
            highpass[ear]=z;
            const float square=z*z;
            input[ear]=(z*(27.f+square))/std::fma(9.f,square,27.f);
        }
        return input;
    }
};

// 0x08004cc8 / 0x08004dd4 slew the routing gain before committing
// the pending slot count at zero. This port scopes the change to the Freeze bus.
struct SpreadMode {
    bool spread=true, initialized=false;
    float gain=1.f;
    float beginFrame(bool target) {
        if (!initialized) {spread=target; initialized=true;}
        return gain*gain;
    }
    void endFrame(bool target) {
        if (spread==target) {
            gain=std::min(1.f,float(double(gain)+.001));
        } else {
            gain=std::max(0.f,float(double(gain)-.001));
            if (gain==0.f) spread=target;
        }
    }
};

struct Engine {
    Capture capture;
    AttackDetector attack;
    CaptureInput captureInput;
    int glitchTicksRemaining=0;
    HeldRead reader;
    SpreadMode spatial;
    ReadOutput readOutput;
    FreezeEffects effects;
    FreezeSidechain sidechain;
    double idleSidePhase=0;
    float driveControl=0;
    Stereo conditionRate{1.f,1.f};
    Converter incoming,outgoing;
    double ratio=1,phase=0;
    float enableGain=0;
    bool grab=false;
    uint32_t rng=1,frame=0;
    explicit Engine(double hostRate) : ratio(internalRate/hostRate) {
        incoming.prepare(hostRate,internalRate);
        outgoing.prepare(internalRate,hostRate);
    }
    float draw() {rng*=16807u;return float(double(rng&0x7fffffffu)/2147483648.);}
    Stereo internal(Stereo input,const Controls& c) {
        const int passes=attack.tick(input,c.triggerMultiplier,c.period,!c.manual);
        if(c.enabled && (grab || (!c.held && passes))) capture.request(grab,grab ? 0 : passes);
        grab=false;
        // The clean, full-speed Glitch loop runs even when its output is off.
        // Its reference cursor latches D at the wrap. In the verified range
        // it wraps after D-2 ticks, before Freeze draws its frame jitter.
        if (glitchTicksRemaining==0) {
            glitchTicksRemaining=c.period-2;
            if (c.cleanGlitchClock) {
                for (int channel=0; channel<2; ++channel)
                    for (int decision=0; decision<5; ++decision) draw();
            }
        }
        --glitchTicksRemaining;
        const float jitterDraw=draw();
        capture.advance(captureInput.process(input),c);
        const auto get=[&](int ear,int i){return capture.read(ear,i);};
        const auto choose=[&](int family,int ear,int slot) {
            const float nominal=family ? reader.octaveState.nominalStep() : 1.f;
            // The clean primary reset still consumes its Condition draw, and
            // slot zero also dispatches the group Timing and post-rate draws.
            auto& head=reader.heads[family][ear][slot];
            if(family==0){
                if(slot==0){
                    if(draw()<c.timingChance)
                        reader.target[ear]=float(200.+8192.*(1.-.8*c.timingChance)*draw());
                    conditionRate[ear]=1.f;
                    if(draw()<c.rateChance){
                        const float v=1.f-draw();
                        conditionRate[ear]=1.f-(.5f+.5f*c.rateChance)*(1.f-v*v);
                    }
                    if(!spatial.spread && ear==1)conditionRate[1]=conditionRate[0];
                }
                head.condition=draw()>=c.condition ? 1.f : 0.f;
            }else head.condition=reader.heads[0][ear][slot].condition;
            if(draw()>=c.speedChance) return nominal;
            const bool upper=draw()>=.5f;
            float step=upper ? 2.f : .5f;
            if(draw()*c.error>.25f) {
                step=upper ? 4.f : .25f;
                if(upper) reader.clock.selectedFourBeforeOverride();
            }
            if(octaveWeight(reader.octaveState.value)>.9f && draw()>.5f) step=1.f;
            return step;
        };
        const float spatialGain=spatial.beginFrame(c.spread);
        auto wet=reader.tick(get,!spatial.spread,c.speedChance<.01f,c.octave,jitterDraw,choose,
                             capture.written[capture.active],capture.recording,c.error==0.f);
        driveControl+=.005f*(c.drive-driveControl);
        if(driveControl>1.e-6f) {
            for(float& sample:wet)sample=effects.drive(sample,driveControl);
        }
        wet=readOutput.process(wet,Stereo{std::min(c.textureRate,conditionRate[0]),
                                          std::min(c.textureRate,conditionRate[1])});
        if((++frame&31)==0) reader.clock.endBlock(c.condition);
        for(auto& sample:wet) sample*=capture.gain*spatialGain;
        const auto sideGain=sidechain.tick(spatial.spread,c.sidePeriod,c.sideDepth);
        for(int ear=0;ear<2;++ear) wet[ear]*=sideGain[ear];
        spatial.endFrame(c.spread);
        const auto processed=effects.tick(c.effectsAssigned ? wet : Stereo{},c.animate,c.period,c.spread,c.eq);
        return c.effectsAssigned ? processed : wet;
    }
    Stereo process(Stereo input,const Controls& c) {
        if(!c.enabled && enableGain==0.f) {
            grab=false;
            idleSidePhase+=ratio;
            while(idleSidePhase>=1.) {
                idleSidePhase-=1.;
                sidechain.tick(c.spread,c.sidePeriod,c.sideDepth);
            }
            return {};
        }
        const float step=float(.004*ratio);
        enableGain=c.enabled ? std::min(1.f,enableGain+step) : std::max(0.f,enableGain-step);
        incoming.push(input);phase+=ratio;
        while(phase>=1.) {phase-=1.;outgoing.push(internal(incoming.read(phase/ratio),c));}
        auto wet=outgoing.read(1.-phase);
        for(auto& sample:wet)sample*=enableGain;
        if(!c.enabled && enableGain==0) {
            idleSidePhase=phase;
            capture.written={};capture.validEnd={};capture.recording=capture.requested=false;
            capture.writeGain=capture.handoff=1;capture.gain=0;capture.sustained=false;
            capture.targetPasses=2;capture.passesLeft=capture.sustainAge=0;capture.cyclePhase=0;
            attack={}; captureInput={}; readOutput={}; conditionRate={1.f,1.f}; driveControl=0; spatial={}; incoming.ring={};outgoing.ring={}; phase=0;grab=false;
        }
        return wet;
    }
};
}
