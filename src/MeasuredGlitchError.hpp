#pragma once
#include "MeasuredBankRead.hpp"
#include "MeasuredErrorTables.hpp"
#include <cstdint>

// Observable behavior model from controlled physical recordings. These are
// measured category probabilities and curves, not the pedal's hidden RNG.
struct MeasuredGlitchError {
    MeasuredBankRead reader, rightReader;
    struct OctaveRead {
        MeasuredBankRead heads[2];
        float values[2]{};
        bool configured=false;
        void prepare(bool wanted,bool boundary,double speed,const MeasuredBankRead& left,
                     const MeasuredBankRead& right) {
            if(wanted && (boundary || !configured)) {
                for(int ch=0;ch<2;++ch) {
                    const auto& source=ch ? right : left;
                    heads[ch]=source;
                    heads[ch].state(speed*source.ratio,speed*source.deviation,source.tau,source.windowFactor);
                }
            }
            configured=wanted;
        }
        template<class Read>
        void play(bool stereo,const Read& read) {
            if(!configured)return;
            values[0]=read(heads[0],0);
            values[1]=stereo ? read(heads[1],1) : values[0];
        }
    } lowOctave,highOctave;
    uint32_t rightSeed=0x279d5b31u;
    float rightSample=0;
    bool rightActive=false;
    struct TimingCell {int index=-1;bool usePending=false;};
    TimingCell timingCells[2];
    std::vector<float> captured;
    uint32_t seed=0xa39247b1u;
    uint32_t typeSeed=0x90c7e531u;
    // Interpolate from the panel type to the manual's equal three-way mixture.
    // One uniform draw keeps type selection independent of playback speed.
    static int blendedType(int panel,float blend,float rank) {
        const float alternate=blend/(3.f*127.f);
        if(rank<alternate)return (panel+1)%3;
        if(rank<2.f*alternate)return (panel+2)%3;
        return panel;
    }
    uint64_t generation[2]{0,0},copiedGeneration=0;
    int copiedBank=-1,validSamples=0,lastType=-1;
    int phraseOrigin=0;
    double writeFrontier=-1;
    double handoffBody=0, handoffBrightness=0;
    bool handoffMeasured=false;
    void measureHandoff(float fs) {
        const int n=std::min(validSamples,int(.040f*fs));
        double energy=0, difference=0;
        // Locate the portion that was still ringing when this bank was written.
        for(int i=1;i<n;++i){
            const double v=captured[i], d=v-captured[i-1];
            energy+=v*v; difference+=d*d;
        }
        const double rms=std::sqrt(energy/std::max(1,n));
        int last=validSamples;
        while(last>0 && std::abs(captured[last-1])<std::max(.00002,.04*rms))--last;
        handoffBody=last/fs;
        handoffBrightness=std::sqrt(difference/std::max(1.e-15,energy))*fs/48000.;
        handoffMeasured=true;
    }
    bool finishWriteBlend=false;
    int outgoingBank=-1;
    uint64_t outgoingGeneration=0;
    uint64_t lastCycle=0;
    double phase=0,period=.5,span=.4744;
    float ratio=1,factor=1,glideDeviation=0,glideTau=.03f;
    struct Condition {float gate=-1,rate=31250,recoveryRank=-1,openingRank=.5f,previousOpeningRank=.5f;bool full=false;};
    Condition condition[2];
    float terminalReopening=0;
    // An occasional secondary event has its own draws and gate memory.
    // Exchange histories only at a repeat boundary; audio buffers stay put.
    uint32_t alternateLeftSeed=0x82f149a3u, alternateRightSeed=0x23e8b4f1u;
    int alternateLastType=-1;
    Condition alternateCondition[2];
    float alternateReopening=0;
    bool usingAlternateHistory=false;
    void exchangeDrawHistories() {
        std::swap(seed,alternateLeftSeed);
        std::swap(rightSeed,alternateRightSeed);
        std::swap(lastType,alternateLastType);
        std::swap(condition,alternateCondition);
        std::swap(terminalReopening,alternateReopening);
        usingAlternateHistory=!usingAlternateHistory;
    }

    float returnAfterCut=0.f;

