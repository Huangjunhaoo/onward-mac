#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "FreeSizeScale.hpp"
#include "ReverseCapture.hpp"
#include "ErrorLoop.hpp"
#include "GlitchCycle.hpp"
#include "PlaybackSlice.hpp"
#include "HeldGlitch.hpp"
#include "VibratoAttack.hpp"
#include "PickWindow.hpp"
#include "ArpeggioAttack.hpp"
#include "TextureTone.hpp"
#include "AnimateMotion.hpp"
#include "TextureReducer.hpp"
#include "MeasuredGlitchError.hpp"
#include "FirmwareGlitchBlend.hpp"
struct ParamSpec {const char *id,*label; float lo,hi,step,initial; const char *choices;};
inline constexpr ParamSpec spec[]={
#include "Parameters.inc"
};
struct Memory{
    float last=0,value=0;
    bool edge(float x){bool rising=x>0 && last<=0;last=x;return rising;}
    bool change(float x){bool different=x!=last;last=x;return different;}
    float count(float clock,float increment,float maximum,float reset){
        bool pulse=edge(clock);if(reset)value=0;else if(pulse)value=std::clamp(value+increment,0.f,maximum);return value;
    }
    float sample(float x,float event){if(edge(event))value=x;return value;}
    float timer(float run,float reset,float dt){if(reset)value=0;else if(run)value=std::min(1000.f,value+dt);return value;}
    float hold(float trigger,float ms,float dt){if(edge(trigger))value=ms;bool active=value>0;value=std::max(0.f,value-dt);return active;}
};
struct Follower{
    float v=0,a=0,b=0;
    void setup(float fs,float rise,float fall){a=-std::expm1(-1.f/(fs*rise));b=-std::expm1(-1.f/(fs*fall));}
    float peak(float x){x=std::abs(x);v+=(x-v)*(x>v?a:b);return v;}
    float rms(float x){v+=(x*x-v)*a;return std::sqrt(std::max(0.f,v));}
};
struct Delay{
    std::vector<float> buffer; int pos=0;float scale=0;
    void setup(float fs,float ms){scale=fs/1000;buffer.assign(int(std::ceil(scale*ms))+4,0);}
    float read(float ms)const{
        const int size=int(buffer.size());float offset=std::clamp(ms*scale,0.f,float(size-3));int whole=int(offset);
        int a=pos-whole;if(a<0)a+=size;int b=a?a-1:size-1;
        return buffer[a]+(offset-whole)*(buffer[b]-buffer[a]);
    }
    float readJoined(float ms,float span,float outgoing)const{
        const float current=read(ms);
        if(outgoing<=0.f)return current;
        return current+outgoing*(read(ms+span)-current);
    }
    float grain(float input,float halfSpan,float offset,float startupMix,float trimMs){
        float delay=halfSpan+offset*halfSpan;
        buffer[pos]=input;float out=read(delay);
        if(startupMix>0)out+=startupMix*(read(std::max(0.f,delay-trimMs))-out);
        advance();return out;
    }
    void advance(){if(++pos==int(buffer.size()))pos=0;}
    float tick(float input,float ms){buffer[pos]=input;float out=read(ms);advance();return out;}
    float fromMs=-1,toMs=-1,progress=1;bool primed=false;
    float crossfade(float input,float ms,float fade){
        if(!primed){fromMs=toMs=ms;primed=std::abs(input)>1.e-12f;}
        if(progress>=1 && std::abs(ms-toMs)>.01f){fromMs=toMs;toMs=ms;progress=0;}
        buffer[pos]=input;float out=read(toMs);
        if(progress<1){out=progress*out+(1-progress)*read(fromMs);progress+=1.f/std::max(1.f,fade*scale);}
        advance();return out;
    }
};
#include "HeldFreezeRead.hpp"
struct Phase{
    double phase=0;
    void tick(double increment){phase+=increment;phase-=std::floor(phase);}
    float ramp(float offset,float duty)const{double x=phase+offset;x-=std::floor(x);return duty==0?1-x:duty==1?x:(x<duty?x/duty:(1-x)/(1-duty));}
    float wave(int shape)const{return shape==2?(phase<.5?1:0):float(std::sin(6.283185307*phase));}
};
struct Filter{
    float k=0,a=1,s1=0,s2=0,low=0,high=0;
    void tune(float hz,float fs){k=std::tan(3.14159265f*std::clamp(hz/fs,.00001f,.48f));a=1/(1+k*(k+1.41421356f));}
    void tick(float x){float band=a*(s1+k*(x-s2));low=s2+k*band;high=x-1.41421356f*band-low;s1=2*band-s1;s2=2*low-s2;}
};
struct SpreadShelf {
    float b0=1,b1=0,a1=0,state=0;
    void prepare(float fs,float frequency,float highGain) {
        const float k=std::tan(3.14159265f*std::min(frequency/fs,.48f));
        b0=(k+highGain)/(1+k);
        b1=(k-highGain)/(1+k);
        a1=(k-1)/(1+k);
        state=0;
    }
    float tick(float x) {
        const float y=b0*x+state;
        state=b1*x-a1*y;
        return y;
    }
};
// Two short feed-forward reads soften grain joins without recirculating a note.
struct SlowGrainDiffuser {
    Delay history;
    SpreadShelf top;
    float nearMs=0,farMs=0;
    void prepare(float rate,int channel){
        nearMs=channel ? 5.7f : 6.1f;
        farMs=channel ? 15.1f : 14.3f;
        history.setup(rate,16.f);
        top.prepare(rate,2100.f,.67f);
    }
    float tick(float input){
        history.buffer[history.pos]=input;
        const float spread=.67f*history.read(nearMs)+.33f*history.read(farMs);
        history.advance();
        return top.tick(spread);
    }
};
// A short arm-to-write interval is fitted against recorded wet burst onsets.
struct CaptureGate{
    int countdown=-1;
    float advance(float request,int ticks){
        if(request>0 && countdown<0)countdown=ticks;
        if(countdown<0)return 0;
        return countdown--==0;
    }
};
struct SpliceGain {
    float start=0, value=0;
    float tick(float target,float onset,float follow) {
        start+=onset*(target-start);
        value+=follow*(start-value);
        return value;
    }
};
class Engine{
public:
    bool releasingGlitch=false;
    std::array<float,2> performanceWetGain{1.f,1.f};
    bool companionFreezeOn=false; // Shared dry bypass only.
    float rate=48000,tempoBpm=120,controlDt=.001f;int interval=48,counter=0;
    struct TailEnvelope {
        float fast=0,slow=0;
        float process(float x,float rate,float amount){
            fast+=(x*x-fast)/(rate*.0015f);
            slow+=(x*x-slow)/(rate*.08f);
            float ratio=std::sqrt(slow/(fast+1.e-15f));
            // Only steady grains are levelled. Preserve genuine gaps between sparse grains.
            float voiced=std::clamp((2.f-ratio)*2.f,0.f,1.f);
            return x*(1.f+amount*voiced*std::clamp(ratio-1.f,-.12f,.65f));
        }
    } tail[2];
    float tailAmount=0,slowReleaseTrim=1;
    SlowGrainDiffuser slowGrains[2];
    HeldFreezeRead heldRead;
    bool readHeldBank=false;
    float heldBody[2]{};
    struct RetainedBody {
        double age=0;
        float centre=0, spreadMs=0, span=1, duration=1, blend=0;
        bool selected=false;
        void select(const HeldFreezeRead& recorded,float grainMs) {
            if(selected)return;
            float sum=0,moment=0;
            for(int i=0;i<recorded.bins;++i){
                sum+=recorded.energy[i];
                moment+=(i+.5f)*recorded.energy[i];
            }
            if(sum<=1.e-13f)return;
            span=recorded.span;
            duration=std::clamp(grainMs,1.f,span*.5f);
            centre=std::clamp(span*moment/(sum*recorded.bins),duration*.5f,span-duration*.5f);
            float variance=0;
            for(int i=0;i<recorded.bins;++i){
                const float delta=span*(i+.5f)/recorded.bins-centre;
                variance+=recorded.energy[i]*delta*delta;
            }
            spreadMs=std::min(std::sqrt(variance/sum),.25f*span);
            age=recorded.bankAge;
            selected=true;
        }
        void advance(float rate) {
            if(!selected && blend==0.f)return;
            if(age>=2.5*span)selected=false;
            age+=1000./rate;
            const float step=1.f/(.035f*rate);
            blend=std::clamp(blend+(selected?step:-step),0.f,1.f);
        }
        float mix(float direct,const Delay& delay,int channel) const {
            if(blend==0.f)return direct;
            const double cycle=age/duration+.25*channel;
            float value=0;
            for(int i=0;i<2;++i){
                const double time=cycle+.5*i;
                const double phase=time-std::floor(time);
                // Move successive grain centres through the ringing part without bending pitch.
                const float progress=std::clamp(float((age-phase*duration)/span-1.),0.f,1.f);
                const float position=std::clamp(centre+(2.f*progress-1.f)*spreadMs+(channel-.5f)*.25f*duration,
                                                .5f*duration,span-.5f*duration);
                const double offset=age-position-(phase-.5)*duration;
                const float distance=float(offset-span*std::floor(offset/span));
                const float weight=.5f-.5f*std::cos(float(6.28318530718*phase));
                value+=weight*delay.read(distance);
            }
            return direct+blend*(1.75f*value-.5f*direct);
        }
    } retainedBody[2];
    float retainedHandoffMs=0.f;
    struct GrainLevel {
        float shortPower=0,bodyPower=0;
        float tick(float x,float rate,float amount){
            const float power=x*x;
            shortPower+=(power-shortPower)/(.006f*rate);
            bodyPower+=(power-bodyPower)/(.070f*rate);
            const float ratio=(bodyPower+1.e-11f)/(shortPower+1.e-11f);
            const float correction=std::clamp(std::sqrt(std::sqrt(ratio)),.65f,1.85f);
            return x*(1.f+amount*(correction-1.f));
        }
    } grainLevel[2];
    float staggerBlend=0;
    float staggerDelay[2][2]{}, previousPhase[2][2]{{1.f,1.f},{1.f,1.f}};
    float stagger(float direct,const Delay& delay,float phase,int channel) const {
        if(staggerBlend==0.f)return direct;
        float sum=0;
        for(int i=0;i<2;++i){
            float ph=phase+.25f+.5f*i;
            ph-=std::floor(ph);
            const int index=int(ph*heldRead.window.size());
            sum+=heldRead.window[index]*delay.read(staggerDelay[channel][i]);
        }
        return direct+staggerBlend*(.70f*sum-.30f*direct);
    }
    void advanceStagger(float phase,float span,float jitter,int channel){
        for(int i=0;i<2;++i){
            float ph=phase+.25f+.5f*i;
            ph-=std::floor(ph);
            if(ph<previousPhase[channel][i])
                staggerDelay[channel][i]=span*(.16f+.5f*i+.08f*channel+.13f*jitter);
            previousPhase[channel][i]=ph;
        }
    }
    float ringGain[2]{1.f,1.f},bankRingTarget[2]{1.f,1.f};
    float slowGrainMix=0,slowLayerDiffusion[2]{1.f,1.f};
    float pairedCarry=0;
    bool pairedPickFellBack=false;
    bool armedOnStringChange=false;
    float armedPickLevel=0.f;
    bool checkingReplacement=false;
    float replacementMargin=0.f;
    float slowBankStart=0,slowBankAge=0,slowBankTime=1;
    float conditionDrop[2]{1.f,1.f},conditionDropSlew=1.f,conditionReturnRatio=1.f;
    float shortDropCarry=0;
    float smoothConditionDrop(int channel,float target,bool active,float severity){
        float& gain=conditionDrop[channel];
        // Deep cuts otherwise jump from near silence to a bright grain in a single edge.
        const float next=gain+conditionDropSlew*(target-gain);
        const float limited=std::min(next,std::max(gain,.0001f)*conditionReturnRatio);
        // Keep the leading shoulder of a dropout attached to the held note.
        // Longer intentional mutes still reach their full depth.
        const float releaseFloor=gain*shortDropCarry;
        const float rounded=next+severity*(limited-next);
        gain=active ? rounded+severity*std::max(0.f,releaseFloor-rounded) : target;
        return gain;
    }
    float slowLayerMix(float a,float b,int ch){
        const float direct=a+b;
        const float send=a*slowLayerDiffusion[1]+b*slowLayerDiffusion[0];
        const float diffuse=slowGrains[ch].tick(send);
        return direct+(.36f*slowGrainMix)*(diffuse-send);
    }
    CaptureHistory captureHistory;
    ReverseCapture reverseA,reverseB;
    ErrorLoop errorLoop;
    float reverseMix=0,freezeStartup=0;
    void updateFreezeStartup(){
        // Bring in the first unshaped double-stop without waiting for a full scattered head.
        // Fade between two fixed taps so returning to the normal span adds no pitch glide.
        tailAmount=.6f*std::clamp((v_fMasterAge_out-.35f)*4.f,0.f,1.f);
        freezeStartup=0;
        if(v_fCaptureCount_out==1 && v_fShapeEnable_out==0){
            float window=std::max(1.f,v_fGrainWindow_out);
            freezeStartup=std::clamp(3.f-2.f*v_fMasterAge_out*1000.f/window,0.f,1.f);
        }
    }
    // CC28 increases fade speed on the pedal. These are Glitch time multipliers
    // in slice periods, fitted to recorded single-note swells.
    static float userGlitchFade(float cc) {
        const float slower = 1.f - std::clamp(cc / 127.f, 0.f, 1.f);
        return 1.25f + slower * (6.3f + 6.f * slower);
    }
    TextureReducer textureReducers[4];
    float imageMemory[2]{}, imagePole=0;
    float freezeImage(int side,float reduced) {
        imageMemory[side]=reduced+imagePole*(imageMemory[side]-reduced);
        return params[16]==0 ? imageMemory[side] : reduced;
    }
    onwardColor::Fir wetResponse[2];
    onwardMotion::Voice animateVoices[4];
    GlitchCycle cycle;
    float lowBankMix=0.f;
    double midiSlicePhase=-1, midiQuarter=-1, localQuarter=0;
    uint64_t midiClockRevision=0,midiTransportRevision=0;
    MeasuredGlitchError measuredError;
    float measuredErrorMix=0, nominalRateMix=0;
    Delay spreadOctaveDelta,spreadRightDelay;
    SpreadShelf spreadRecordColour,spreadOutputColour[2];
    // Relative response of clean, original-speed repeats in the USER probe.
    struct WetPeak {
        float b0=1,b1=0,b2=0,a2=0,z1=0,z2=0;
        void prepare(float fs,float hz,float gainDb) {
            const float w=6.2831853f*std::min(hz/fs,.45f);
            const float gain=std::pow(10.f,gainDb/40.f);
            const float alpha=std::sin(w)/(2.f*1.25f);
            const float norm=1.f/(1.f+alpha/gain);
            b0=(1.f+alpha*gain)*norm;b1=-2.f*std::cos(w)*norm;
            b2=(1.f-alpha*gain)*norm;a2=(1.f-alpha/gain)*norm;
        }
        float tick(float x) {
            const float y=b0*x+z1;
            z1=z2+b1*(x-y);z2=b2*x-a2*y;
            return y;
        }
    };
    struct UserWetTone {
        WetPeak mid,presence;
        SpreadShelf low,top;
        void prepare(float fs) {
            mid.prepare(fs,1151,-1.f);presence.prepare(fs,2371,.9f);
            low.prepare(fs,135,1.12202f);top.prepare(fs,9250,1.23027f);
        }
        float tick(float x) {
            return .89125f*top.tick(presence.tick(mid.tick(low.tick(x))));
        }
    } userWetTone[2];
    SpreadShelf fixedFadeTop[2];
    float fixedFadeMix=0;
    float userWetMix=0,userWetGain=1;
    Delay conditionOnsetDelay[2];
    float conditionOnsetMix=0;
    static constexpr float conditionOnsetMs=18.f;
    float finishGlitch(float x,int ch) {
        const float wide=x+spreadMix*(spreadOutputColour[ch].tick(x)-x);
        const float shaped=userWetGain*userWetTone[ch].tick(wide);
        const float userOut=wide+userWetMix*(shaped-wide);
        const float wet=userOut+fixedFadeMix*(fixedFadeTop[ch].tick(wide)-wide);
        const float delayed=conditionOnsetDelay[ch].tick(wet,conditionOnsetMs);
        if(conditionOnsetMix>=1.f)return delayed;
        return wet+conditionOnsetMix*(delayed-wet);
    }
    float spreadMix=0,spreadDelta=0,outputSpreadMix=0;
    float lowOutputWindowMix=0.f,highMeasuredMix=0.f,lowMeasuredMix=0.f;
    int clockedBlendType=-1;
    FirmwareGlitchBlend parallelBlend;
    // Lower BLEND adds occasional secondary types to the established reader.
    // In the upper transition, choose one reader for a whole error event.
    uint32_t blendRouteSeed=0x419e8273u;
    bool routeInitialized=false, mixedEvent=false;
    void selectBlendRoute(bool boundary) {
        if(params[22]<=.5f || v_gErrorControl_out<=0) {
            routeInitialized=false;
            return;
        }
        if(routeInitialized && !boundary)return;
        const float mix=std::clamp((params[18]-32.f)/32.f,0.f,1.f);
        const float probability=mix*mix*(3.f-2.f*mix);
        mixedEvent=FirmwareGlitchBlend::draw(blendRouteSeed)<probability;
        routeInitialized=true;
    }
    bool parallelBlendActive() const {
        return legacySyncMix() && params[2]>.5f;
    }
    PlaybackSlice playbackSlice[2];
    float readPlaybackSlice(int ch, float historical) {
        // Use the bank reader only for the forward double-speed half-window
        // selected in this ear. Other draws keep the established delay voice.
        const auto& event = parallelBlend.events[ch];
        const bool doubleSpeedHalfWindow = event.factor == .5f && event.target == 2.f && event.direction == 1;
        const bool active = parallelBlendActive() && doubleSpeedHalfWindow && params[17] == 2 &&
            params[10] == 2 && params[26] < .5f && params[6] < .5f && v_gShapeEnable_out > 0.f;
        return playbackSlice[ch].tick(active, parallelBlend.count, cycle, reverseA, reverseB,
                                      parallelBlend.ratio(ch), event.factor, v_noteMs_out, rate, historical);
    }
    // Mixed clock-sync currently has its own capture and swell; rerouting
    // the SLOW arpeggio to the single-type reader loses audible returns.
    bool legacySyncMix() const {
        return params[22]>.5f && v_gErrorControl_out>0 &&
            (routeInitialized ? mixedEvent : params[18]>=64.f);
    }
    bool measuredErrorProfile() const {
        const bool soloTiming=params[3]<.5f && params[17]==0 && v_gErrorControl_out>0;
        const bool sync=params[22]>.5f;
        const bool normalRead=params[6]<.5f && params[26]<.5f;
        // The synced half-speed switch retains the clock division. Reverse
        // changes the direction inside the same subdivided read window.
        const bool supportedRead=normalRead || (soloTiming && sync);
        return !legacySyncMix() && (sync || soloTiming) && supportedRead && params[2]>.5f &&
            (params[3]<.5f || (params[17]==1 && params[16]>0)) && v_gShapeEnable_out>0;
    }
    int clocksPerSlice() const {return int(std::lround(24*table_noteBeats[std::clamp(int(params[5]),0,8)]));}
    struct ConditionColour {
        SpreadShelf top;
    float fastPower=0,slowPower=0,fastRate=0,slowRate=0;
        WetPeak distortionPresence;
        float audibleAge=0,quietAge=0,sampleSeconds=0;
        float bodyAmount(float input,float ageAfterGate,bool active) {
            // A late picked note can start inside an already open repeat.
            // Restart the attack protection after a short gap in its signal.
            if(!active || ageAfterGate<=0) {
                audibleAge=quietAge=0;
                return 0.f;
            }
            if(std::abs(input)>.00004f) {
                quietAge=0;
                audibleAge+=sampleSeconds;
            } else {
                quietAge+=sampleSeconds;
                if(quietAge>=.008f)audibleAge=0;
            }
            const float age=std::min(ageAfterGate,audibleAge);
            return GlitchCycle::smoothCurve((age-.022f)/.030f);
        }
        float b=0,a1=0,a2=0,z1=0,z2=0;
        void prepare(float fs) {
            // Shape the audible return of crushed repeats: a small presence
            // peak, then trim the highest sample-hold images.
            const float w=6.2831853f*std::min(2900.f/fs,.4f);
            const float alpha=std::sin(w)/(2.f*.85f);
            b=alpha/(1+alpha);a1=-2*std::cos(w)/(1+alpha);a2=(1-alpha)/(1+alpha);
            top.prepare(fs,8200.f,.855f);
            distortionPresence.prepare(fs,3700.f,-3.f);
            sampleSeconds=1.f/fs;
        }
        float tick(float x,float amount) {
            const float band=b*x+z1;
            z1=z2-a1*band;z2=-b*x-a2*band;
            const float shaped=top.tick(x+.122f*band);
            return x+amount*(shaped-x);
        }
    } conditionColour[2];
    struct ConditionResidue {
        float cleanPower=0,extraPower=0,gain=1;
        float limit(float clean,float extra,float active,float follow,float attack,float release){
            cleanPower+=follow*(clean*clean-cleanPower);
            extraPower+=follow*(extra*extra-extraPower);
            // Sustained images can stick out on sparse chords. Keep their initial edge,
            // then ease the excess down in proportion to the captured note.
            const float allowed=.0144f*cleanPower+1.e-12f;
            const float excess=std::max(0.f,extraPower-allowed);
            const float target=1.f-.48f*active*excess/(extraPower+allowed);
            gain+=(target<gain ? attack : release)*(target-gain);
            return gain;
        }
    };
    std::array<ConditionResidue,4> conditionResidue;
    float colourCondition(float reduced,int channel) {
        const bool active=cycle.userFade && measuredError.lastType==1 &&
            measuredError.channelRate(channel)<31249.f && v_gReductionAmt_out==0;
        const float depth=active?std::clamp((v_gErrorControl_out-64.f)/40.f,0.f,1.f):0.f;
        auto& colour=conditionColour[channel];
        const float shaped=colour.tick(reduced,depth*measuredErrorMix);
        // Target only the extra sound produced by CONDITION sample hold.
        // The clean tap shares the reducer's resampling delay.
        const float residue=shaped-textureReducers[channel].alignedClean;
        const float softened=colour.distortionPresence.tick(residue);
        const bool crushing=measuredError.lastType==1 && measuredError.channelRate(channel)<31249.f &&
            v_gReductionAmt_out==0 && measuredErrorMix>0.f;
        const int side=measuredError.rightActive ? channel : 0;
        const float gate=side==measuredError.openConditionChannel ? 0.f :
            std::max(0.f,measuredError.condition[side].gate);
        const float body=colour.bodyAmount(textureReducers[channel].alignedClean,
            float(measuredError.phase)-gate,crushing && measuredError.sounding);
        const float retained=1.f-(cycle.slow && !cycle.userFade ? .36f : .135f)*body;
        const float clean=textureReducers[channel].alignedClean;
        const bool slowCrush=crushing && syncedSlowCondition();
        const float gain=conditionResidue[channel].limit(clean,softened,slowCrush ? body : 0.f,smooth10,smooth20,smooth10);
        // Restore some sample-hold energy in the isolated slower glitch fades.
        // The paired Freeze voice supplies its own coloured return.
        const float soloColour=params[3]<.5f && cycle.slow
            ? 1.f+(cycle.userFade ? .35f : .70f)*body : 1.f;
        const float output=crushing ? shaped+measuredErrorMix*(soloColour*retained*softened-residue) : shaped;
        return slowCrush ? output+(gain-1.f)*(output-clean) : output;
    }
    std::array<float,4> conditionLevel{1,1,1,1};
    float conditionEventGain(int voice,float activity){
        // Apply one gain to the already-coloured voice so its harmonic balance is preserved.
        const float target=1.f-.28f*activity;
        float& gain=conditionLevel[voice];
        gain+=smooth5*(target-gain);
        return gain;
    }
    float glitchConditionGain(int channel){
        const bool reduced=syncedSlowCondition() && measuredError.lastType==1 &&
            v_gErrorControl_out>0 && v_gReductionAmt_out==0 &&
            measuredError.channelRate(channel)<31249.f;
        return conditionEventGain(channel,reduced ? measuredErrorMix : 0.f);
    }
    float freezeConditionActivity[2]{};
    float freezeConditionColour(int channel,float reduced){
        const int voice=channel+2;
        const float clean=textureReducers[voice].alignedClean;
        const float extra=reduced-clean;
        const float active=freezeConditionActivity[channel];
        const float gain=conditionResidue[voice].limit(clean,extra,active,smooth10,smooth20,smooth10);
        return active>0 ? reduced+(gain-1.f)*extra : reduced;
    }
    struct ConditionGrain {
        Filter highpass,lowpass;
        Follower note,images;
        uint32_t noiseState=1;
        float mix=0,event=0,imageRatio=0,ratioRate=0;
        struct Carrier {
            double x=1,y=0,cosStep=1,sinStep=0;
            void prepare(float fs,double hz){
                const double angle=6.283185307179586*hz/fs;
                cosStep=std::cos(angle);sinStep=std::sin(angle);
            }
            float tick(){
                const double next=x*cosStep-y*sinStep;
                y=y*cosStep+x*sinStep;x=next;
                return float(y);
            }
        };
        Carrier fourth,fifth;
        float carrierMix=0,meanSquare=0,outerMean=0,outerBody=0;
        float rimColour=0,rimFrom=0,rimTarget=0,rimPhase=1,rimStep=0,rimDistance=0;
        float rimOffset=0,rimOffsetFrom=0,rimOffsetTo=0;
        float seamCut=0,edgePower=0,edgeReference=0,edgeRate=0,edgeFollow=0,edgeAmount=0;
        Filter seamBand,catchLowpass;
        float catchMix=0,skipBlend=0,rimContinuity=0;
        float opening=0,openingStage=0,headLow=0,openRate=0,closeRate=0;
        float darkPole=0,brightPole=0,fastOpening=0,slowOpening=0;
        float quickTarget=0,quickBlend=0,valleyDepth=.76f;
        void setOpeningSpeed(float speed,float sustained){
            valleyDepth=.76f-.51f*sustained;
            quickTarget=speed;
            openRate=slowOpening+speed*(fastOpening-slowOpening);
        }
        float finish(float input){
            seamBand.tick(input);
            const float band=input-seamBand.high-seamBand.low;
            edgePower+=edgeRate*(band*band-edgePower);
            edgeReference+=edgeFollow*(edgePower-edgeReference);
            const float valley=GlitchCycle::smoothCurve((.86f-edgePower/std::max(edgeReference,1.e-16f))/.65f);
            const float shaped=input-(seamCut+(1.f-seamCut)*edgeAmount*valleyDepth*valley)*band;
            catchLowpass.tick(shaped);
            const float returned=shaped+catchMix*(catchLowpass.low-shaped);
            // Open the brightness of a returning grain from its audible head.
            // Follow natural gaps as well as deliberate catches, without moving the note.
            const float strength=edgeAmount/.88f;
            const float ratio=edgePower/std::max(edgeReference,1.e-14f);
            const float target=(1.f-catchMix)*GlitchCycle::smoothCurve((ratio-.06f)/.45f);
            openingStage+=(target>openingStage ? openRate : closeRate)*(target-openingStage);
            opening+=(openingStage>opening ? openRate : closeRate)*(openingStage-opening);
            // Darken just the returning partials before opening them along
            // an S curve. The slow voice retains its previous filter and timing.
            quickBlend+=edgeRate*(quickTarget-quickBlend);
            const float rounded=GlitchCycle::smoothCurve(opening);
            const float quickHead=GlitchCycle::smoothCurve((opening-.42f)/.40f);
            const float head=rounded+quickBlend*(quickHead-rounded);
            headLow+=(darkPole+(brightPole-darkPole)*head)*(returned-headLow);
            return returned+(.72f+0.25f*quickBlend)*0.9f*strength*(1.f-head)*(headLow-returned);
        }
        void prepare(float fs,uint32_t seed){
            highpass.tune(3400.f,fs);lowpass.tune(7300.f,fs);
            note.setup(fs,.008f,.015f);images.setup(fs,.018f,.044f);
            ratioRate=-std::expm1(-1.f/(fs*.18f));
            seamBand.tune(6900.f,fs);catchLowpass.tune(2100.f,fs);
            edgeRate=-std::expm1(-1.f/(fs*.003f));edgeFollow=-std::expm1(-1.f/(fs*.044f));
            rimStep=1.f/(fs*.16f);
            fastOpening=-std::expm1(-1.f/(fs*.0038f));
            slowOpening=-std::expm1(-1.f/(fs*.026f));
            openRate=slowOpening;
            closeRate=-std::expm1(-1.f/(fs*.005f));
            darkPole=-std::expm1(-6.2831853f*950.f/fs);
            brightPole=-std::expm1(-6.2831853f*11800.f/fs);
            noiseState=seed;
            fourth.prepare(fs,31250./4);fifth.prepare(fs,31250./5);
        }
        float tick(float wet,float clean,float strength,float eventDepth,float slew,float repeatColour,bool catchAllowed,bool retainCatch,float sustained){
            seamCut=edgeAmount=catchMix=0;
            const float amount=std::min(strength,1.f);
            mix+=slew*(amount-mix);
            if(amount==0 && mix<.00001f){mix=event=imageRatio=0;meanSquare=outerMean=outerBody=0;note.v=images.v=0;return wet;}
            event+=slew*(eventDepth-event);
            const float difference=wet-clean;
            const float body=note.peak(clean);
            const float edge=images.peak(difference);
            // Trade the sharp front of the sample-hold error for a band of fine
            // grains. Its level follows the note; it cannot sustain on silence.
            noiseState^=noiseState<<13;noiseState^=noiseState>>17;noiseState^=noiseState<<5;
            const float noise=float(noiseState>>8)*(2.f/16777216.f)-1.f;
            highpass.tick(noise);lowpass.tick(highpass.high);
            // Track error colour across adjacent grains, then scale it by the
            // current note. A dip in the note also takes the fine layer down.
            const float ratio=std::min(.4f,edge/std::max(body,.00001f));
            imageRatio+=ratioRate*(ratio-imageRatio);
            const float highError=std::max(0.f,strength-1.f);
            const float bed=.019f+.009f*highError;
            const float motion=.10f+.25f*highError;
            float grain=std::min((bed+.24f*imageRatio)*body+motion*edge,.16f*body);
            if(highError>0){
                // Move the fine layer with sustained changes in crusher activity.
                // imageRatio follows several grains, independently of the splice edge.
                const float activity=GlitchCycle::smoothCurve((imageRatio-.012f)/.105f);
                const float depth=GlitchCycle::smoothCurve(highError/.625f);
                grain*=1.f+depth*(1.27f*activity-.45f);
                // Two prominent sideband pairs flank subdivisions of the converter clock.
                // Modulating the captured voice moves both sidebands with the string.
                const float colourTarget=activity+depth*(repeatColour-activity);
                carrierMix+=3.f*ratioRate*(colourTarget-carrierMix);
                const float a=fourth.tick(),b=fifth.tick();
                const float fifthWeight=.035f+.93f*carrierMix;
                // At either colour extreme, ease down the quieter carrier. The
                // shared repeat history and the note envelope still set the motion.
                const float bias=2.f*fifthWeight-1.f;
                const float edgeTrim=depth*std::abs(bias);
                const float fourthGain=(1.f-fifthWeight)*(1.f-edgeTrim*std::max(0.f,bias));
                const float fifthGain=fifthWeight*(1.f-edgeTrim*std::max(0.f,-bias));
                const float ring=fourthGain*a+fifthGain*b;
                const float voiced=clean/std::max(body,.00001f);
                // The recorded sidebands also carry the string's upper partials.
                // Remove the DC of the even harmonic before modulating the carriers.
                const float bounded=std::clamp(voiced,-2.f,2.f);
                const float square=bounded*bounded;
                meanSquare+=slew*(square-meanSquare);
                const float partials=.90f*voiced-.58f*(square-meanSquare);
                // Extend the carrier sidebands with higher partials of this captured note.
                // Normalise before shaping and use the same slow grain envelope.
                const float u=std::clamp(voiced/std::sqrt(std::max(.1f,2.f*meanSquare)),-1.f,1.f);
                const float second=2.f*u*u-1.f;
                const float third=u*(2.f*second-1.f);
                const float fourthPartial=2.f*second*second-1.f;
                const float fifthPartial=2.f*second*third-u;
                // Let the outermost pair rise with the existing note envelope.
                const float outer=-.38f*fourthPartial+1.18f*fifthPartial;
                outerMean+=slew*(outer-outerMean);
                // Ease the outer partials back in on a recovering note. The wet
                // envelope still turns the entire band down when the note falls.
                outerBody+=ratioRate*(body-outerBody);
                const float recovery=std::min(1.f,outerBody/std::max(body,.00001f));
                const float rimGain=1.f-.28f*depth*(1.f-recovery);
                // A large colour change briefly catches the outer band on its old
                // colour, then moves it across while the string is still sounding.
                if(repeatColour!=rimTarget){
                    rimOffsetFrom=rimOffset;
                    rimOffsetTo=1.6f*(repeatColour-.5f);
                    rimFrom=rimColour;
                    rimDistance=std::abs(repeatColour-rimTarget);
                    rimTarget=repeatColour;
                    rimPhase=0;
                }
                rimPhase=std::min(2.2f,rimPhase+rimStep);
                const float glide=GlitchCycle::smoothCurve((rimPhase-.20f)/.80f);
                rimColour=rimFrom+(rimTarget-rimFrom)*glide;
                const float catchDepth=depth*GlitchCycle::smoothCurve((rimDistance-.20f)/.55f);
                const float close=GlitchCycle::smoothCurve(rimPhase/.065f);
                const float open=GlitchCycle::smoothCurve((rimPhase-.18f)/.44f);
                seamCut=(retainCatch ? .74f+.17f*sustained : .16f-.06f*sustained)*catchDepth*close*(1.f-open);
                // Momentarily catch the upper band as it starts to return.
                // Leave the note body and the old-to-new carrier trajectory intact.
                skipBlend+=3.f*ratioRate*((catchAllowed ? 0.f : 1.f)-skipBlend);
                rimContinuity+=3.f*ratioRate*((retainCatch ? 0.f : 1.f)-rimContinuity);
                // On a sustained voice put both notches at the same handoff.
                // An articulated phrase keeps the later, isolated accent.
                const float later=.58f+.26f*rimDistance;
                const float earlier=.015f+.08f*rimDistance;
                const float catchAt=later+sustained*(earlier-later);
                const float catchIn=GlitchCycle::smoothCurve((rimPhase-catchAt)/.025f);
                const float width=.147f+.323f*sustained;
                const float recoveryTime=.12f+.63f*sustained;
                const float catchOut=GlitchCycle::smoothCurve((rimPhase-catchAt-width)/recoveryTime);
                catchMix=float(retainCatch)*depth*GlitchCycle::smoothCurve((rimDistance-.12f)/.26f)*catchIn*(1.f-catchOut);
                edgeAmount=.88f*depth;
                const float rimEnvelope=rimGain*(1.f-(retainCatch ? .72f+.20f*sustained : .12f-.06f*sustained)*catchDepth*close*(1.f-open));
                // Sweep only the outer sidebands by rotating their carrier phase.
                // Once the new phase settles, their original frequencies return.
                rimOffset=rimOffsetFrom+(rimOffsetTo-rimOffsetFrom)*glide;
                const float bend=rimOffset*depth*.7f;
                const float tilt=.25f*depth*(rimColour-carrierMix);
                const float rimI=(fourthGain-tilt)*a+(fifthGain+tilt)*b;
                const float rimQ=(fourthGain-tilt)*float(fourth.x)+(fifthGain+tilt)*float(fifth.x);
                const float bend2=bend*bend;
                const float rimRing=rimI*(1.f-.5f*bend2+bend2*bend2/24.f)+rimQ*bend*(1.f-bend2/6.f);
                // Keep the note-derived outer partials present between catches.
                // Their shared envelope closes with the original wet note.
                // Carry only the sidebands of the current note across the skipped
                // catch. They follow the same grain amplitude and end with it.
                const float outerSupport=depth*(.66f*skipBlend+(.34f-.09f*sustained)*rimContinuity)*(1.f-catchMix);
                const float rimVoice=(rimEnvelope+outerSupport*rimGain)*(outer-outerMean);
                const float metallic=.32f*(1.f-(.124f-.014f*sustained)*depth)*(partials*ring+rimVoice*rimRing);
                return wet+mix*(grain*(lowpass.low+depth*(metallic-(.39f+.30f*depth*skipBlend)*lowpass.low))
                                -.53f*event*difference);
            }
            return wet+mix*(grain*lowpass.low-.53f*event*difference);
        }
    };
    std::array<ConditionGrain,4> conditionGrains;
    uint64_t colourRepeat=0;
    uint32_t colourSeed=0x91c63c53u,catchSeed=0x489f672bu,openingSeed=0x6b8f331du;
    bool catchAllowed=true,retainCatch=false;
    float sustainedCatch=0,ringingSeconds=0;
    float repeatColour=.35f;
    float shapeConditionGrain(float wet,int voice,float error,float texture,float depth){
        const float amount=syncedSlowCondition() && texture==0 ? error/64.f : 0.f;
        if(amount>1.f && colourRepeat!=cycle.cycleNumber){
            colourRepeat=cycle.cycleNumber;
            // The pedal has both quick and rounded returns. Keep the two-stage
            // envelope continuous and give all four voices the same speed for this repeat.
            const float speedDraw=MeasuredGlitchError::draw(openingSeed);
            const float speed=GlitchCycle::smoothCurve((speedDraw-.255f)/.105f);
            // One independent choice for the whole stereo handoff.
            const float catchDraw=MeasuredGlitchError::draw(catchSeed);
            catchAllowed=catchDraw<.78f;
            // The repeat colour can still change on every beat. Leave a beat
            // between deliberate catches to keep the outer band connected.
            sustainedCatch=GlitchCycle::smoothCurve((ringingSeconds-.85f)/.65f);
            for(auto& grain:conditionGrains)grain.setOpeningSpeed(speed,sustainedCatch);
            retainCatch=!retainCatch && catchDraw<.20f+.13f*sustainedCatch;
            // Choose one carrier balance per repeat. Both ears and both wet
            // voices share it; their individual grain envelopes remain independent.
            const float draw=MeasuredGlitchError::draw(colourSeed);
            // Nudge the draw away from the last dominant carrier at high ERROR.
            // Draws near the same end can still form a run of similar colours.
            const float depth=GlitchCycle::smoothCurve((amount-1.f)/.625f);
            const float contrast=depth*(.5f-repeatColour);
            float next=GlitchCycle::smoothCurve((draw+.24f*contrast-.33f)/.46f);
            // Two successive draws on the same side need not sound identical.
            // Retain their dominant carrier but let a near-extreme ease inward.
            const float previousBias=repeatColour-.5f;
            if((next-.5f)*previousBias>0){
                const float nearEnd=GlitchCycle::smoothCurve((std::abs(previousBias)-.27f)/.19f);
                const float retreat=GlitchCycle::smoothCurve((std::abs(draw-.5f)-.19f)/.12f);
                next+=depth*nearEnd*retreat*(.52f-1.04f*next);
            }
            const float travel=.78f+.16f*depth*std::abs(next-repeatColour);
            repeatColour+=travel*(next-repeatColour);
        }
        return conditionGrains[voice].tick(wet,textureReducers[voice].alignedClean,amount,depth,smooth10,repeatColour,catchAllowed,retainCatch,sustainedCatch);
    }
    float measuredRate(float legacy,int channel,float mix)const {
        const float texture=onwardTone::sampleRate(v_gReductionAmt_out,0,31250);
        const float target=std::min(texture,measuredError.channelRate(channel));
        return legacy+mix*(target-legacy);
    }
    float reduceGlitch(float input,float legacyRate,int channel){
        const float rateNow=measuredRate(legacyRate,channel,measuredErrorMix);
        const float nominal=cycle.extendedRead ? measuredRate(legacyRate,channel,nominalRateMix) : -1.f;
        return textureReducers[channel].tick(input,rateNow,true,nominal);
    }
    float measuredReduction(float legacy,int channel)const {
        const float target=v_gReductionAmt_out>0 || measuredError.channelRate(channel)<31249 ? 1.f : 0.f;
        return legacy+measuredErrorMix*(target-legacy);
    }
    float measuredEnvelope(float legacy)const {return legacy+measuredErrorMix*(1-legacy);}
    // A ringing Glitch chord can stay above the absolute floor between picks.
    // Re-arm below the slow follower with hysteresis, so its next attack is heard.
    ArpeggioAttack arpeggio;
    bool followingArpeggio=false;
    bool trackArpeggio=false;
    bool onsetArmed=true; float onsetQuiet=0;
    std::array<float,48> pickHistory{};
    int pickHistoryIndex=0;
    int pickHistoryCount=0;
    bool previousAccent=false,previousWeakAccent=false;
    float sinceAccent=1,previousSpacing=0;
    int regularAccents=0;
    float eighthBodyTime=0;
    float recordedEighthPower=0;
    bool waitingForNextString=false;
    int ringingEighthBand=-1;
    bool followingQuietPicks=false;
    bool accentOnRingingNote(float level,float slow,float floor) {
        // Look behind the rising attack. A ringing string can keep the slow
        // follower high across many picks, with no deep valley to re-arm it.
        float low=1.e10f,high=0,sum=0;
        for(int age=16;age<=40;++age) {
            const float v=pickHistory[(pickHistoryIndex+48-age)%48];
            low=std::min(low,v);high=std::max(high,v);sum+=v;
        }
        pickHistory[pickHistoryIndex]=level;
        pickHistoryIndex=(pickHistoryIndex+1)%48;
        pickHistoryCount=std::min(48,pickHistoryCount+1);
        sinceAccent=std::min(2.f,sinceAccent+controlDt);
        const bool stable=pickHistoryCount>=42 && low>floor*.6f && high<low*1.24f && level>floor;
        const float body=sum/25.f;
        const bool weak=stable && level>1.55f*body;
        bool repeated=false;
        if(weak && !previousWeakAccent && sinceAccent>.09f) {
            const bool regular=sinceAccent<1.f && std::abs(sinceAccent-previousSpacing)<.18f*sinceAccent;
            regularAccents=regular?std::min(3,regularAccents+1):0;
            previousSpacing=sinceAccent;sinceAccent=0;
            const bool finalRepeat=!v_infiniteSustain_out && cycle.repeats+1>=v_sustainCount_out;
            const float rearmAge=finalRepeat?v_gSafeInterval_out:std::max(1.05f,v_gSafeInterval_out+.16f);
            repeated=regularAccents>=2 && v_gAge_out>rearmAge;
        }
        previousWeakAccent=weak;
        const bool accent=stable && level>2.04f*body;
        const bool rising=accent && !previousAccent;
        previousAccent=accent;
        // A single rebound in a decaying chord can have the same local ratio.
        // Either an established picking rhythm or a clear full-envelope attack
        // is needed to override the normal re-arm hysteresis.
        const bool sustainedAttack=v_gAge_out>2.f*v_gSafeInterval_out && level>2.7f*slow;
        // A louder pick over a ringing eighth-note capture can lift the
        // recent body without a deep enough valley to re-arm the raw edge.
        // Let two recorded windows play before using a rebound alone. An
        // intervening rise inside that interval still belongs to the old note.
        const bool soloEighth=fastTimingEighth() && params[3]<.5f;
        const bool eighthRebound=fastTimingEighth() && v_gAge_out>2.f*v_gRecordSeconds_out &&
            pickHistoryCount>=42 && low>floor && level>1.4f*body && level>2.1f*slow &&
            (!waitingForNextString || heldInputLevel.power>recordedEighthPower);
        // A connected pick can raise the note body over several short peaks.
        // At the second writable interval take the building chord once. A
        // decaying note can still trip the fast follower, but lacks this rise.
        const float handoff=2.f*v_gSafeInterval_out;
        const bool aboveFloor=heldInputLevel.power>floor*floor;
        eighthBodyTime=soloEighth && aboveFloor ? std::min(.1f,eighthBodyTime+controlDt) : 0.f;
        if(!soloEighth || v_gAge_out<controlDt || level<floor*.4f)
            waitingForNextString=false;
        const bool buildingChord=soloEighth && v_gAge_out>=handoff &&
            v_gAge_out<handoff+controlDt && level>floor && aboveFloor &&
            heldInputLevel.power>1.2f*heldInputLevel.localMean;
        // Give the sustained body a fast-fade interval to clear the floor.
        // A brief crossing leaves the current bank playing until a new pick.
        // Compare the energy accumulated above the floor with the body
        // of the previous recording over one fade. A stronger replacement
        // can qualify earlier. A brief rise on a loud note still waits.
        if(buildingChord && eighthBodyTime*heldInputLevel.power <
                v_fadeSec_out*std::max(recordedEighthPower,floor*floor))
            waitingForNextString=true;
        // A rising pick over a quiet bank can become distinct before the
        // two-slice check. Compare like-for-like smoothed power from both
        // notes, after the previous recording and its fade have completed.
        const bool overtakesQuietNote=soloEighth && recordedEighthPower>0 &&
            recordedEighthPower<.5f*floor*floor && v_gAge_out>v_gSafeInterval_out &&
            v_gAge_out<handoff && level>floor && heldInputLevel.power>2.f*recordedEighthPower &&
            heldInputLevel.power>1.2f*heldInputLevel.localMean;
        // Release the hold when the input goes quiet or moves to a new register.
        if(!soloEighth || level<floor*.4f || v_gAge_out<controlDt ||
                arpeggio.lastBand!=ringingEighthBand)
            ringingEighthBand=-1;
        // A sustained input near its captured crest can refresh on a small
        // new rise after two slices and move the read into the note body.
        const bool bodyRise=params[17]==0 && params[10]==2 && (v_gErrorControl_out>0 || params[3]<.5f) && continuousBody && stable &&
            v_gAge_out>std::max(v_gSafeInterval_out,.002f*v_glitchSize_out) &&
            heldInputLevel.power>.90f*heldInputLevel.capturedPeak &&
            heldInputLevel.variation<.04f*heldInputLevel.localMean && level>1.009f*body;
        return (rising && (regularAccents>=1 || sustainedAttack)) || repeated || bodyRise ||
            (ringingEighthBand<0 && (eighthRebound || overtakesQuietNote ||
             (buildingChord && !waitingForNextString)));
    }
    bool fastTimingEighth() const {
        return params[5]==6 && params[17]==0 && params[10]==2 &&
            v_gErrorControl_out>0 && cycle.clockLocked && cycle.playing>=0;
    }
    float pairedPickFloor(float floor) const {
        if(!pairedUserCondition() || cycle.playing>=0 || v_fMasterEnvelope_out>0.f)return floor;
        // An empty USER layer needs a stronger attack. A pick with a clear
        // midrange body can start it at the usual threshold. Reuse the
        // string detector's 202–455 Hz and 682–1023 Hz envelopes.
        const auto& b=arpeggio.bands;
        const float body=std::max({b[2].fast,b[3].fast,b[4].fast})-std::max(b[5].fast,b[6].fast);
        const float assist=GlitchCycle::smoothCurve((body/floor-.08f)/.035f);
        return floor*(1.2f-.2f*assist);
    }
    bool cleanAutoReplacement() const {
        return cycle.phraseRead && cycle.playing>=0 && !manualGlitch && !glitchHeld;
    }
    float syncedAttack(float level,float slow,float floor,bool raw) {
        // Repeated guitar picks must rise clear of the ringing chord. A small
        // rebound can otherwise occupy the recording bank before the next pick.
        const bool calibrated=measuredErrorProfile();
        if(!calibrated)resetAccentHistory();
        const bool accent=calibrated && accentOnRingingNote(level,slow,floor);
        const int previousBand=arpeggio.lastBand;
        const bool newString=calibrated && arpeggio.update(floor,interval,controlDt);
        const bool spectralEdge=arpeggio.elapsed==0.f && arpeggio.lastBand!=previousBand;
        const bool quietConnectedBank=fastTimingEighth() && params[3]<.5f && continuousBody &&
            recordedEighthPower>0 && recordedEighthPower<.5f*floor*floor;
        // The body follower can peak after the bank becomes writable. A string
        // attacked while it was still closed must not take it on that later peak.
        // A preceding note whose body has already lost 3 dB leaves room
        // for a separate attack even before that delayed power reading.
        if(quietConnectedBank && spectralEdge && heldInputLevel.power>.5f*recordedEighthPower &&
                level>floor && level>1.7f*slow &&
                v_gAge_out>.5f*v_gRecordSeconds_out && v_gAge_out<=v_gSafeInterval_out)
            ringingEighthBand=arpeggio.lastBand;
        // After a clear string has taken over a quiet bank, subsequent picks
        // need not be quiet themselves. Keep following distinct attacks until
        // a different trigger takes over or the sequence ends.
        if(!fastTimingEighth() || params[3]>.5f || !continuousBody ||
                v_gAge_out>v_gSafeInterval_out*v_sustainCount_out)
            followingQuietPicks=false;
        const bool clearQuietPick=(quietConnectedBank || followingQuietPicks) && spectralEdge && level>floor &&
            level>2.7f*slow && v_gAge_out>2.f*v_gRecordSeconds_out;
        const bool nextString=waitingForNextString && arpeggio.elapsed==0 &&
            arpeggio.lastBand!=previousBand && level>floor && level>1.7f*slow;
        if(!calibrated || arpeggio.elapsed>.66f)followingArpeggio=false;
        // Give ordinary pick detection priority while a phrase has repeats in
        // reserve. Short SUSTAIN settings need a fresh string as soon as the
        // other recording bank becomes available.
        const float reserve=.0005f*v_glitchSize_out*v_sustainCount_out;
        // In synchronized TIMING the pedal replaces the repeating arpeggio
        // about every two quarter-note slices. Leave room for the pick rise
        // and the arm-to-write delay; a spectral attack still has to occur.
        // Accept the first confirmed string change as soon as the bank is
        // writable. Applying repeat spacing to that first pick delays the
        // whole pattern by a beat even if all later intervals are correct.
        const float timingAge=followingArpeggio ? .002f*v_glitchSize_out-.045f : 0.f;
        const float maxAge=params[17]==0 ? std::min(2.f,timingAge) : 2.f;
        const float staleAge=std::max(v_gSafeInterval_out,std::min(maxAge,reserve));
        // A ringing chord can produce several irregular spectral rises. Before
        // replacing a FAST TIMING tail on spectral evidence alone, look for
        // successive picks at a similar spacing. Ordinary pick attacks still
        // take precedence and an established arpeggio keeps its own timing.
        const bool needsSpacing=params[17]==0 && params[10]==2 && v_gErrorControl_out>0 && !followingArpeggio;
        const bool arpPick=newString && level>floor && v_gAge_out>staleAge &&
            (!needsSpacing || arpeggio.rhythmTimeLeft>0);
        // A short TIMING slice can finish writing while the previous string
        // is still raising the slow envelope. Use the pedal's ordinary
        // attack ratio after a clear valley, once the bank is writable.
        const bool eighthPick = calibrated && fastTimingEighth() &&
            v_gAge_out>v_gSafeInterval_out && onsetArmed;
        // A shallow valley in a dying chord can re-arm the detector. Once
        // the body has lost 6 dB, avoid treating a small ripple at the floor
        // as a new attack. A distinct rise can still take the bank.
        const bool dyingBody=eighthPick && params[3]<.5f &&
            heldInputLevel.power<.25f*heldInputLevel.capturedPeak &&
            level<.65f*capturePeak;
        if (calibrated)
            raw = level > floor && level > (eighthPick && !dyingBody ? 1.7f : 2.7f) * slow;
        if(!onsetArmed) {
            const bool detectRinging=params[2]>.5f && (params[3]<.5f || syncedSlowCondition());
            const float valley=detectRinging?std::max(floor*.4f,slow*1.15f):floor*.4f;
            // Between successive clean picks the string can keep ringing after
            // its attack has ended. Require a sustained return below the normal
            // pick detector before accepting the next distinct rise.
            const bool returned=cleanAutoReplacement() ? v_audibleAttack_out==0.f : level<valley;
            onsetQuiet=returned ? onsetQuiet+controlDt : 0;
            if(onsetQuiet>=.006f)onsetArmed=true;
        }
        // A string still ringing after a rejected USER attack can produce
        // spectral edges of its own. Wait for the next distinct pick.
        if(pairedPickFellBack) {
            if(!pairedUserCondition() || (raw && onsetArmed))pairedPickFellBack=false;
            else return 0;
        }
        // At the shortest USER fade, a distinct string can take over while
        // the broad-band follower is still ringing above its re-arm level.
        const bool shortUserPick=cycle.timingSwell && cycle.userFade && cycle.userSlices==1 &&
            spectralEdge && level>floor && level>2.7f*slow && v_gAge_out>v_gRecordSeconds_out;
        if((!raw || !onsetArmed) && !shortUserPick && !accent && !arpPick && !nextString && !clearQuietPick)return 0;
        waitingForNextString=false;
        followingQuietPicks=clearQuietPick;
        followingArpeggio=arpPick;
        onsetArmed=false;onsetQuiet=0;return 1;
    }
    void resetAccentHistory() {
        eighthBodyTime=0;waitingForNextString=false;ringingEighthBand=-1;followingQuietPicks=false;
        pickHistoryCount=regularAccents=0;previousAccent=previousWeakAccent=false;
        sinceAccent=1;previousSpacing=0;
    }
    bool usesSyncedSlices() const {
        if(measuredErrorProfile())return true;
        return params[22]>.5f && params[10]>1.5f && params[26]<.5f && v_gShapeEnable_out>0 && (params[16]<=0 || params[17]>1.5f);
    }
    bool shortGlitchPlayback() const {
        if(usesSyncedSlices())return true;
        return params[26]<.5f && v_tempoActive_gt<.5f && v_halfSpeed_out<.5f
            && v_fadeType_out==2 && v_gShapeEnable_out>0 && v_gErrorControl_out==0;
    }
    // The pedal's lowest USER positions share SLOW's shape. Attack and release
    // are measured separately in slice periods; the previous gain survives note-off.
    float swellWeight=0, swellPhase=0, swellGain=0;
    float capturePeak=0, sinceLevelPeak=0, swellSteadiness=0;
    // A held input still present after two slices gave a shorter swell than a
    // decaying pluck at the same controls. Compare relative levels, not input gain.
    bool waitingForBody = false;
    bool decayingHeldUser=false, continuousBody=false;
    float quietTime=0, userTailMix=0, userTailGain=0;
    HeldInputLevel heldInputLevel;
    VibratoAttack vibrato;
    bool freshAttack=false, shapingAttack=false;
    float attackMix=0, attackGain=0;
    float initialPickPeak=0;
    bool slowPickedPhrase=false;
    HeldGlitchHead heldHeads[2];
    bool repeatArmed=false, repeatCapture=false, longPhrase=false;
    PickWindow picks;
    bool phraseWrite=false,phrasePlayback=false;
    float handoffLevel=0;
    uint64_t audioFrame=0;
    double phraseOrigin=0;
    CaptureMeterClock captureMeter;
    int writingHead=0;
    float longConditionWriteGain=1.f;
    float remainingWriteMs=0.f;
    float lateWriteBlend=0.f;
    bool checkedBodyAtRelease=false, refreshFromBody=false;
    bool longConditionCapture() const {
        return cycle.conditionSwell && params[5]==2 && !v_infiniteSustain_out;
    }
    double headLag=0;
    float heldMix=0;
    float spliceOnset=0,spliceFollow=0,glitchEnvelopeFollow=0;