    bool softFirstCondition=false,conditionOnsetWindow=false;
    int openConditionChannel=-1;
    bool initialized=false,sounding=false,frameHasError=false;
    static float draw(uint32_t& state) {
        state^=state<<13;state^=state>>17;state^=state<<5;
        return (state>>8)*(1.f/16777216.f);
    }
    static float sigmoid(float x){return 1.f/(1.f+std::exp(-x));}
    void prepare(float fs){captured.assign(int(std::ceil(10*fs))+4,0);}
    void recordStarted(int bank){++generation[bank];}
    static float playback(float amount,uint32_t& state) {
        const int e=std::clamp(int(std::lround(amount)),0,127);const float u=draw(state);float cdf=0;
        // Magnitudes at 127 across 236 decoded pedal channel-repeats.
        // The independent stereo held note adds 106 observations to the
        // earlier 130. Split each magnitude over the two read directions.
        static constexpr float high[]={.5f/236,.5f/236,15.f/236,15.f/236,18.f/236,18.f/236,39.5f/236,39.5f/236,45.f/236,45.f/236};
        const auto weight=[&](int i){
            const float p=onwardMeasured::playback[std::min(e,64)][i];
            return e<=64?p:p+(high[i]-p)*(e-64.f)/63.f;
        };
        // Reduce octave-up reads slightly at the player's request. Transfer
        // that weight to the reciprocal speed in the same read direction.
        constexpr float upTrim=.08f;
        for(int i=0;i<10;++i){
            float p=weight(i);
            if(i==2 || i==3 || i==6 || i==7)p+=upTrim*weight(i+2);
            if(i==4 || i==5 || i==8 || i==9)p*=1-upTrim;
            cdf+=p;if(u<cdf || i==9)return onwardMeasured::playbackRatios[i];
        }
        return 1;
    }
    static float recoveryMs(float error,float u) {
        int hi=1;while(hi<14 && onwardMeasured::durationLevels[hi]<u)++hi;
        const float loU=onwardMeasured::durationLevels[hi-1],hiU=onwardMeasured::durationLevels[hi];
        const float fraction=(u-loU)/std::max(.00001f,hiU-loU);
        auto value=[&](int band){return onwardMeasured::duration[band][hi-1]+fraction*(onwardMeasured::duration[band][hi]-onwardMeasured::duration[band][hi-1]);};
        if(error<=8)return value(0);if(error>=56)return value(3);
        int band=error<24?0:error<40?1:2;
        const float x=(error-onwardMeasured::durationCenters[band])/16.f;
        return value(band)+x*(value(band+1)-value(band));
    }
    static void setPlayback(float e,uint32_t& state,float& ratio,float& glideDeviation,float& glideTau) {
        ratio=playback(e,state);
        const float speed=std::abs(ratio);
        if(speed==2 && draw(state)<3.f/105.f){
            static constexpr float deviations[]={.4165f,.3586f,.3559f},times[]={.02723f,.01912f,.02392f};
            const int i=std::min(2,int(draw(state)*3));glideDeviation=speed*deviations[i];glideTau=times[i];
        }else if(speed==4 && draw(state)<9.f/99.f){
            static constexpr float deviations[]={.2583f,.3794f,.1993f,.1669f,.1672f,.2101f,.2013f,.2261f,.1260f};
            static constexpr float times[]={.02113f,.02999f,.02835f,.02335f,.02341f,.02968f,.02815f,.03189f,.01842f};
            const int i=std::min(8,int(draw(state)*9));glideDeviation=speed*deviations[i];glideTau=times[i];
        }
    }
    static float timingWindow(float error,uint32_t& state,double span,bool spread,bool userFade=false) {
        const float chance=std::min(1.f,onwardMeasured::timingP64*std::pow(error/64.f,onwardMeasured::timingExponent));
        if(draw(state)>=chance)return 1.f;
        const float u=draw(state);
        // On the pedal sixteenths are possible at noon but uncommon: 2
        // of 79 subdivided channel-repeats (162 including uncut repeats).
        // Under USER at 127 the first long take gave 20/17/13/22
        // half/quarter/eighth/sixteenth cuts. The independent take gave
        // 16/19/14/19. Other FADE positions retain their measured endpoints.
        if(spread && span/16. >= .0082+.014) {
            const float below=std::min(error/64.f,1.f);
            const float above=std::clamp((error-64.f)/63.f,0.f,1.f);
            auto weight=[&](float low,float noon,float high){
                const float base=low+below*(noon-low);
                return base+above*(high-base);
            };
            const float half=weight(.375f,24.f/79.f,userFade?20.f/72.f:.25f);
            const float quarter=weight(.375f,27.f/79.f,userFade?17.f/72.f:.25f);
            const float sixteenth=weight(0.f,2.f/79.f,userFade?22.f/72.f:.125f);
            if(u<half)return .5f;
            if(u<half+quarter)return .25f;
            return u<1-sixteenth?.125f:.0625f;
        }
        return u<.375f?.5f:u<.75f?.25f:.125f;
    }
    // Quantiles of partial-beat recoveries from the two high USER takes at
    // 120 BPM. Express the gated interval as a fraction of the repeat.
    static float highConditionDelay(float u,bool maximum) {
        static constexpr float levels[]{0,.1f,.25f,.5f,.75f,.9f,1};
        static constexpr float at104[]{57,86,131,189,272,317,413};
        static constexpr float at127[]{77,113,144,246,336,404,451};
        const float* curve=maximum?at127:at104;
        const int i=int(std::lower_bound(levels+1,levels+6,u)-levels);
        const float fraction=(u-levels[i-1])/(levels[i]-levels[i-1]);
        return (curve[i-1]+fraction*(curve[i]-curve[i-1]))/500.f;
    }
    void conditionState(float e,Condition& state,uint32_t& rng,bool userFade,float leftRank=-1) {
        const bool wasFull=state.full;
        const float previousOpening=state.openingRank;
        const float previousRate=state.rate;
        state={};
        const bool highUser=userFade && e>64;
        const float x=highUser?1.f:e/64.f;
        const auto& p=onwardMeasured::conditionGate;
        float partial=p[0]*std::pow(x,p[1]),full=p[2]*std::pow(x,p[3]);
        if(partial+full>.97f){const float scale=.97f/(partial+full);partial*=scale;full*=scale;}
        const float originalFull=full;
        if(wasFull)full=sigmoid(std::log(std::max(1.e-7f,full)/std::max(1.e-7f,1-full))+p[4]);
        partial*=(1-full)/std::max(.0001f,1-originalFull);
        const float blend=std::clamp((e-64.f)/40.f,0.f,1.f);
        const float upper=std::clamp((e-104.f)/23.f,0.f,1.f);
        if(highUser) {
            // High ERROR still leaves some beats completely open. Model the
            // probability after a silent beat separately from other beats.
            const float targetFull=wasFull ? .30f-.06f*upper : .21f+.04f*upper;
            const float targetOpen=.16f-.07f*upper;
            partial+=blend*(1-targetFull-targetOpen-partial);
            full+=blend*(targetFull-full);
        }
        const float u=draw(rng);
        // Counter the tendency of the gated output to repeat the last
        // audible length. Keep gate probabilities and colour draws intact.
        state.previousOpeningRank=previousOpening;
        state.openingRank=std::clamp(u-.43f*(previousOpening-.5f),0.f,1.f);
        state.full=u<full;
        if(state.full)state.gate=float(period);
        else if(u<full+partial) {
            float rank=draw(rng);
            if(highUser && leftRank>=0) {
                // Conditional quantile for two uniform ranks. Link the
                // timing of partial recoveries without narrowing either ear's
                // delay range or drawing a different distortion sequence.
                const float coupling=blend*(-.5f+1.12f*upper);
                const float k=coupling*(1.f-2.f*leftRank);
                const float base=1.f+k;
                rank=2.f*rank/(base+std::sqrt(std::max(0.f,base*base-4.f*k*rank)));
            }
            state.recoveryRank=rank;
            state.gate=std::clamp(recoveryMs(std::min(e,64.f),rank)*.001f-.0281f,0.f,float(period));
            if(highUser) {
                const float a=highConditionDelay(rank,false), b=highConditionDelay(rank,true);
                state.gate+=blend*(float(period)*(a+upper*(b-a))-state.gate);
            }
        }
        const auto& r=onwardMeasured::conditionRate;float prob[2]{};
        for(int k=0;k<2;++k){const int i=k*3;const float base=sigmoid(-r[i+1]/r[i+2]);prob[k]=r[i]*(sigmoid((std::min(e,64.f)-r[i+1])/r[i+2])-base)/(sigmoid((64-r[i+1])/r[i+2])-base);}
        const float rateDraw=draw(rng);int divisor=rateDraw<prob[0]?2:rateDraw<prob[0]+prob[1]?3:1;
        if(highUser) {
            // Relative frequencies of identifiable sample-hold images on the
            // marked sustained notes. Bin 1 includes unresolvable images.
            constexpr float at104[]{40,0,7,15,8,0,0,0,0,0};
            constexpr float at127[]{19,0,8,8,5,4,3,6,4,4};
            // Mild persistence only at the upper end; reuse this draw so
            // colouring cannot alter the existing gate sequence.
            const float memory=.12f*upper;
            const int previous=std::clamp(int(std::lround(31250.f/previousRate)),1,10);
            if(rateDraw<memory && previousRate>=3125.f) {
                divisor=previous;
            } else {
                const float retained=previousRate>=3125.f?memory:0.f;
                const float rank=(rateDraw-retained)/(1.f-retained);
                float sum=0;
                divisor=1;
                for(int d=1;d<=10;++d) {
                    // Use the same ordering as the lower-range random draw:
                    // mild rate reduction first, then clean at the upper end.
                    const int bin=d%10+1;
                    const float low=bin==2?prob[0]:bin==3?prob[1]:bin==1?1-prob[0]-prob[1]:0;
                    const float high=(1-upper)*at104[bin-1]/70.f+upper*at127[bin-1]/61.f;
                    sum+=low+blend*(high-low);
                    if(rank<sum){divisor=bin;break;}
                }
            }
        } else if(e>64 && rateDraw<prob[0]+prob[1]+.46f*(e-64.f)/63.f) {
            // FAST/SLOW at maximum ERROR show several hold rates on the
            // marked chord. Do not collapse every reduced repeat to 500 Hz.
            constexpr int choices[]{4,5,6,8,9,10,12};
            constexpr float cumulative[]{.05f,.09f,.15f,.23f,.43f,.65f,1.f};
            const float depth=(e-64.f)/63.f;
            const float rank=rateDraw/(prob[0]+prob[1]+.46f*depth);
            const int i=int(std::lower_bound(cumulative,cumulative+6,rank)-cumulative);
            divisor=std::max(1,int(std::lround(divisor+depth*(choices[i]-divisor))));
        }
        state.rate=31250.f/divisor;
    }
    float channelRate(int channel) const {return condition[rightActive?channel:0].rate;}
    void choose(float amount,int type,bool spread,bool userFade) {
        ratio=factor=1;glideDeviation=0;glideTau=.03f;
        if(type!=1 || lastType!=1 || amount<=0){
            condition[0]=condition[1]={};terminalReopening=0;
        }
        lastType=type;
        if(amount<=0)return;
        const float e=std::clamp(amount,0.f,127.f);
        if(type==0)factor=timingWindow(e,seed,span,spread,userFade);
        else if(type==1) {
            // The last weak return can reopen both channels even when one
            // channel only exposed the very end of the preceding fragment.
            const float recordedBody=handoffMeasured ? float(handoffBody) : 0.f;
            const auto coverage=[&](int ch){
                if(recordedBody<=0.f)return 0.f;
                return std::clamp((recordedBody-std::max(0.f,condition[ch].gate))/recordedBody,0.f,1.f);
            };
            const float leftExposure=coverage(0);
            const float rightExposure=coverage(spread ? 1 : 0);
            const float partialExposure=leftExposure*(1.f-rightExposure)+rightExposure*(1.f-leftExposure);
            const bool openPair=condition[0].gate<0 && condition[1].gate<0;

            conditionState(e,condition[0],seed,userFade);
            if(spread)conditionState(e,condition[1],rightSeed,userFade,condition[0].recoveryRank);
            else condition[1]=condition[0];
            const bool reopened=spread && condition[0].gate<0 && condition[1].gate<0;
            if(reopened)terminalReopening=partialExposure;
            else if(!openPair)terminalReopening=0;
        } else setPlayback(e,seed,ratio,glideDeviation,glideTau);
    }
    void chooseRight(float amount,int type,bool userFade,bool reverseTiming) {
        if(amount<=0)return;
        if(type==0) {
            rightReader.state(reverseTiming ? -1 : 1,0,.03,timingWindow(amount,rightSeed,span,true,userFade));
        } else if(type==2) {
            float speed=1,deviation=0,tau=.03f;
            setPlayback(amount,rightSeed,speed,deviation,tau);
            rightReader.state(speed,deviation,tau);
        }
    }
    float tick(const ReverseCapture& a,const ReverseCapture& b,GlitchCycle& clock,float fs,float amount,int type,bool enabled,bool spread=false,int mutedBodySustain=-1,bool bodyReplacement=false,bool reverse=false,float blend=0,bool wantHigh=false,bool wantLow=false,bool preservePrimaryDraws=false) {
        const int primaryType=type;
        phase=std::max(0.,clock.readPosition/fs);
        int repeat=clock.repeats;
        uint64_t readCycle=clock.packetClock.count;
        // For the fully recorded noon tail, read the same bank slightly ahead
        // of the main grid. Leave the final quiet fragment on the main grid.
        if(mutedBodySustain>=4 && amount<104 && clock.playing>=0 && !clock.pending){
            const double slice=clock.period/fs;
            const double lead=std::min(.023,.046*slice)*MeasuredBankRead::curve((104.-amount)/40.);
            const bool next=phase+lead>=slice;
            const int nextRepeat=repeat+int(next);
            if(nextRepeat>=mutedBodySustain-2 && nextRepeat<=mutedBodySustain+3){
                phase+=lead;
                if(next){phase-=slice;++readCycle;++repeat;}
            }else if(next && repeat==mutedBodySustain+3){
                phase=slice; // Finish the advanced read before restoring normal timing.
            }
        }
        highOctave.values[0]=highOctave.values[1]=0.f;
        lowOctave.values[0]=lowOctave.values[1]=0.f;
        const bool boundary=!initialized || readCycle>lastCycle;
        if(usingAlternateHistory && (boundary || !enabled))exchangeDrawHistories();
        if(enabled && amount>0 && blend>0) {
            if(boundary && clock.playing>=0)type=blendedType(type,blend,draw(typeSeed));
            else if(!boundary)type=lastType;
        } else if(usingAlternateHistory) {
            type=lastType;
        }
        const bool reverseTiming=reverse && type==0;
        if(boundary){
            lastCycle=readCycle;
            // A late one-sided cut can hide the ringing replacement completely.
            // Carry its recovery into the next open reads of this bank.
            const bool sameBank=enabled && bodyReplacement && clock.playing>=0 &&
                copiedBank==clock.playing && copiedGeneration==generation[clock.playing];
            const bool lateCut=sameBank && lastType==1 && type==1 && spread &&
                clock.slow && !clock.userFade && amount<104 && clock.releaseProgress[clock.playing]>0. &&
                condition[0].gate>.75*period && condition[1].gate>=0;
            if(lateCut){
                // The underside of a nearly open envelope needs no makeup.
                const float gain=clock.slowGain(clock.playing);
                returnAfterCut=float(MeasuredBankRead::curve((.75f-gain)/.25f));
            }else{
                returnAfterCut=sameBank ? .65f*returnAfterCut : 0.f;
            }
        }
        if(!enabled){returnAfterCut=0;terminalReopening=0;conditionOnsetWindow=false;initialized=false;sounding=false;rightActive=false;rightSample=0;outgoingBank=-1;return 0;}
        if(boundary) {
            timingCells[0]=timingCells[1]={};
            initialized=true;period=std::max(.001,clock.period/fs);// Unsynchronised TIMING subdivides the full captured interval.
            span=std::max(1./fs,period-clock.sliceGapSeconds);
            frameHasError=amount>0;
            // Choose once per repeat. Keep the accepted 500 ms / low ERROR
            // handoff intact; changing a knob never cuts an in-flight blend.
            finishWriteBlend=type!=2 || (type==2 && (std::abs(period-.5)>.001 || amount>64));
            {
                span=std::min(span,double(MeasuredBankRead::maximumCaptureMs)*.001);
                if(clock.playing>=0) {
                    const double recorded=clock.readSpan/fs;
                    if(recorded>0 && recorded<span-.001)span=recorded;
                }
            }
            // A quickly damped isolated USER capture can miss its first grid
            // slot at listening level. Retain its quiet attack and both rate draws.
            softFirstCondition=false;
            openConditionChannel=-1;
            const int bank=clock.playing;
            conditionOnsetWindow=type==1 && amount>0 && clock.userFade && clock.clockLocked && bank>=0 &&
                clock.repeats<=1 && clock.fromSilence[bank] && clock.sustainedCapture[bank];
            if(preservePrimaryDraws && type!=primaryType) {
                // Advance the same primary choices as BLEND zero. The
                // secondary event then configures the audible reader below.
                choose(amount,primaryType,spread,clock.userFade);
                if(spread)chooseRight(amount,primaryType,clock.userFade,reverse && primaryType==0);
                exchangeDrawHistories();
            }
            if(conditionOnsetWindow) {
                uint32_t onsetSeed=(seed^rightSeed)*0x9e3779b9u+0x975dbfb5u;
                const float strength=std::clamp(amount/64.f,0.f,1.f);
                const float rank=draw(onsetSeed);
                if(clock.repeats==0)softFirstCondition=rank<.95f*strength;
                else if(rank<.32f*strength)
                    openConditionChannel=spread && draw(onsetSeed)>.5f ? 1 : 0;
            }
            reader.outerFall=spread && clock.userFade ? .0142 : .016;
            reader.configure(fs,0,span);reader.frameSeconds=period;choose(amount,type,spread,clock.userFade);reader.state(reverseTiming ? -ratio : ratio,glideDeviation,glideTau,factor);
        }
        if(spread) {
            if(boundary || !rightActive) {
                rightReader=reader;
                if(boundary)chooseRight(amount,type,clock.userFade,reverseTiming);
            }
            rightActive=true;
        } else {
            rightActive=false;
        }
        // Pitch the recorded phrase inside the current event. Rereading the
        // processed wet stream can splice the previous event into this one.
        const auto& rightHead=rightActive ? rightReader : reader;
        highOctave.prepare(wantHigh,boundary,2.,reader,rightHead);
        lowOctave.prepare(wantLow,boundary,.5,reader,rightHead);
        // A new recording progressively replaces the previous phrase. On a
        // PLAYBACK handoff a reverse or fast head can still reach old material.
        const int needed=std::max(2,int(std::ceil(span*fs)));
        const int bank=clock.playing;
        if(bank>=0) {
            const auto& source=bank==0?a:b;
            if(boundary && (copiedBank!=bank || copiedGeneration!=generation[bank])) {
                outgoingBank=sounding && copiedBank!=bank ? copiedBank : -1;
                outgoingGeneration=copiedGeneration;
                std::fill_n(captured.data(),std::min(int(captured.size()),needed+2),0.f);
                validSamples=0;writeFrontier=-1;handoffMeasured=false;terminalReopening=0;copiedBank=bank;copiedGeneration=generation[bank];
                phraseOrigin=0;
            }
            // Effects act on the interval already heard in the clean repeat.
            // Keep that origin with this completed bank when ERROR turns up.
            if(boundary && (clock.phraseRead || source.noteAtStart!=clock.packetNote || clock.slow)) {
                const int published=clock.phraseRead && !source.writing
                    ? std::min(clock.phraseOrigin,source.continuation) : 0;
                if(phraseOrigin!=published) {
                    phraseOrigin=published;
                    validSamples=0;
                }
            }
            const bool shifted=phraseOrigin>0 && source.continuation>=phraseOrigin && !source.writing;
            const int available=std::min({int(captured.size()),shifted ? source.length : source.available(),needed+1});
            if(copiedBank==bank && copiedGeneration==generation[bank] && available>validSamples) {
                if(shifted) {
                    std::copy_n(source.tape.data()+phraseOrigin+validSamples,available-validSamples,captured.data()+validSamples);
                    // Linear and cubic reads can look beyond the last valid sample.
                    std::fill(captured.begin()+available,captured.begin()+std::min(available+3,int(captured.size())),0.f);
                } else
                    source.copyRange(validSamples,available,captured.data()+validSamples);
                validSamples=available;
            }
            if(validSamples<needed)writeFrontier=validSamples;
            else if(!finishWriteBlend)writeFrontier=-1;
            else if(writeFrontier>=0) {
                // Let a read head already blending old and new material finish
                // its crossfade when the writer commits the last stored sample.
                writeFrontier=std::max(writeFrontier+1.,double(validSamples));
                if(writeFrontier>=needed+fs*.068)writeFrontier=-1;
            }
        }
        sounding=bank>=0 && validSamples>=2;
        if(!sounding){rightSample=0;return 0;}
        const ReverseCapture* previous=nullptr;
        if(outgoingBank>=0 && generation[outgoingBank]==outgoingGeneration)
            previous=outgoingBank==0?&a:&b;
        const float bankGain=clock.slowBlend>0 ? 1.f+clock.slowBlend*(clock.slowGain(bank)-1.f) : 1.f;
        const float takeover=clock.conditionSwell ? clock.takeover[bank] : 1.f;
        const float wetGain=(softFirstCondition ? .40f : 1.f)*bankGain*takeover;
        // A delayed or softened return already has an attack scheduled for
        // that ear. Only an open return gets the extra USER onset curve.
        float openGain=wetGain;
        if(clock.userFade && clock.slowBlend>0 && clock.fromSilence[bank] && !softFirstCondition) {
            const float fullRise=(1.f+clock.slowBlend*(clock.slowGain(bank,true)-1.f))*takeover;
            const auto& source=bank==0 ? a : b;
            openGain+=source.soundingFraction(clock.recordedSpan[bank])*(fullRise-wetGain);
        }
        const float oldGain=clock.slowBlend>0 && previous ? clock.slowBlend*clock.slowGain(outgoingBank)*(clock.conditionSwell ? clock.takeover[outgoingBank] : 1.f)*(1.f-takeover*clock.slowRise(bank)) : 0.f;
        // A damped replacement can carry a full body underneath a much shorter
        // exposed ending. Crossfade the read within each repeat; the write,
        // beat choice, and the stored waveform are left to their usual paths.
        const bool partial=bodyReplacement && amount<104 && previous;
        if(partial && !handoffMeasured && validSamples>=needed)measureHandoff(fs);
        const double partialWeight=partial && handoffMeasured
            ? MeasuredBankRead::curve((handoffBody/period-.2)/.2)*
              MeasuredBankRead::curve((.94-handoffBody/period)/.14)*
              MeasuredBankRead::curve((104.-amount)/40.) : 0.;
        const double brightReplacement=partialWeight*MeasuredBankRead::curve((handoffBrightness-.083)/.014);
        if(bank>=0)clock.replacementHold[bank]=float(brightReplacement);
        const bool timingHandoff=lastType==0 && !clock.slow && clock.pending && clock.newest!=bank;
        auto read=[&](const MeasuredBankRead& head,int channel){
            auto reveal=[&](float fresh,float old,float gate,double position){
                if(partialWeight>0.){
                    const double brightness=MeasuredBankRead::curve((handoffBrightness-.060)/.053);
                    // The existing Condition recovery varies between repeats. Reuse its
                    // timing so the handoff keeps the same pattern of variation.
                    const double recovery=std::clamp(double(condition[channel].gate)/period,0.,1.);
                    const double nominal=period*(.12+.26*brightness)*(.84+.46*recovery);
                    // On a bright ringing replacement the per-ear opening
                    // spans much more of the existing Condition sweep. Use
                    // the gate decision already made for this beat.
                    const double brightBody=MeasuredBankRead::curve((handoffBrightness-.083)/.014);
                    const double rank=condition[channel].openingRank;
                    // Keep the established long and middle openings on their original beats.
                    // As the old release runs down, the additional returns expose
                    // a narrower part of the recorded tail.
                    const double early=std::min(1.15,std::max(.30,.14+2.45*rank));
                    const double lateRank=std::clamp(rank+.60*(condition[channel].previousOpeningRank-.5),0.,1.);
                    const double late=std::min(1.13,.255+.82*lateRank);
                    const double fall=MeasuredBankRead::curve(clock.nominalRelease[bank]);
                    const double ringing=handoffBody*(early+fall*(late-early));
                    const double exposed=nominal+brightBody*(ringing-nominal);
                    const double edge=std::max(.004,.046*period);
                    const double start=handoffBody-exposed;
                    const float covered=float(partialWeight*(1.-MeasuredBankRead::curve((position-start)/edge)));
                    fresh*=1.f-covered;

                }
                return readHead(head,previous,fs,fresh,old,gate,position);
            };
            if(timingHandoff && head.windowFactor<1 && phase<head.activeSpan){
                auto& latch=timingCells[channel];
                const int cell=int(phase/head.windowSpan);
                if(cell!=latch.index){
                    const double elapsed=(phase-cell*head.windowSpan)*fs;
                    latch.index=cell;
                    const double cellFrames=head.windowSpan*fs;
                    const double lead=2.+.002*cellFrames; // Keep ahead of the clock's maximum drift correction.
                    latch.usePending=cell>0 && clock.recordedSpan[clock.newest]>=cellFrames+2 &&
                        double(clock.frame-clock.writeFrame[clock.newest])>=elapsed+lead;
                }
                // Each side may have a different subdivision. Publish the
                // new material at that side's next seam, on the same clock.
                if(latch.usePending){
                    const auto& pending=clock.newest==0?a:b;
                    return 1.2f*head.sample(pending.samples(),phase);
                }
            }
            float recovery=channel==openConditionChannel ? -1.f : condition[channel].gate;
            double sourcePhase=phase;
            float level=1.f;
            if(mutedBodySustain>=4 && repeat>=mutedBodySustain-3){
                // The last two audible reads arrive late within their beats.
                // The intervening repeats fall close to the noise floor.
                const int remaining=mutedBodySustain-repeat;
                if(remaining==3 || remaining==0){
                    sourcePhase-=.25*period;
                    recovery=std::max(recovery,float(.34*period));
                    level=float(MeasuredBankRead::curve((period-phase)/.01));
                }else level=.065f;
            }
            const float freshGain=recovery>=0.f ? wetGain : openGain;
            const float normal=level*reveal(freshGain,oldGain,recovery,sourcePhase);
            if(mutedBodySustain<4 || amount>=104 || repeat<mutedBodySustain-3)return normal;
            // Near noon a partially filled bank can return for several beats. Keep
            // the initial gap and let complete Condition cuts interrupt the phrase.
            const int tailBeat=repeat-(mutedBodySustain-3);
            const bool lateRecovery=condition[0].gate>.75*period && condition[1].gate>=0;
            const bool cut=tailBeat==0 || lateRecovery;
            float tail=0.f;
            // During the ringing part of a stereo handoff, let the other
            // side finish its own partial opening across a full-channel cut.
            const float ringing=float(brightReplacement)*
                float(MeasuredBankRead::curve((.75f-wetGain)/.25f))*
                float(MeasuredBankRead::curve((wetGain-.015f)/.035f));
            const float audibleSide=cut && tailBeat>0 && spread && condition[channel].gate<period-.001
                ? ringing : 0.f;
            // A full left cut with a recovering right gate can still expose
            // the same recorded chord in both ears. Preserve the stereo heads'
            // timing and open against the recorded body of this replacement.
            const bool stereoReturn=cut && tailBeat>0 && spread && ringing>0.f &&
                condition[0].gate>=period-.001 && condition[1].gate>=0 &&
                condition[1].gate<period-.001;
            if(stereoReturn || !cut || audibleSide>0.f){
                const float gate=condition[channel].gate;
                const float closing=float(MeasuredBankRead::curve((.30f-wetGain)/.16f));
                float gateScale=.30f;
                if(repeat<=mutedBodySustain+3){
                    // As the bank fades, reveal more of the recorded attack.
                    gateScale=.15f*wetGain;
                }
                // The low-level handoff stops helping a late Condition gate open.
                // Let each channel finish recovering on its own beat.
                const float terminal=float(brightReplacement*MeasuredBankRead::curve((.01-wetGain)/.005));
                const float recoveryScale=gateScale+terminal*(1.f-gateScale);
                const float opening=gate>=period-.001 ? gate : std::max(recoveryScale*gate,float(.30*period)*closing);
                // Keep a stereo reopening from extending an already exhausted
                // replacement. Fade it from its current level, retaining the
                // ordinary gate timing while there is still body to read.
                const float exhausted=float(MeasuredBankRead::curve((.0045-wetGain)/.0015));
                const float reopenTrim=1.f-float(brightReplacement)*exhausted*terminalReopening;
                // The middle of the release carries the chord under the reopening.
                // Taper the lift to unity at the quiet end of the envelope.
                const float recoveryBody=float(brightReplacement)*returnAfterCut*
                    float(MeasuredBankRead::curve((wetGain-.015f)/.035f));
                const float fresh=std::sqrt(wetGain)*reopenTrim*(1.f+.38f*recoveryBody);
                if(stereoReturn){
                    // Longer right recovery leaves more of the left body audible.
                    // Both offsets follow this bank and this repeat's gate.
                    const float rightDelay=condition[1].gate;
                    const float onset=channel==0
                        ? std::max(0.f,float(.70*handoffBody)-rightDelay)
                        : .875f*rightDelay;
                    tail=ringing*readHead(head,previous,fs,fresh,oldGain,onset,phase);
                }else{
                    tail=reveal(fresh,oldGain,opening,phase);
                    if(cut)tail*=audibleSide;
                }
            }
            const float noon=float(MeasuredBankRead::curve((104.f-amount)/40.f));
            return normal+noon*(tail-normal);
        };
        highOctave.play(rightActive,read);
        lowOctave.play(rightActive,read);
        const float left=read(reader,0);
        rightSample=rightActive?read(rightReader,1):left;
        return left;
    }
    float readHead(const MeasuredBankRead& head,const ReverseCapture* previousBank,float fs,float wetGain,float oldGain,float gateDelay,double readPhase) const {
        double sourcePosition=0,envelope=0;
        const bool pedalGrid=rightActive && std::abs(head.ratio)<1.;
        float value=head.sample(captured,readPhase,&sourcePosition,&envelope,pedalGrid);
        if(writeFrontier>=0 && sourcePosition>=0) {
            const double gap=float(writeFrontier)/fs-sourcePosition;
            const double closing=head.ratio>1?head.ratio-1:head.ratio<0?1-head.ratio:0;
            const float fresh=closing>0 ? float(MeasuredBankRead::curve(gap/(.0135*closing))) : float(gap>=1./fs);
            float previous=0;
            if(fresh<1 && previousBank) {
                const auto& old=*previousBank;
                const double point=sourcePosition*fs;
                const double margin=pedalGrid ? fs/31250.+2. : 1.;
                if(point+margin<old.available())
                    previous=float(envelope)*head.readSource(old.samples(),sourcePosition,pedalGrid);
            }
            value=fresh*value+(1-fresh)*previous;
        }
        value*=wetGain;
        if(previousBank && oldGain>0 && sourcePosition>=0 && sourcePosition*fs+2<previousBank->available())
            value+=oldGain*float(envelope)*head.readSource(previousBank->samples(),sourcePosition,pedalGrid);
        if(gateDelay>=0)value*=std::clamp(float((phase-gateDelay)/.0033),0.f,1.f);
        return 1.2f*value;
    }
};