    HeldTiming heldTiming{334.1571f,6.4f};
    void beginHeldHead(int index) {
        if(cycle.userFade)cycle.sustainedCapture[index]=repeatCapture;
        else if(cycle.slow && params[17]==0)cycle.sustainedCapture[index]=refreshFromBody;
        // On long SLOW slices a new bank can open before the previous release
        // has run out. Only a weak copy of that pick is written at first.
        longConditionWriteGain=1.f;
        if(cycle.conditionSwell && cycle.playing>=0 && cycle.playing!=index && !v_infiniteSustain_out){
            const float longSlice=GlitchCycle::smoothCurve((v_glitchSize_out-500.f)/500.f);
            const float released=GlitchCycle::smoothCurve(cycle.releaseProgress[cycle.playing]);
            longConditionWriteGain=1.f-longSlice*(1.f-released*released);
            // A fresh write need not become the dominant read. Across a long
            // slice the outgoing bank can still be above the release midpoint
            // when writing opens. Keep that bank in the mix until it dies.
            if(longConditionCapture() && cycle.releaseProgress[cycle.playing]>0.) {
                const double elapsed=cycle.releaseProgress[cycle.playing];
                const double width=cycle.period/std::max(1.,cycle.fadeFrames);
                // Compare the release with the halfway point over one read
                // window. A bank still on the near side stays in the background.
                cycle.takeover[index]=GlitchCycle::smoothCurve((elapsed-.5)/width+.5);
            }
        }
        const bool atReleaseBoundary=cycle.playing>=0 && cycle.nominalRelease[cycle.playing]
            <=cycle.period/std::max(1.,cycle.fadeFrames);
        if(longConditionCapture() && (refreshFromBody || (armingConditionBody && atReleaseBoundary) ||
            (atReleaseBoundary && cycle.releaseProgress[cycle.playing]>0.))) {
            longConditionWriteGain=1.f;
            cycle.takeover[index]=1.f;
        }
        // A fresh attack may arrive after the scheduled replacement window
        // has already opened in silence. Only the remainder of that slice
        // contains the new note; it does not get another full recording.
        const float late=v_gAge_out-v_fadeSec_out;
        const bool lateSoloWrite=longConditionCapture() && params[3]<.5f && checkedBodyAtRelease &&
            !refreshFromBody && atReleaseBoundary && late>0.f && late<v_gRecordSeconds_out;
        remainingWriteMs=lateSoloWrite ? 1000.f*(v_gRecordSeconds_out-late) : 0.f;
        // If most of the slice is available the measured tail still needs
        // its full body. Ease in partial writing across the handoff midpoint.
        const float missed=lateSoloWrite ? late/v_gRecordSeconds_out : 0.f;
        lateWriteBlend=GlitchCycle::smoothCurve((missed-.5f)*8.f);
        cycle.missedWrite[index]=missed*lateWriteBlend;
        refreshFromBody=false;
        checkedBodyAtRelease=false;
        // If a USER pad is still sustaining across the previous slice's
        // release, the new attack is written now but emerges through the pad.
        cycle.carryRise[index]=pairedUserCondition() && cycle.playing>=0 && cycle.playing!=index
            ? float(cycle.releaseProgress[cycle.playing])*GlitchCycle::smoothCurve(v_fMasterEnvelope_out)
            : 0.f;
        writingHead=index;
        conditionBodyBank=armingConditionBody ? index : -1;
        conditionHandoffBank=conditionBodyBank;
        armingConditionBody=false;
        const bool faster=v_fadeType_out==1 && v_fadeUser_out>=16;
        heldTiming=HeldTiming::fromSize(v_glitchSize_out,faster);
        const float span=rate*heldTiming.periodMs*.001f;
        if(!repeatCapture)headLag=rate*.0029;
        else headLag=std::fmod(headLag-rate*.001*heldTiming.slipMs,std::max(2.f,span));
        const int band=v_fadeType_out==0 ? 0 : std::clamp(int(v_fadeUser_out)/16,0,4);
        if (phrasePlayback)headLag=std::fmod(phraseOrigin-double(audioFrame),span);
        auto& head=heldHeads[index];
        head.begin(span,headLag,faster ? .875f : 1.f,!repeatCapture);
        if (phrasePlayback) {
            head.phraseRise=float(8-band);
            head.phraseHold=float(8-2*(band/2));
            auto& old=heldHeads[1-index];
            old.fadeLift=std::max(0.f,handoffLevel-old.gain);
            old.fadeAge=old.age;
            old.fadeGain=old.gain;
            old.fadeSpan=head.phraseRise;
        }
        handoffLevel=0;
    }
    void updateGlitchSwell() {
        heldInputLevel.update(controlDt, v_gCaptureEvent_out > 0);
        // Snapshot the crest while this bank is being recorded, including
        // the first bank in a phrase before either read head starts playing.
        if(v_gCaptureEvent_out>0 || v_gAge_out<=v_gRecordSeconds_out)
            recordedEighthPower=heldInputLevel.capturedPeak;
        if (v_gCaptureEvent_out > 0) {
            freshAttack = !repeatArmed && soundingGain()<.008f;
            shapingAttack = false;
            vibrato.reset();
            decayingHeldUser=false;
            continuousBody=true;
            quietTime=0;
            repeatCapture=repeatArmed;
            repeatArmed=false;
            initialPickPeak=0;
            if(!repeatCapture) {
                longPhrase=false;
                slowPickedPhrase=false;
                phrasePlayback=false;
            }
            if (phraseWrite) {
                longPhrase=phrasePlayback=true;
                slowPickedPhrase=false;
                phraseWrite=false;
            }
            capturePeak = 0;
            sinceLevelPeak = 0;
            if (swellPhase == 0) swellSteadiness = 0;
            waitingForBody = true;
        }
        capturePeak = std::max(capturePeak, v_fastControl_out);
        // A string can stop after the writer closes while its bank is still
        // fading in. Keep its sustain if the input falls during either phase.
        const float userObservationEnd=std::max(v_gRecordSeconds_out,v_fadeSec_out);
        if(cycle.userFade && v_gAge_out>.08f && v_gAge_out<userObservationEnd &&
           capturePeak>v_thresholdLinear_linvalue && v_fastControl_out<.48f*capturePeak)
            cycle.sustainedCapture[writingHead]=true;
        if (freshAttack && v_gAge_out<=.03f) initialPickPeak=capturePeak;
        if (freshAttack && shapingAttack && v_gAge_out>.34f && v_gAge_out<1.f &&
            initialPickPeak>0 && initialPickPeak<.56f*capturePeak)
            slowPickedPhrase=true;
        if (continuousBody && v_gAge_out > .1f) {
            quietTime = v_fastControl_out < .12f*capturePeak ? quietTime+controlDt : 0.f;
            if (quietTime > .035f) continuousBody=false;
        }
        // Allow a tremolo crest to re-arm the detector anywhere in the last 350 ms.
        sinceLevelPeak = v_fastControl_out >= .9f*capturePeak ? 0.f : std::min(1.f,sinceLevelPeak+controlDt);
        if (waitingForBody && v_gAge_out > 2.f * v_glitchSize_out * .001f && v_gCaptureEvent_out == 0) {
            waitingForBody = false;
            const float endRatio = v_fastControl_out / std::max(1.e-7f, capturePeak);
            swellSteadiness = std::clamp((endRatio - .53f) / .32f, 0.f, 1.f);
            heldHeads[writingHead].steady=swellSteadiness;
            if(repeatCapture && swellSteadiness>.8f)longPhrase=true;
            if (slowPickedPhrase && repeatCapture && v_fadeType_out==1) {
                auto& current=heldHeads[writingHead];
                const auto& previous=heldHeads[1-writingHead];
                // The pedal can finish the second recording with its full sustain
                // even while the string is still ringing. Compare the recorded
                // crests so that changing input gain alone does not select a tail.
                const bool softerRepeat=previous.first && previous.crestPower>0 &&
                    current.crestPower<.75368f*previous.crestPower;
                if (!continuousBody || softerRepeat) {
                    longPhrase=true;
                    current.naturalRelease=true;
                }
            }
        }
        const bool slow = v_fadeType_out == 0;
        const bool user = v_fadeType_out == 1;
        float target = 0;
        if (v_gShapeEnable_out > 0) {
            if (slow) target = 1;
            if (user) target = std::clamp((32.f - v_fadeUser_out) / 8.f, 0.f, 1.f);
        }
        const float step = controlDt / .01f;
        swellWeight += std::clamp(target - swellWeight, -step, step);

        const float period = std::max(.005f, v_gPlayLengthSafe_out * .001f);
        const float scale = slow || v_fadeUser_out < 16.f ? 1.f : .875f;
        const float attack = period * (7.25f - .25f * swellSteadiness) * scale;
        const float release = period * (9.1f - 1.4f * swellSteadiness) * scale;
        const float lead = period * (1.65f - .13f * swellSteadiness);
        const float hold = (1.f - swellSteadiness) * std::max(0.f, v_gActualHoldSec_out - .85f * period);
        const bool started = swellPhase > 0 || v_gReadyAge_out >= lead;
        const bool open = started && v_gHasReady_out > 0 &&
            (v_infiniteSustain_out > 0 || v_gReadyAge_out < lead + attack + hold);
        swellPhase = std::clamp(swellPhase + (open ? controlDt / attack : -controlDt / release), 0.f, 1.f);
        for(auto& head:heldHeads)head.advance(controlDt*rate,v_sustainCount_out);
        swellGain = swellPhase * swellPhase * (3.f - 2.f * swellPhase);
        updateHeldUserTail(period);
        updateVibratoAttack();
    }
    void updateVibratoAttack() {
        const bool freeForward = v_tempoActive_gt<.5f && v_halfSpeed_out<.5f && params[26]<.5f && v_gErrorControl_out==0;
        const bool eligible = params[2]>.5f && freeForward && v_fadeType_out==1 && v_gShapeEnable_out>0 &&
            freshAttack && continuousBody && !longPhrase && v_fadeUser_out<96;
        const int slices = 8 - std::clamp(int(v_fadeUser_out)/16,0,7);
        const float span = slices*v_glitchSize_out*.001f;
        // The control detector arms after the start of the recorded note.
        const float position = (v_gAge_out + .055f*v_glitchSize_out*.001f) / std::max(.005f,span);
        const bool sustained = position<.93f && v_gAge_out>.34f && v_fastControl_out>.63f*capturePeak;
        if (eligible && sustained && vibrato.detected())
            shapingAttack=true;
        const bool rising = position<1.55f && v_gMasterGate_out>0 && userTailMix<.001f;
        // Once a natural release has been identified, stay at the plateau until
        // its calibrated gain takes over. This avoids an extra dip at USER 25–31.
        const bool awaitingTail = v_fadeUser_out>24 && v_fadeUser_out<32 && decayingHeldUser &&
            v_infiniteSustain_out==0 && userTailMix<1.f;
        const bool active = eligible && (shapingAttack || (sustained && vibrato.startingMotion())) &&
            heldMix<=0 && (rising || awaitingTail);
        const float transition=vibrato.followsSteadyNote() ? .035f : std::clamp(.00035f*v_glitchSize_out,.045f,.18f);
        const float step=controlDt/transition;
        if (active) attackGain=VibratoAttack::gain(position);
        attackMix+=std::clamp(float(active)-attackMix,-step,step);
    }
    void updateHeldUserTail(float period) {
        const bool connectedTail=picks.connected && !phrasePlayback;
        const bool slowTail=v_fadeType_out==0 && connectedTail;
        const bool eligible = params[2]>.5f && (v_fadeType_out==1 || slowTail) && v_gShapeEnable_out>0 &&
            params[26]<.5f && v_tempoActive_gt<.5f && v_halfSpeed_out<.5f &&
            v_gErrorControl_out==0 && v_infiniteSustain_out==0;
        // Higher USER settings use the original crossfade path. Confirm the input is
        // still sounding before taking over its tail, so short captures keep that path.
        if (eligible && v_fadeUser_out>24 && continuousBody && v_gAge_out>=2.2f &&
            v_fastControl_out>std::max(v_thresholdLinear_linvalue,.5f*capturePeak) &&
            heldInputLevel.hasFallen())
            decayingHeldUser=true;

        const float fadeStep = controlDt/.025f;
        if (!eligible || (!decayingHeldUser && !connectedTail)) {
            userTailMix=std::max(0.f,userTailMix-fadeStep);
            return;
        }
        // Measured from the gain of the captured note, not the live input.
        // Each CC28 band is 16 values wide; CC96–111 begins a slice later
        // than even/odd pairing alone would predict.
        static constexpr int holdSlices[]{8,8,6,6,4,4,3,2};
        const int band = v_fadeType_out==0 ? 0 : std::clamp(int(v_fadeUser_out)/16, 0, 7);
        const int slices = 8-band;
        const float start = period*(holdSlices[band] + v_sustainCount_out);
        const float duration = period*float(slices);
        const bool active = v_gHasReady_out>0 &&
            v_gAge_out >= start-.25f*period;
        if (active) userTailGain = std::clamp(1.f - (v_gAge_out-start)/duration,0.f,1.f);
        // Hold the last gain while handing control back after a new attack.
        userTailMix += std::clamp(float(active)-userTailMix,-fadeStep,fadeStep);
    }
    float soundingGain() const {
        const float heads=std::min(1.f,heldHeads[0].gain+heldHeads[1].gain);
        return glitchEnvelope()*(phrasePlayback ? 1.f+heldMix*(heads-1.f) : 1.f);
    }
    bool pendingUserPick=false;
    float queuedPickLevel=0.f;
    float pendingConditionAge=-1.f;
    bool armingConditionBody=false;
    int conditionBodyBank=-1,conditionHandoffBank=-1;
    float conditionReturnLevel(int channel) const {
        if(conditionBodyBank<0 || cycle.playing!=conditionBodyBank ||
           v_sustainCount_out<4 || cycle.repeats!=int(v_sustainCount_out))return 1.f;
        // Lift the body of the final muted-string return after colour processing.
        // Ease back to unity at its edges to retain the gap and quiet release.
        const double period=measuredError.period;
        const double open=std::max(.34*period,double(measuredError.condition[channel].gate));
        const double elapsed=(measuredError.phase-open)/period;
        const float rise=GlitchCycle::smoothCurve(elapsed/.12);
        const float fall=GlitchCycle::smoothCurve((.20-elapsed)/.08);
        return 1.f+.50f*rise*fall*GlitchCycle::smoothCurve((v_gErrorControl_out-64.f)/40.f);
    }
    bool conditionBodyRequest(float onset,float unlocked) {
        // A second pick can outlast the old SLOW bank's rise. Let a ringing
        // replacement write its body while the first bank finishes playing.
        if(!syncedSlowCondition() || !measuredErrorProfile() ||
           v_gErrorControl_out<64 || v_gCaptured_out<=0 || unlocked>0 ||
           v_infiniteSustain_out>0 || glitchArm.countdown>=0 ||
           v_fastControl_out<.45f*v_thresholdLinear_linvalue) {
            pendingConditionAge=-1.f;
            return false;
        }
        const float period=.001f*v_glitchSize_out;
        // Wait through the attack; a muted chord cancels the pending write.
        // The noon capture includes more of the ringing string before the mute.
        const float high=GlitchCycle::smoothCurve((v_gErrorControl_out-64.f)/40.f);
        if(onset>0 && v_gAge_out>.5f*v_fadeSec_out)pendingConditionAge=0.f;
        if(pendingConditionAge<0.f)return false;
        pendingConditionAge+=controlDt;
        // At noon a pending replacement becomes audible near the end of the
        // previous bank's rise. The waiting time therefore changes with the
        // spacing between picks. The stronger ERROR range uses its measured
        // pick-relative timing.
        const float oldAgeAtPick=v_gAge_out-pendingConditionAge;
        const float waitForBank=std::max(0.f,.95f*v_fadeSec_out-oldAgeAtPick);
        const float wait=(1.f-high)*waitForBank+high*1.8f*period;
        if(pendingConditionAge<wait)return false;
        pendingConditionAge=-1.f;
        return true;
    }
    float glitchCaptureRequest(float onset,float unlocked) {
        // On long synced SLOW captures, a connected phrase can replenish
        // the bank at the end of its rise without another attack edge.
        // Check once: a later pluck in the silence must not inherit that slot.
        // A sustained input fills a new SLOW TIMING bank once per fade. The
        // physical fade spans eight active reads, excluding the inter-slice gap.
        const bool slowTiming=measuredErrorProfile() && params[17]==0 && params[3]<.5f && params[10]==0;
        if(slowTiming && v_gCaptured_out>0 && !checkedBodyAtRelease &&
                v_gAge_out>=8.f*v_gRecordSeconds_out-.013f) {
            checkedBodyAtRelease=true;
            if(glitchArm.countdown<0 && heldInputLevel.power>v_thresholdLinear_linvalue*v_thresholdLinear_linvalue) {
                refreshFromBody=true;
                return 1.f;
            }
        }
        if(longConditionCapture() && v_gCaptured_out>0 && !checkedBodyAtRelease && v_gAge_out>=v_fadeSec_out) {
            checkedBodyAtRelease=true;
            if(glitchArm.countdown<0 && heldInputLevel.power>.02f*v_thresholdLinear_linvalue*v_thresholdLinear_linvalue) {
                refreshFromBody=true;
                return 1.f;
            }
        }
        if(conditionBodyRequest(onset,unlocked)){
            armingConditionBody=true;
            return 1.f;
        }
        if(cycle.userFade && v_gCaptured_out>0) {
            if(v_gCaptureEvent_out>0 || (!pairedUserCondition() && v_fastControl_out<.4f*v_thresholdLinear_linvalue))
                pendingUserPick=false;
            if(onset>0 && unlocked<=0 && v_gAge_out>v_gRecordSeconds_out) {
                queuedPickLevel=pendingUserPick ? std::max(queuedPickLevel,v_fastControl_out) : v_fastControl_out;
                pendingUserPick=true;
            }
            // A picked note can arrive during the old bank's rise. The
            // pedal takes its ringing body at the next available fade edge.
            if(pendingUserPick && v_gAge_out>=v_fadeSec_out-.013f &&
               (pairedUserCondition() || v_fastControl_out>.65f*v_thresholdLinear_linvalue)) {
                pendingUserPick=false;
                repeatArmed=true;
                return 1;
            }
        } else pendingUserPick=false;
        const bool slowFade=v_fadeType_out==0 || (v_fadeType_out==1 && v_fadeUser_out<80);
        const bool eligible=params[2]>.5f && v_gShapeEnable_out>0 && slowFade && v_glitchSize_out>=onward::freeSize::atCC(80)-.001 &&
            params[26]<.5f && v_tempoActive_gt<.5f && v_halfSpeed_out<.5f &&
            v_gErrorControl_out==0 && v_infiniteSustain_out==0;
        const int band=v_fadeType_out==0 ? 0 : std::clamp(int(v_fadeUser_out)/16,0,4);
        if (!eligible || (picks.running && (band!=picks.band || std::abs(v_glitchSize_out-picks.size)>.05f))) {
            if(picks.running)picks={};
            phraseWrite=phrasePlayback=false;
            handoffLevel=0;
            return std::max(onset*unlocked,heldGlitchRequest());
        }
        const auto event=picks.observe(v_fastControl_out,v_thresholdLinear_linvalue,onset>0,controlDt);
        if (!picks.running) {
            if (onset*unlocked>0 && glitchArm.countdown<0) {
                picks.running=true;
                picks.band=band;
                picks.size=v_glitchSize_out;
                startPickWindow(true);
                return 1;
            }
            return heldGlitchRequest();
        }
        if (event==PickWindow::Articulation::picked) {
            // Notes already inside the segment being written are in that capture.
            if (picks.elapsed>=heldTiming.periodMs*.001f)picks.pending=true;
            picks.connected=false;
            picks.shallowDips=0;
        } else if (event==PickWindow::Articulation::connected) {
            picks.shallowDips=std::min(2u,picks.shallowDips+1);
            picks.connected=picks.shallowDips==2;
        }
        if (picks.pending) {
            if (picks.elapsed<PickWindow::duration(v_glitchSize_out,band) || glitchArm.countdown>=0 ||
                v_gWriteA_out>0 || v_gWriteB_out>0)return 0;
            phraseWrite=repeatArmed=soundingGain()>.008f;
            handoffLevel=0;
            if (phraseWrite && !phrasePlayback && repeatCapture && heldHeads[1-writingHead].first &&
                heldHeads[writingHead].age>=0) {
                // A refresh of the sustained first note reset its bank envelope.
                // Start its release at the level reached since the actual pick.
                const float age=picks.elapsed/(heldTiming.periodMs*.001f);
                const float release=8-2*(band/2)+v_sustainCount_out;
                const float span=8-band;
                handoffLevel=HeldGlitchHead::curve(age/span)*std::clamp(1.f-(age-release)/span,0.f,1.f);
            }
            startPickWindow(!phraseWrite);
            return 1;
        }
        return picks.connected || phrasePlayback ? 0.f : heldGlitchRequest();
    }
    void startPickWindow(bool first) {
        picks.elapsed=0;
        picks.pending=false;
        if(first)phraseOrigin=double(audioFrame)+std::round(.013f/controlDt)*interval+.0029*rate;
    }
    float heldGlitchRequest() {
        if(cycle.userFade && v_gCaptured_out>0 && v_infiniteSustain_out==0) {
            // A tone still held at the end of a USER rise can fill the other
            // bank. A decaying or released string must retain its original read.
            const float due=std::max(float(controlDt),v_fadeSec_out-.013f);
            if(v_gAge_out>=due && v_gAge_out<due+2*controlDt && continuousBody &&
               v_fastControl_out>v_thresholdLinear_linvalue && heldInputLevel.power>.90f*heldInputLevel.capturedPeak) {
                repeatArmed=true;
                return 1;
            }
            return 0;
        }
        // A steady input may fill the next bank at the end of a slow attack.
        // A note that has died away must not initiate another capture.
        if (v_gCaptured_out == 0 || params[2] == 0 || v_gShapeEnable_out == 0 ||
            params[26] > .5f || v_tempoActive_gt > .5f || v_halfSpeed_out > .5f ||
            v_gErrorControl_out > 0 || v_infiniteSustain_out > 0)
            return 0;
        const bool slow = v_fadeType_out == 0;
        if (!slow && (v_fadeType_out != 1 || v_fadeUser_out > 24)) return 0;
        const float slices = slow || v_fadeUser_out < 16.f ? 8.f : 7.f;
        // The original arm stage takes about 14 ms from request to capture.
        const bool correctedPeriod=std::abs(heldTiming.periodMs-v_glitchSize_out)>.05f;
        const float boundary = longPhrase || correctedPeriod
            ? (slices*heldTiming.periodMs + heldTiming.slipMs - 14.f)*.001f
            : slices*v_glitchSize_out*.001f;
        const bool request=v_gAge_out >= boundary && v_gAge_out < boundary + 2.f * controlDt &&
                           v_fastControl_out > std::max(v_thresholdLinear_linvalue, .5f * capturePeak);
        if (!request) return 0;
        if (!slow && slowPickedPhrase && repeatCapture && heldHeads[writingHead].naturalRelease)
            return 0;
        // A weaker body can finish the original slice without arming a second bank.
        const bool softUser = !slow && slowPickedPhrase && continuousBody && !repeatCapture &&
            heldInputLevel.power>=.8058f*heldInputLevel.capturedPeak;
        if (!slow && slowPickedPhrase && repeatCapture && (heldInputLevel.hasFallen() ||
            heldInputLevel.power < .999f*heldInputLevel.capturedPeak)) {
            heldHeads[writingHead].naturalRelease=true;
            return 0;
        }
        if (!softUser && (sinceLevelPeak > .35f || (!slow && continuousBody && heldInputLevel.hasFallen()))) {
            // The body still sounds, but has fallen below its initial playing level.
            // Let this recorded slice run through the existing natural decay.
            decayingHeldUser = !slow && continuousBody;
            swellSteadiness=0;
            heldHeads[writingHead].steady=0;
            return 0;
        }
        repeatArmed=true;
        return 1;
    }
    uint32_t overlapSeed=0xe431adc5u;
    float overlapTarget=0,overlapLog=0;
    static float freezeConditionDepth(float amount) {
        // Mid-range Freeze errors leave residual grains; only full Error mutes
        // the whole selected interval. Fitted independently of Glitch dropouts.
        return amount<16?std::max(0.f,amount)*(.72f/16.f):
            amount<=64?.72f:.72f+.28f*std::clamp((amount-64.f)/63.f,0.f,1.f);
    }
    static float conditionProbability(float amount,bool freeze) {
        const float first=freeze?.53f:.43f, middle=freeze?.82f:.60f;
        const float x=std::clamp(amount,0.f,127.f);
        return x<32?x*first/32:x<64?first+(middle-first)*(x-32)/32:
            middle+(1-middle)*(x-64)/63;
    }
    float timingFactor(int choice,float fine,float amount) const {
        // The marked pedal returns resolve half/quarter-length slices, rather
        // than the longer factors in the historical uncalibrated Error table.
        const float severity=std::clamp((amount-32.f)/32.f,0.f,1.f);
        return fine*.001f<severity && choice<5?.25f:.5f;
    }
    float freezeErrorGain() const {
        if(v_fErrorControl_out<=0)return 1.f;
        const float recovery=std::exp(-std::max(0.f,v_fMasterAge_out-.65f)/.13f);
        const float overlap=std::exp(overlapLog*(1.f-recovery));
        if(v_fEffectiveType_out==1){
            const float e=v_fErrorControl_out;
            return e<=32?1.f-.3f*e/32.f:e<=64?.7f+.2f*(e-32.f)/32.f:.9f+.1f*(e-64.f)/63.f;
        }
        if(v_fTimingEnabled_out<.5f)return v_fEffectiveType_out==2?overlap:1.f;
        // Body levels and capture recovery fitted to the physical 32/64/127
        // sweeps. The new capture remains clear before the Timing texture thins.
        const float value=std::clamp(v_fErrorControl_out,0.f,127.f);
        const float body=value<=32?1.f+(value/32.f)*(.58f-1.f):
            value<=64?.58f+((value-32.f)/32.f)*(.49f-.58f):
            .49f+((value-64.f)/63.f)*(.10f-.49f);
        return (body+(1.f-body)*recovery)*overlap;
    }
    double errorSeamPhase[2]{0,0};
    float errorSeam(int channel) {
        if(usesSyncedSlices())return 1.f; // The progressive slice already has its measured edge window.
        if(v_gErrorControl_out<=0)return 1.f;
        float period=v_glitchSize_out;
        if(v_gTimingEnabled_out>0)period*=v_gTimeFactor_out;
        if(v_gPlaybackEnabled_out>0)period/=std::max(.25f,std::abs(channel==0?v_gFXLRatio_out:v_gFXRRatio_out));
        const double span=std::max(1.,double(period)*rate*.001);
        double& phase=errorSeamPhase[channel];phase=std::fmod(phase+1.,span);
        const float edge=v_gTimingEnabled_out>0?errorLoop.edgeSeconds(rate):float(std::min(phase,span-phase))/rate;
        return std::clamp((edge-(v_gTimingEnabled_out>0?.0038f:.0045f))/.009f,0.f,1.f);
    }
    static float errorPlaybackSpeed(float amount,int choice,float fine,bool freeze) {
        // Conditional speed distributions measured at Error 32, 64 and 127.
        // Probability of an event is handled separately; signs use another draw.
        const std::array<float,5> low=freeze?std::array<float,5>{0,.14f,.67f,.19f,0}:std::array<float,5>{0,.20f,.50f,.30f,0};
        const std::array<float,5> mid=freeze?std::array<float,5>{.19f,.19f,.44f,.135f,.045f}:std::array<float,5>{.17f,.18f,.43f,.055f,.165f};
        const std::array<float,5> high=freeze?std::array<float,5>{.5f,.25f,0,.0625f,.1875f}:std::array<float,5>{.28f,.125f,0,.19f,.405f};
        const bool upper=amount>64;
        const float t=upper?std::clamp((amount-64.f)/63.f,0.f,1.f):std::clamp((amount-32.f)/32.f,0.f,1.f);
        const auto& from=upper?mid:low;
        const auto& to=upper?high:mid;
        const float u=std::clamp(fine*.001f,0.f,.999999f);
        static constexpr float ratios[]={.25f,.5f,1.f,2.f,4.f};
        float cdf=0;
        for(int i=0;i<5;++i){cdf+=from[i]+t*(to[i]-from[i]);if(u<cdf || i==4)return choice%2?-ratios[i]:ratios[i];}
        return 1;
    }
    float errorInputAge=1000;
    float errorGate=0;
    Memory errorTimingDraw,errorTimingChoice;
    void updateErrorGate() {
        if(v_fErrorTick_out>0 && v_fErrorControl_out>0){
            overlapSeed^=overlapSeed<<13;overlapSeed^=overlapSeed>>17;overlapSeed^=overlapSeed<<5;
            const float draw=(overlapSeed>>8)*(2.f/16777216.f)-1.f;
            const float amount=v_fErrorNorm_out;
            const float depth=v_fTimingEnabled_out>0?1.8f*std::sin(3.14159265f*amount):
                v_fEffectiveType_out==2?2.f*std::sqrt(std::max(0.f,1.f-amount)):0.f;
            overlapTarget=depth*draw;
        }
        overlapLog+=(overlapTarget-overlapLog)*(1.f-std::exp(-controlDt/.04f));
        if(v_fastControl_out>v_thresholdLinear_linvalue)errorInputAge=0;
        else errorInputAge+=controlDt;
        // A replacement written across the mute contains just a short piece of string.
        // A full write, fresh input, or leaving this mode restores ordinary repeats.
        if(conditionBodyBank>=0){
            const double span=cycle.recordedSpan[conditionBodyBank];
            const bool complete=cycle.frame-cycle.writeFrame[conditionBodyBank]>=span;
            if(!measuredErrorProfile() || !syncedSlowCondition() || params[3]<.5f ||
               v_gErrorControl_out<64 || v_infiniteSustain_out>0 ||
               (complete && errorInputAge*rate<.35*span))
                conditionBodyBank=-1;
        }
        const float fade=std::max(.004f,v_gBankFade_out);
        const float rise=HeldGlitchHead::curve(v_gReadyAge_out/fade);
        const float hold=v_sustainCount_out*v_glitchSize_out*.001f;
        const float release=v_infiniteSustain_out>0?1.f:1.f-HeldGlitchHead::curve((errorInputAge-hold)/fade);
        errorGate=v_gHasReady_out*rise*release;
    }
    float glitchEnvelope() const {
        if(usesSyncedSlices())return 1.f;
        if(v_gErrorControl_out>0)return std::max(v_gMasterEnv_out,errorGate);
        float shaped = v_gMasterEnv_out + swellWeight*(swellGain-v_gMasterEnv_out);
        const float previous=shaped + cycle.mix*(1.f-shaped);
        const float base=previous+heldMix*(1.f-previous);
        const float fade = attackMix*attackMix*(3.f-2.f*attackMix);
        const float attack = base+fade*(attackGain-base);
        return attack+userTailMix*(userTailGain-attack);
    }
    // A reverse command can reach a reader before its bank has finished writing.
    // Latch a causal start point once; following the growing end every sample
    // would cancel backward motion and stick on one sample.
    bool lastReverse=false;
    double reversePacketStart=-1,reverseTurnAge=0,reverseTurnPoint=0,reverseTurnSpan=0;
    uint64_t reverseGeneration=0;
    float reverseRead(const ReverseCapture& bank,double span,double pos,bool requested){
        const bool first=cycle.packetStart!=reversePacketStart || bank.generation!=reverseGeneration;
        if(first || (requested && !lastReverse)){
            reversePacketStart=cycle.packetStart;reverseGeneration=bank.generation;
            reverseTurnSpan=0.;
            if(requested && !lastReverse && bank.writing && span-1.-pos>=bank.available()){
                reverseTurnSpan=std::min(span,double(bank.available()));
                reverseTurnAge=pos;
                reverseTurnPoint=std::clamp(pos,
                                             0.,std::max(0.,reverseTurnSpan-1.));
            }
        }
        if(reverseTurnSpan<1.)return bank.read(span-1.-pos);
        double p=std::fmod(reverseTurnPoint-(pos-reverseTurnAge),reverseTurnSpan);
        return bank.read(p<0 ? p+reverseTurnSpan : p);
    }
    float direction(float x,float forward){
        ++audioFrame;
        heldInputLevel.sample(x);
        vibrato.sample(x);
        const int currentReadNote=cycle.packetClock.active<0?int(params[5]):cycle.packetClock.active;
        if(v_gWriteA_out && (!reverseA.writing || (reverseA.sizeHandoff(captureHistory) && counter==interval-1 && v_gCaptureA_out>0))){reverseA.begin(captureHistory,std::clamp(int(params[5]),0,8),table_noteBeats[std::clamp(currentReadNote,0,8)]);errorLoop.captured(0,v_glitchSize_out*rate*.001f);cycle.captured(0, v_sustainCount_out<=1,v_gLengthSafeA_out*rate*.001);measuredError.recordStarted(0);beginHeldHead(0);}
        if(v_gWriteB_out && (!reverseB.writing || (reverseB.sizeHandoff(captureHistory) && counter==interval-1 && v_gCaptureB_out>0))){reverseB.begin(captureHistory,std::clamp(int(params[5]),0,8),table_noteBeats[std::clamp(currentReadNote,0,8)]);errorLoop.captured(1,v_glitchSize_out*rate*.001f);cycle.captured(1, v_sustainCount_out<=1,v_gLengthSafeB_out*rate*.001);measuredError.recordStarted(1);beginHeldHead(1);}
        errorLoop.record(x);
        captureMeter.sample(x,(v_gWriteA_out || v_gWriteB_out) ? &heldHeads[writingHead] : nullptr);
        // The capture roll-off moves with the stored phrase when it plays
        // at half or quarter speed. Leave the dry signal and detector alone.
        const float filtered=spreadRecordColour.tick(x);
        float writeGain=longConditionWriteGain;
        if(lateWriteBlend>0.f && (v_gWriteA_out || v_gWriteB_out)) {
            writeGain*=1.f-lateWriteBlend*(1.f-GlitchCycle::smoothCurve(remainingWriteMs/8.f));
            remainingWriteMs-=1000.f/rate;
        }
        const float recordInput=writeGain*(x+spreadMix*(filtered-x));
        float a=reverseA.run(recordInput,v_gWriteA_out>0);
        float b=reverseB.run(recordInput,v_gWriteB_out>0);
        float delta=1000.f/(5.f*rate);
        reverseMix=std::clamp(reverseMix+(params[26]>.5f?delta:-delta),0.f,1.f);
        float legacy = forward + reverseMix * (a*v_gBankWeight_out + b*v_gBankWeightB_out - forward);
        const bool useCycle = shortGlitchPlayback();
        const float step = 1.f / (.006f * rate);
        cycle.mix = std::clamp(cycle.mix + (useCycle ? step : -step), 0.f, 1.f);
        cycle.windowed=usesSyncedSlices();
        cycle.phraseRead=cycle.windowed && params[22]>.5f && v_gErrorControl_out==0 && params[10]==2 && params[26]<.5f && v_halfSpeed_out<.5f;
        cycle.sliceGapSeconds=params[22]>.5f ? .0256 : 0.;
        const bool shaped=measuredErrorProfile();
        cycle.userFade=shaped && params[10]==1;
        cycle.slow=shaped && params[10]!=2;
        cycle.ringingInput=!manualGlitch && !glitchHeld && v_gErrorControl_out>0 &&
            v_fastControl_out>.4f*v_thresholdLinear_linvalue;
        cycle.conditionSwell=shaped && syncedSlowCondition();
        cycle.timingSwell=shaped && params[17]==0 && params[10]!=2;
        const bool synced=params[22]>.5f;
        const double beats=clocksPerSlice()/24.;
        const double quarterFrames=rate*60./tempoBpm;
        if(midiQuarter>=0)localQuarter=midiQuarter;
        double grid=localQuarter/beats;
        // A local beat exactly on an integer sample should not slip one frame
        // solely due to accumulated floating-point integration.
        grid+=1.e-8/quarterFrames;
        const double phase=midiSlicePhase>=0 ? midiSlicePhase : grid-std::floor(grid);
        cycle.packetClock.pulse=localQuarter*24.;
        cycle.packetClock.ticks=clocksPerSlice();
        cycle.packetTransport=midiTransportRevision;
        cycle.quarterFrames=quarterFrames;
        cycle.noteBeats=table_noteBeats;
        localQuarter+=1./quarterFrames;
        const double playbackFrames=synced ? beats*quarterFrames : double(v_glitchSize_out)*rate*.001;
        cycle.followClock(phase,playbackFrames,rate,synced,midiClockRevision,int(params[5]),
                          midiSlicePhase>=0,(midiSlicePhase>=0 && midiQuarter<0) ? -1 : int64_t(std::floor(grid)),midiTransportRevision);
        // The older routing paths keep their own SUSTAIN/FADE envelope.
        // Use the same scheduled bank underneath it, even for reverse reads.
        const bool scheduledLegacy=synced && !useCycle;
        const float slice = cycle.tick(reverseA, reverseB, playbackFrames,
                                       int(v_sustainCount_out), v_infiniteSustain_out>0 || scheduledLegacy,
                                       rate*.003f,measuredErrorProfile());
        if(scheduledLegacy) {
            legacy=0;
            if(cycle.playing>=0) {
                const auto& bank=cycle.playing==0 ? reverseA : reverseB;
                const double pos=cycle.readPosition;
                const double span=std::min(cycle.readSpan,cycle.packetPeriod);
                if(pos<span) {
                    const float front=bank.read(pos);
                    legacy=front+reverseMix*(reverseRead(bank,span,pos,params[26]>.5f)-front);
                }
            }
        }
        lastReverse=params[26]>.5f;
        const float normal=legacy + cycle.mix * (slice-legacy);
        const bool eligible=longPhrase && v_gShapeEnable_out>0 && params[26]<.5f && v_halfSpeed_out<.5f &&
            v_tempoActive_gt<.5f && v_gErrorControl_out==0 && v_infiniteSustain_out==0 &&
            (v_fadeType_out==0 || (v_fadeType_out==1 && (v_fadeUser_out<=24 || phrasePlayback)));
        heldMix=std::clamp(heldMix+(eligible ? step : -step),0.f,1.f);
        const float edgeSamples=rate*.003f;
        float level[2]{1.f,1.f};
        if (glitchArm.countdown>=0 && heldMix>0) {
            // The next capture reuses the other bank. Release its old contribution
            // before its read head and gain are reset on the write edge.
            const float untilWrite=float(glitchArm.countdown*interval+counter+1);
            level[1-writingHead]=HeldGlitchHead::curve(untilWrite/edgeSamples);
        }
        const float bankA=heldHeads[0].next(reverseA,smooth1,edgeSamples);
        const float bankB=heldHeads[1].next(reverseB,smooth1,edgeSamples);
        const float combined=bankA*level[0]+bankB*level[1];
        const float headGain=heldHeads[0].gain*level[0]+heldHeads[1].gain*level[1];
        const float longSound=combined/std::max(1.f,headGain);
        const float timing=synced
            ? errorLoop.readScheduled(cycle.playing,cycle.readPosition,cycle.period,v_gTimeFactor_out)
            : errorLoop.tick(v_glitchSize_out*rate*.001f,v_gTimeFactor_out);
        const bool profile=measuredErrorProfile();
        const bool useLegacyTiming=v_gErrorControl_out>0 && v_gTimingEnabled_out>0 && !profile;
        const bool bankOctave=cycle.windowed && params[22]>.5f && params[10]==2 &&
            params[26]<.5f && v_halfSpeed_out<.5f && !useLegacyTiming &&
            !(profile && v_gErrorControl_out>0.f);
        lowBankMix=std::clamp(lowBankMix+(bankOctave?step:-step),0.f,1.f);
        const float oldSound=useLegacyTiming ? timing : normal+heldMix*(longSound-normal);
        const bool stereo=profile && params[27]>.5f;
        spreadMix=std::clamp(spreadMix+(stereo?step:-step),0.f,1.f);
        // Mixed PLAYBACK uses a separate event reader, but matching guitar
        // fragments still have the pedal's normal SPREAD output delay.
        const bool mixedPlaybackSpread=legacySyncMix() && params[27]>.5f &&
            params[17]==2 && params[10]==2 && params[26]<.5f && v_halfSpeed_out<.5f;
        lowOutputWindowMix=std::clamp(lowOutputWindowMix+((mixedPlaybackSpread && cycle.windowed)?step:-step),0.f,1.f);
        outputSpreadMix=std::clamp(outputSpreadMix+((stereo || mixedPlaybackSpread)?step:-step),0.f,1.f);
        // Raw stereo guitar level, with one gain for both channels.
        constexpr float wetTrim[]{.94951f,1.02329f,.91201f};
        userWetGain+=smooth10*(wetTrim[std::clamp(int(params[17]),0,2)]-userWetGain);
        userWetMix=std::clamp(userWetMix+(stereo && cycle.userFade ? step : -step),0.f,1.f);
        fixedFadeMix=std::clamp(fixedFadeMix+(stereo && !cycle.userFade ? step : -step),0.f,1.f);
        const bool wasSounding=measuredError.sounding;
        const int mutedSustain=cycle.playing>=0 && cycle.playing==conditionBodyBank
            ? int(v_sustainCount_out) : -1;
        const bool pitchedPlayback=profile && params[17]==2 && params[10]==2 && params[22]>.5f &&
            params[26]<.5f && v_halfSpeed_out<.5f && v_gErrorControl_out>0.f;
        const bool upperPlayback=pitchedPlayback && v_gOctaveControl_out>64;
        const bool lowerPlayback=pitchedPlayback && v_gOctaveControl_out<64;
        const float measured=measuredError.tick(reverseA,reverseB,cycle,rate,v_gErrorControl_out,
            int(params[17]),profile,spreadMix>0,mutedSustain,
            cycle.playing>=0 && cycle.playing==conditionHandoffBank && syncedSlowCondition() && params[3]>.5f,
            params[26]>.5f,params[18],upperPlayback || highMeasuredMix>0.f,lowerPlayback || lowMeasuredMix>0.f,params[22]>.5f);
        // The first clearly audible return falls about 18 ms later within
        // its chosen beat on the physical pedal. Keep the gate draws intact.
        const bool shiftOnset=profile && cycle.userFade && ((params[18]>0 || measuredError.usingAlternateHistory) ? measuredError.lastType : int(params[17]))==1 &&
            measuredError.conditionOnsetWindow && measuredError.sounding &&
            cycle.period/rate>=.12 && v_gErrorControl_out>0;
        conditionOnsetMix=std::clamp(conditionOnsetMix+(shiftOnset ? step : -step),0.f,1.f);
        const bool ready=profile && measuredError.sounding &&
            (cycle.slow || measuredError.frameHasError);
        if(ready && !wasSounding && cycle.slow && cycle.clockLocked)
            measuredErrorMix=1.f;
        else
            measuredErrorMix=std::clamp(measuredErrorMix+(ready?step:-step),0.f,1.f);
        // Preserve the free-running crusher phase for the next chord while
        // the extended return uses its own clock.
        if(cycle.extendedRead)
            nominalRateMix=std::max(0.f,nominalRateMix-step);
        else
            nominalRateMix=measuredErrorMix;
        highMeasuredMix=std::clamp(highMeasuredMix+((upperPlayback && ready)?step:-step),0.f,1.f);
        lowMeasuredMix=std::clamp(lowMeasuredMix+((lowerPlayback && ready)?step:-step),0.f,1.f);
        spreadDelta=cycle.relockGain*spreadMix*measuredErrorMix*(measuredError.rightSample-measured);
        return cycle.relockGain*(oldSound+measuredErrorMix*(measured-oldSound));
    }
    bool freezeHeld=false,uiFreezeHeld=false,manualFreeze=false,freezeTrigger=false;
    bool manualFreezeAttack=false,firstSlowAutoCapture=false,slowAutoWrite=false;
    bool endPickWaiting=false;
    bool multipleNotes[2]{};
    std::array<float,256> pitchHistory{};
    int pitchPos=0,pitchCount=0,pitchStride=8;
    float pitchSum=0,capturedPeriod=0;
    void observePitch(float sample){
        pitchSum+=sample;
        if(++pitchCount<pitchStride)return;
        pitchHistory[pitchPos]=pitchSum/pitchStride;
        pitchPos=(pitchPos+1)%256;pitchCount=0;pitchSum=0;
    }
    float onsetCycleMs=0,stableCycleMs=0,periodicBlend=0;
    float periodicCycleMs() const {
        float first=-1,previous=-1,shortest=256,longest=0;
        int cycles=0;
        for(int i=1;i<192;++i){
            const float a=pitchHistory[(pitchPos+256-192+i-1)%256];
            const float b=pitchHistory[(pitchPos+256-192+i)%256];
            if(a>0 || b<=0)continue;
            const float crossing=i-1-a/(b-a);
            if(previous>=0){
                shortest=std::min(shortest,crossing-previous);
                longest=std::max(longest,crossing-previous);
                ++cycles;
            }else first=crossing;
            previous=crossing;
        }
        if(cycles<4 || longest>1.05f*shortest)return 0;
        return (previous-first)*pitchStride*1000.f/(cycles*rate);
    }
    float periodicGrain(float grains,float bank) const {
        return grains+periodicBlend*(.82f*bank-.55f*grains);
    }
    float recentPeriod() const {
        const float fs=rate/pitchStride;
        const int lo=std::max(3,int(fs/1100)),hi=std::min(100,int(fs/75));
        float prev=0,prev2=0;
        for(int lag=lo;lag<=hi;++lag){
            double energyA=0,energyB=0,cross=0;
            for(int j=0;j<140;++j){
                const float a=pitchHistory[(pitchPos+255-j)%256];
                const float b=pitchHistory[(pitchPos+255-j-lag)%256];
                cross+=a*b;energyA+=a*a;energyB+=b*b;
            }
            const float c=float(cross/std::sqrt(std::max(1.e-22,energyA*energyB)));
            if(lag>lo+1 && prev>.88f && prev>=c && prev>prev2)return float(lag-1);
            prev2=prev;prev=c;
        }
        return 0;
    }
    bool pendingSlowPick=false,trackSlowCycles=false;
    int slowCrossings=0;
    float slowLastSample=0,slowCrossRate=0,continuedCrossRate=0;
    float firstSlowBodyStart=0,firstSlowWriteGain=1;
    float conditionCapturePeak=0,conditionRingPeak=0,conditionBody=1,conditionOverlap=0;
    float freezeEarlyPeak=0,freezeLatePeak=0,freezeOccupancy[2]{1,1};
    float freezeGain[2]{1,1},releaseHoldUntil=0,heldEnvelopeStart=0;
    bool heldLastTick=false,heldEnvelopeActive=false;
    float heldLeft=0,heldGrainPower=0,heldReferencePower=0,heldGrainGain=1;
    float heldGrain(float sample,int channel) {
        // Measure the stereo bank before the release envelope. A held bank
        // keeps its average level while overlapping grains move in and out of phase.
        if(!isolatedFreezeUser() || manualFreezeAttack) {
            heldGrainPower=heldReferencePower=0.f;
            heldGrainGain=1.f;
            return sample;
        }
        const float gain=heldGrainGain;
        if(channel==0)heldLeft=sample;
        else {
            const float power=.5f*(heldLeft*heldLeft+sample*sample);
            heldGrainPower+=(power-heldGrainPower)/(rate*.12f);
            heldReferencePower+=(power-heldReferencePower)/(rate*1.2f);
            float target=1.f;
            if((holdingFreeze() || releaseHoldUntil>0) &&
                    v_fMasterAge_out>1.f && heldGrainPower>1.e-10f) {
                target=std::clamp(std::sqrt(heldReferencePower/heldGrainPower),.68f,1.45f);
            }
            heldGrainGain+=(target-heldGrainGain)/(rate*.06f);
        }
        return sample*gain;
    }
    bool holdingFreeze() const {return freezeHeld || uiFreezeHeld;}
    void updateFreezeBody() {
        const bool held=holdingFreeze();
        if(v_fCaptureEvent_out>0) {
            if(pairedUserCondition()) {
                pairedCarry=cycle.carryRise[writingHead];
                slowBankStart=v_fBankWeightA_out;
                slowBankAge=0;
                slowBankTime=std::max(.004f,v_fBankFadeSec_out+pairedCarry*v_fadeSec_out);
            }
            if(slowFreezePad()){
                const float phase=float(s_grainPhases.phase);
                slowLayerDiffusion[int(v_fBank_out)]=v_fHasCapture_out>.5f
                    ? std::clamp(1.24f-slowLayerDiffusion[1-int(v_fBank_out)]+.20f*phase,.44f,.88f) : 1.f;
                slowBankStart=v_fBankWeightA_out;
                slowBankAge=0;
                // When the solo pad already sounds, finish writing the new
                // slice before fading it in over the outgoing chord.
                if(params[2]<.5f && v_fHasCapture_out>.5f && v_fMasterEnvelope_out>.05f)
                    slowBankAge=-((params[16]==0 ? 1.5f : 1.f)*v_captureSec_out+.001f*v_fGrainWindow_out);
                slowBankTime=std::clamp(.67f*v_freezeFadeSec_out,.04f,4.f);
            }
            conditionCapturePeak=conditionRingPeak=0;
            conditionBody=1;
            conditionOverlap=v_fMasterEnvelope_out;
            freezeEarlyPeak=freezeLatePeak=0;
            releaseHoldUntil=0;
            heldEnvelopeActive=false;
            freezeOccupancy[int(v_fBank_out)]=1;
        }
        if(heldLastTick && !held && freezeHasCaptured){
            float holdScale=isolatedFreezeUser()?1.11f:1.24f;
            if((isolatedFreezeShape() && params[10]!=1) || slowFreezePad())
                holdScale=params[10]==2 ? 1.11f : .805f;
            // A fully voiced FAST bank closes a little earlier after release.
            if(isolatedFreezeShape() && params[10]==2 && !manualFreezeAttack)
                holdScale-=.053f*freezeOccupancy[int(v_fBank_out)];
            releaseHoldUntil=v_fMasterAge_out+holdScale*v_sustainSec_out;
        }
        heldLastTick=held;
        const int bank=int(v_fBank_out);
        firstSlowWriteGain=1;
        if(slowAutoWrite && slowFreezePad()){
            // Keep a faint attack in the empty bank. The later write window
            // admits the ringing string only while there is still input to copy.
            const float age=v_fCaptureEvent_out>0 ? 0.f : v_fMasterAge_out;
            // Ease back the diffusion only when this first capture carries a sustained body.
            // Borderline muted plucks keep their calibrated grain and pitch response.
            if(firstSlowAutoCapture && age>=.32f && age<.32f+controlDt && v_fastControl_out>v_fBodyFloor_out)
                slowLayerDiffusion[bank]=.80f;
            const float edge=.49f*(1.f-GlitchCycle::smoothCurve(age/.002f));
            const float attack=edge+.032f*(1.f-GlitchCycle::smoothCurve((age-.020f)/.021f));
            const float opening=isolatedFreezeShape() ? (firstSlowAutoCapture ? .065f : .030f) : .074f;
            const float body=GlitchCycle::smoothCurve((age-firstSlowBodyStart)/opening);
            firstSlowWriteGain=attack+(1.f-attack)*body;
        }
        if((syncedSlowCondition() || pairedUserCondition()) && v_fErrorControl_out>0 && freezeHasCaptured){
            // Measure how much input is still ringing in the latter half of the bank.
            // A nearly empty replacement must not renew a long sustaining pad.
            const float part=v_fMasterAge_out/std::max(.004f,v_captureSec_out);
            if(part<.25f)conditionCapturePeak=std::max(conditionCapturePeak,v_fastControl_out);
            if(part>.51f && part<.85f){
                conditionRingPeak=std::max(conditionRingPeak,v_fastControl_out);
                conditionBody=std::clamp(conditionRingPeak/std::max(.00001f,conditionCapturePeak)*2.1f,0.f,1.f);
            }
        }
        const bool fastBody=isolatedFreezeShape() && params[10]==2 && !manualFreezeAttack;
        const bool measureBody=isolatedFreezeUser() || fastBody;
        if(measureBody && freezeHasCaptured) {
            // A short pluck supplies little body after the capture opens.
            // Estimate how much of the capture is still ringing before levelling it.
            const float age=v_fMasterAge_out;
            if(age<.060f)freezeEarlyPeak=std::max(freezeEarlyPeak,v_fBodyLevel_out);
            if(age>=.085f && age<.17f)freezeLatePeak=std::max(freezeLatePeak,v_fastControl_out);
            if(age>=.17f && age<.17f+2*controlDt && freezeEarlyPeak>1.e-6f)
                freezeOccupancy[bank]=std::clamp(freezeLatePeak/freezeEarlyPeak,0.f,1.f);
        }
        for(int b=0;b<2;++b) {
            const bool quietAuto=isolatedFreezeUser() && !manualFreezeAttack &&
                !holdingFreeze() && releaseHoldUntil==0;
            const float floorGain=fastBody ? .084f : (quietAuto ? .064f : .12f);
            const float gain=measureBody ? floorGain+(1.f-floorGain)*freezeOccupancy[b]*((fastBody && multipleNotes[b]) ? 1.f : freezeOccupancy[b]) : 1.f;
            freezeGain[b]+=std::min(1.f,controlDt/.018f)*(gain-freezeGain[b]);
        }
    }
    bool soloFreezeShape() const {
        return params[3]>.5f && params[2]<.5f && v_fShapeEnable_out>0;
    }
    bool isolatedFreezeShape() const {
        return soloFreezeShape() && params[22]>.5f && params[16]==0;
    }
    bool syncedSlowCondition() const {
        return !legacySyncMix() && params[22]>.5f && params[10]==0 && params[17]==1 && params[16]>0;
    }
    bool pairedUserCondition() const {
        return params[3]>.5f && params[10]==1 && params[17]==1 && params[16]>0 &&
               measuredErrorProfile() && v_fErrorEnable_out>0 && v_fShapeEnable_out>0 &&
               !manualFreeze && !holdingFreeze();
    }
    bool slowFreezePad() const {
        if(params[10]!=0)return false;
        const bool condition=params[17]==1 && params[18]==0;
        return (params[16]==0 || condition) && params[3]>.5f && (params[2]<.5f || syncedSlowCondition()) &&
               params[22]>.5f && v_fShapeEnable_out>0;
    }
    bool isolatedFreezeUser() const {return params[10]==1 && isolatedFreezeShape();}
    bool glitchHeld=false, glitchTrigger=false, manualGlitch=false;
    void glitchControl(int cc,int value) {
        if(cc==105){
            glitchHeld=value>0;
            if(glitchHeld){glitchTrigger=false;glitchArm.countdown=-1;}
        }else if(cc==108 && params[2]>.5f && !glitchHeld){
            glitchTrigger=true;
        }else if(cc==78){
            manualGlitch=value>0;
            if(manualGlitch)glitchArm.countdown=-1;
        }
    }
    float freezeRequest(float automatic) {
        const bool forced=freezeTrigger;
        freezeTrigger=false;
        if(holdingFreeze())return 0;
        if(forced || automatic>0)manualFreezeAttack=forced;
        return forced ? 1.f : (manualFreeze ? 0.f : automatic);
    }
    float freezeEarlyMix=0,freezeEarlyDelayMs=0;
    void updateFreezeEarlyRead() {
        freezeEarlyMix=0;
        if(!isolatedFreezeUser() || !freezeHasCaptured || manualFreezeAttack || manualFreeze)return;
        const float age=v_fMasterAge_out;
        const float dryFraction=1.f-freezeOccupancy[int(v_fBank_out)];
        // Once the captured note has died away, reveal a quiet fixed tap
        // before the scattered grains have filled the normal read window.
        const float rise=GlitchCycle::smoothCurve((age-.17f)/.025f);
        const float fall=GlitchCycle::smoothCurve((.35f-age)/.055f);
        freezeEarlyMix=.32f*dryFraction*rise*fall;
        freezeEarlyDelayMs=std::min(194.f,.40f*v_glitchSize_out);
    }
    float freezeEarlyRead(float normal,const Delay& a,const Delay& b,int ch) const {
        if(freezeEarlyMix<=0)return normal;
        const bool bankA=v_fBank_out>.5f;
        const float tap=(bankA?a:b).read(freezeEarlyDelayMs+(ch==0 && params[27]>.5f?12.f:0.f));
        return normal+freezeEarlyMix*tap*freezeGain[bankA?1:0];
    }
    bool shortFreezeEnvelope()const{return v_fadeType_out==2 && v_fShapeEnable_out>0;}
    CaptureGate glitchArm,freezeArm;
    bool freezeHasCaptured=false;
    float armFreeze(float request){
        // The first capture fills an idle bank. Later captures hand over a sounding bank.
        const bool releasedSolo=isolatedFreezeShape() && slowFreezePad() && v_fMasterGate_out<.5f &&
            v_fMasterEnvelope_out<.001f;
        const float handoff=!freezeHasCaptured ? 0.f : (releasedSolo && !manualFreezeAttack ? .002f : .006f);
        const float armSeconds=manualFreezeAttack && isolatedFreezeUser() ? .028f : handoff;
        int ticks=int(std::round(armSeconds/controlDt));
        float fired=freezeArm.advance(request,ticks);
        if(fired>0){
            // A fully released solo pad has the same gradual write entrance as a
            // first pick. A bank that is still audible keeps its normal handoff.
            firstSlowAutoCapture=(!freezeHasCaptured || releasedSolo) && slowFreezePad() && !manualFreezeAttack;
            // A fresh solo recording also opens gently over a still-sounding bank.
            // Keep the outgoing bank's audible envelope independent of this write.
            slowAutoWrite=firstSlowAutoCapture || (isolatedFreezeShape() && slowFreezePad() && !manualFreezeAttack);
            if(slowAutoWrite) {
                // A sounding bank masks more of the incoming attack. Admit its
                // body earlier while preserving the entrance from silence.
                const float start=isolatedFreezeShape() ? (firstSlowAutoCapture ? .1728f : .1740f) : .1758f;
                firstSlowBodyStart=start+.012f*float(s_grainPhases.phase);
            }
            freezeHasCaptured=true;
        }
        return fired;
    }
    uint32_t seed=0xa1bfd027u;
    std::array<float,std::size(spec)> params{};
    static float db(float x){return std::pow(10.f,x*.05f);}
    static float divide(float x,float y){return std::abs(y)>1.e-10f?x/y:0;}
    static float bound(float x,float lo,float hi){return std::min(std::max(x,lo),hi);}
    static float saturate(float input,float drive){float gain=std::max(1.f,drive);return std::tanh(input*gain)/gain;}
    float random(){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return (seed>>8)*(1.f/16777216.f);}
    // Voices keep a non-owning reference to this engine's capture history.
    // Processor allocates a fresh engine on prepare and owns it by unique_ptr.
    Engine(const Engine&)=delete;
    Engine& operator=(const Engine&)=delete;
    explicit Engine(float fs):rate(fs),vibrato(fs),captureMeter(fs){interval=std::max(1,int(std::round(fs*.001)));controlDt=float(interval)/fs;
        for(size_t i=0;i<params.size();++i)params[i]=spec[i].initial;
        conditionDropSlew=-std::expm1(-controlDt/.009f);
        shortDropCarry=std::exp(-controlDt/0.046f);
        conditionReturnRatio=std::exp(controlDt*145.f);
        prepareNodes();
        for(auto& reducer:textureReducers)reducer.prepare(fs);
        // A held guitar gives about 1 dB of image loss at the 31.25 kHz / 3 grid.
        const double w=1.-std::cos(6.283185307179586*std::min(31250./3.,.45*fs)/fs);
        const double loss=std::pow(10.,.1)-1.;
        imagePole=float(loss/(loss+w+std::sqrt(w*w+2*w*loss)));
        imageMemory[0]=imageMemory[1]=0;
        for(int i=0;i<4;++i)conditionGrains[i].prepare(fs,i<2 ? 0x23cc9ef1u : 0x4098c573u);
        arpeggio.prepare(fs,controlDt);
        measuredError.prepare(fs);
        for(auto& colour:conditionColour)colour.prepare(fs);
        spreadOctaveDelta.setup(fs,10000);
        spreadRightDelay.setup(fs,16);
        for(auto& delay:conditionOnsetDelay)delay.setup(fs,conditionOnsetMs);
        for(auto& tone:userWetTone)tone.prepare(fs);
        for(auto& shelf:fixedFadeTop)shelf.prepare(fs,10000.f,db(3.5f));
        spreadRecordColour.prepare(fs,15250,db(-18.f));
        for(auto& shelf:spreadOutputColour)shelf.prepare(fs,4000,db(-.4f));
        for(auto& response:wetResponse)response.prepareWet(fs);

        pitchStride=std::max(1,int(std::round(fs/6000.f)));

        for(auto& voice:animateVoices)voice.prepare(fs);
        // Round the first 0.2 ms of each gain edge. Match the combined delay
        // to the original 1 ms bank and 4 ms envelope control responses.
        spliceOnset=-std::expm1(-5000.f/rate);
        spliceFollow=1.f/(1.f/smooth1+1.f-1.f/spliceOnset);
        const float envelopeSmoothing=-std::expm1(-250.f/rate);
        glitchEnvelopeFollow=1.f/(1.f/envelopeSmoothing+1.f-1.f/spliceOnset);
        captureHistory.prepare(int(std::ceil(10*fs))+2,int(std::ceil(MeasuredBankRead::maximumCaptureMs*.001*fs))+2);
        errorLoop.prepare(int(std::ceil(10*fs))+2);
        reverseA.continuationLimit=reverseB.continuationLimit=int(std::ceil(.0256f*fs));
        reverseA.prepare(int(std::ceil(10*fs))+2);
        reverseB.prepare(int(std::ceil(10*fs))+2);}
    std::array<float,2> process(float sample){
        if(counter--<=0){
            controls();
            const bool track=measuredErrorProfile();
            if(track!=trackArpeggio)arpeggio.reset();
            trackArpeggio=track;
            updateErrorGate();counter=interval-1;
        }
        if(trackArpeggio)arpeggio.sample(sample);
        audioTick(sample);
        return {v_safeL_out,v_safeR_out};
    }
#include "Graph.inc"
};
