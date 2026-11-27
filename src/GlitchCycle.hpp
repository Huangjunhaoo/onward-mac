#pragma once
#include "PacketClock.hpp"

// The pedal keeps its slice clock running between attacks. A new recording can
// be read at the next boundary while the end of that same slice is still being written.
struct GlitchCycle {
    float sliceEnvelope=1.f;
    float highBankSample=0.f;
    int upperOutgoingBank=-1;
    uint64_t upperOutgoingWrite=0;
    double position = 0, period = 1, readPosition=0;
    int newest = -1, playing = -1, repeats = 0;
    int previousSustain=0;
    bool previousUnlimited=false;
    bool pending = false, started = false;
    float mix = 0;
    bool windowed=false,slow=false,phraseRead=false;
    int phraseOrigin=0;
    bool userFade=false;
    bool ringingInput=false,ringingAtRelease[2]{};
    bool conditionSwell=false,timingSwell=false;
    int userSlices=8;
    bool sustainedCapture[2]{},fromSilence[2]{};
    double userRiseProgress[2]{};
    float replacementHold[2]{},carryRise[2]{}, missedWrite[2]{};
    double nominalRelease[2]{};
    float takeover[2]{1.f,1.f};
    bool extendedRead=false;
    bool previousUserFade=false;
    uint64_t frame=0,writeFrame[2]{};
    double fadeFrames=1,releaseProgress[2]{};
    double sliceGapSeconds=.0256;
    float slowBlend=0;
    static float smoothCurve(double x){x=std::clamp(x,0.,1.);return float(x*x*(3.-2.*x));}
    float slowRise(int bank,bool shapeOpenReturn=false)const{
        double rise=userFade ? userRiseProgress[bank] : double(frame-writeFrame[bank])/fadeFrames;
        if(userFade && carryRise[bank]>0) {
            const double wait=carryRise[bank]*period/std::max(1.,fadeFrames);
            rise=(rise-wait)/std::max(.1,1.-wait);
        }
        const float envelope=smoothCurve(rise);
        if(!fromSilence[bank] || !clockLocked || period<=1)return envelope;
        if(userFade && shapeOpenReturn)return envelope*envelope;
        // A fresh wet swell emerges later than an in-flight bank change.
        // Reach the measured body by the second repeat, including short USER fades.
        const double cycles=double(frame-writeFrame[bank])/period;
        const double shoulder=std::min(2.,fadeFrames/period);
        const double gain=.38+.62*smoothCurve(cycles/shoulder);
        // The first SLOW TIMING bank emerges gradually on both long and short slices.
        const float onset=timingSwell && !userFade ? .17f+.83f*envelope : 1.f;
        return float(gain)*envelope*onset;
    }
    float slowGain(int bank,bool shapeOpenReturn=false)const{
        const double remaining=1.-releaseProgress[bank];
        // An isolated picked bank under USER decays almost linearly in
        // amplitude. Reusing the rise curve buries the last quiet repeats.
        const float releaseGain=userFade && sustainedCapture[bank]
            ? float(remaining) : smoothCurve(remaining);
        // A late partial capture reaches its release shoulder earlier. Leave
        // both ends of the envelope intact and advance its descending portion.
        const double progress=releaseProgress[bank];
        const float partialGain=missedWrite[bank]>0.f
            ? smoothCurve((1.-progress)*(1.-missedWrite[bank]*progress))
            : releaseGain;
        return slowRise(bank,shapeOpenReturn)*partialGain;
    }
    bool clockLocked=false, gridActive=false, gridBoundary=false;
    bool awaitingBeat=false;
    uint64_t clockRevision=0;
    uint64_t cycleNumber=0, firstBankCycle=0;
    float lowBankSample=0.f;
    int lockedNote=-1,publishedNote=-1;
    int64_t previousCell=-1,publishedCell=-1;
    uint64_t publishedEpoch=0;
    double previousPhase=-1;
    double recordedSpan[2]{};
    // Packet geometry is separate from the accepted transport grid. A packet
    // already sourced from a longer take can span the next grid edge.
    PacketClock packetClock;
    uint64_t packetTransport=0;
    const float* noteBeats=nullptr;
    double quarterFrames=24000, readSpan=0, packetPeriod=1, packetStart=0;
    bool protectPacket=false;
    int packetNote=-1;
    float relockGain=1;

    void followClock(double phase,double desiredPeriod,double fs,bool enabled,uint64_t revision,int note,
                     bool external=true,int64_t cell=-1,uint64_t transportEpoch=0) {
        const bool previousSource=clockLocked;
        clockLocked=enabled && external && phase>=0;
        relockGain=1;
        if(!enabled || phase<0){gridActive=gridBoundary=awaitingBeat=false;return;}
        const bool changed=!gridActive || previousSource!=clockLocked || revision!=clockRevision || note!=lockedNote;
        const double target=phase*desiredPeriod;
        const bool crossed=cell>=0 && previousCell>=0 ? cell>previousCell : previousPhase-phase>.5;
        gridBoundary=changed ? target<1. : crossed;
        // A returning F8 may round to the beat the local oscillator just
        // emitted. Start, Continue and locate establish a fresh transport epoch.
        if(gridBoundary && cell>=0 && note==publishedNote && cell==publishedCell &&
           transportEpoch==publishedEpoch)gridBoundary=false;
        if(changed) {
            clockRevision=revision;
            lockedNote=note;
            if(playing<0 && !pending){position=target;period=desiredPeriod;started=true;}
            awaitingBeat=!gridBoundary && (playing>=0 || pending);
        }
        if(gridBoundary) {
            publishedCell=cell;publishedNote=note;publishedEpoch=transportEpoch;
            position=target;
            awaitingBeat=false;
        } else if(awaitingBeat) {
            relockGain=smoothCurve((desiredPeriod-target)/(fs*.005));
        }
        previousPhase=phase;previousCell=cell;
        gridActive=true;
    }

    void captured(int bank, bool singlePass,double spanSamples) {
        fromSilence[bank]=playing<0 && !pending;
        takeover[bank]=1.f;
        missedWrite[bank]=0.f;
        ringingAtRelease[bank]=false;
        sustainedCapture[bank]=false;replacementHold[bank]=0;
        userRiseProgress[bank]=0;
        writeFrame[bank]=frame;nominalRelease[bank]=releaseProgress[bank]=0;recordedSpan[bank]=spanSamples;
        if (singlePass && playing < 0 && !pending && !gridActive) position = 0;
        newest = bank;
        pending = true;
    }

    float tick(ReverseCapture& a, ReverseCapture& b, double wantedPeriod,
               int sustainCount, bool unlimited, float edgeSamples, bool livePlayback=false) {
        ++frame;
        const float blendStep=.375f/std::max(1.f,edgeSamples); // 8 ms at the current rate.
        slowBlend=std::clamp(slowBlend+(slow?blendStep:-blendStep),0.f,1.f);
        if(slowBlend>0) {
            // At 120 BPM the pedal swells from capture over ~3.83 s in
            // every TYPE, even when the next read boundary is elsewhere.
            const double span=std::max(1.,double(wantedPeriod)-edgeSamples*(sliceGapSeconds/.003));
            // Short synchronized slices can retrigger within one continuous swell.
            // Keep its time scale above the individual read interval.
            const double envelopeSpan=conditionSwell ? std::max(span,edgeSamples*(.40/.003)) : span;
            fadeFrames=(userFade ? double(userSlices) : 8.05)*envelopeSpan;
            for(int bank=0;bank<2;++bank){
                // During a fixed SLOW CONDITION swell, short sustain settings still
                // let the attack develop before the bank starts fading out.
                const int hold=std::max(1,sustainCount-1);
                const double shortHold=std::min(8.,2.*hold);
                double releaseAt=conditionSwell ? std::max(double(hold),shortHold)*envelopeSpan : hold*span;
                if(userFade) {
                    // Moving CC28 changes the slope of the envelope that is
                    // already audible. Keep its current level at a band edge.
                    if(!previousUserFade)
                        userRiseProgress[bank]=std::clamp(double(frame-writeFrame[bank])/fadeFrames,0.,1.);
                    else
                        userRiseProgress[bank]=std::min(1.,userRiseProgress[bank]+1./fadeFrames);
                    // An isolated bank starts to release after its rise. A
                    // refreshed bank also keeps its sustain and final repeat.
                    releaseAt=(timingSwell && userSlices==1 ? hold : std::min(hold,userSlices))*span;
                }
                // A still-ringing pluck can keep this same recorded slice audible
                // through the swell. Check at the release edge, without rearming capture.
                const double age=double(frame-writeFrame[bank]);
                const bool syncedSlowTiming=timingSwell && !userFade && clockLocked;
                if(syncedSlowTiming && ringingInput && bank==playing && bank==newest && !unlimited &&
                   age>=releaseAt && age<releaseAt+1.)
                    ringingAtRelease[bank]=true;
                // A renewed bank keeps its sustain beyond the rise, including the final read.
                if((sustainedCapture[bank] && (userFade || timingSwell)) || (syncedSlowTiming && ringingAtRelease[bank])) {
                    const double riseSlices=userFade ? double(userSlices) : 8.;
                    releaseAt=(sustainCount+riseSlices+1)*span;
                }
                const bool nominalFall=!unlimited && double(frame-writeFrame[bank])>=releaseAt;
                nominalRelease[bank]=std::clamp(nominalRelease[bank]+(nominalFall?1.:-1.)/fadeFrames,0.,1.);
                releaseAt+=replacementHold[bank]*fadeFrames;
                const bool release=!unlimited && double(frame-writeFrame[bank])>=releaseAt;
                // Only the low-level end of a ringing replacement needs a longer
                // release. Ease into that slower rate without reopening the gate.
                double releaseStep=1.;
                if(release && replacementHold[bank]>0.f && !userFade && releaseProgress[bank]>.87){
                    const double tail=smoothCurve((releaseProgress[bank]-.87)/.04);
                    releaseStep=1./(1.+2.75*replacementHold[bank]*tail);
                }
                releaseProgress[bank]=std::clamp(releaseProgress[bank]+(release?releaseStep:-1.)/fadeFrames,0.,1.);
            }
        }
        previousUserFade=userFade;
        if(gridActive && playing>=0 && lockedNote!=packetNote && wantedPeriod<packetPeriod)
            protectPacket=true;
        const bool gridEdge = gridActive ? gridBoundary : (!started || position >= period);
        if (gridEdge) {
            if (started && !gridActive) position = std::fmod(position,period);
            started = true;
            ++cycleNumber;
            period = std::max(1., wantedPeriod);
        }
        if(packetClock.step(gridActive,gridEdge,lockedNote,playing>=0,packetTransport)){
            const bool inFlight=protectPacket && playing>=0 && frame-packetStart<readSpan-1.;
            const bool first=pending;
            if(!inFlight){
                if (pending) {
                    upperOutgoingBank=playing!=newest ? playing : -1;
                    if(upperOutgoingBank>=0)upperOutgoingWrite=writeFrame[upperOutgoingBank];
                    playing = newest;
                    firstBankCycle=packetClock.count;
                    extendedRead=false;
                    repeats = 0;
                    pending = false;
                } else if (playing >= 0) {
                    const bool shortened=previousUnlimited || sustainCount<previousSustain;
                    if(livePlayback && !unlimited && shortened && repeats+1>=sustainCount)
                        repeats=sustainCount-1; // Give the edited tail its final complete repeat.
                    else if(repeats<128)++repeats;
                }
                packetStart=packetClock.capturedPhase?double(frame):double(frame)-position;
                packetPeriod=gridActive?wantedPeriod:period;
                packetNote=lockedNote;
                protectPacket=false;
                if(playing>=0){
                    auto& bank=playing==0 ? a : b;
                    const double gap=edgeSamples*(sliceGapSeconds/.003);
                    const bool transition=gridActive && (bank.changedSize || bank.noteAtStart!=lockedNote);
                    const double requested=std::max(1.,wantedPeriod-gap);
                    const double latched=std::max(1.,quarterFrames*bank.beatsAtStart-gap);
                    // The first read binds the range established at capture. Subsequent
                    // reads can expose the backing audio as the control change publishes.
                    const double published=packetClock.mature>=0 ? quarterFrames*noteBeats[packetClock.mature]-gap : requested;
                    const double nextWindow=first ? latched : std::min(requested,std::max(1.,published));
                    bank.openRead(int(requested));
                    // The output gap closes the playback aperture. Choose among the
                    // intervals already written when this repeat is published.
                    phraseOrigin=phraseRead && !transition && !bank.writing
                        ? std::min(bank.bestOrigin,int(std::lround(gap))) : 0;
                    if(transition && first)bank.chooseTail(packetClock.completed==lockedNote);
                    if(transition && !first){
                        if(bank.backing)bank.visibleTail=std::min(int(nextWindow),bank.backing->written);
                    }
                    readSpan=std::max(recordedSpan[playing],double(bank.visibleTail));
                    if(transition)readSpan=std::min(nextWindow,readSpan);
                    if(first && transition && readSpan>wantedPeriod){
                        packetPeriod=readSpan+gap;
                        protectPacket=true;
                    }
                }
            }
            previousSustain=sustainCount;previousUnlimited=unlimited;
            if(playing>=0 && slow && !unlimited && nominalRelease[playing]>=1. && releaseProgress[playing]<1.)
                extendedRead=true;
            if(playing>=0 && !unlimited && (slow ? releaseProgress[playing]>=1.
                                                 : repeats>=sustainCount))playing=-1;
        }

        readPosition=(protectPacket || packetClock.capturedPhase) ? double(frame)-packetStart : position;
        float sample = 0;
        lowBankSample=0.f;
        highBankSample=0.f;
        if (playing >= 0) {
            const auto& bank = playing == 0 ? a : b;
            const int origin=phraseOrigin;
            sample=bank.readPhrase(readPosition,origin);
            if(windowed && !slow) {
                // Split the valid capture between successive reads. Each
                // half keeps the attack and release of its own output beat.
                const double span=std::min(packetPeriod,readSpan);
                const bool secondHalf=((packetClock.count-firstBankCycle)&1u)!=0;
                lowBankSample=bank.readPhrase(.5*(readPosition+(secondHalf?span:0.)),origin);
                // At double speed both passes traverse the valid capture
                // before the output slice ends. The inner splice follows
                // source time, whereas the outer release follows the beat.
                if(span>=2.) {
                    const double distance=2.*readPosition;
                    const double source=distance>=span ? distance-span : distance;
                    const double edgeMs=distance<span ? .016 : .010;
                    const float seam=smoothCurve(std::abs(distance-span)/(edgeSamples*(edgeMs/.003)));
                    float upper=bank.readPhrase(source,origin);
                    const double age=double(frame-writeFrame[playing]);
                    if(bank.writing || age<recordedSpan[playing]+edgeSamples+2.) {
                        // A faster reader can overtake a live write. Ease
                        // back into the still-valid outgoing bank as the
                        // read approaches the write frontier.
                        const double frontier=bank.writing ? bank.length-1. : std::max(bank.length-1.,age);
                        const float fresh=smoothCurve((frontier-source)/edgeSamples);
                        float previous=0.f;
                        if(upperOutgoingBank>=0 && writeFrame[upperOutgoingBank]==upperOutgoingWrite) {
                            const auto& old=upperOutgoingBank==0 ? a : b;
                            previous=old.read(source);
                        }
                        upper=previous+fresh*(upper-previous);
                    }
                    highBankSample=upper*seam;
                }
            }
        }
        const float edge = float(std::min(readPosition, packetPeriod - readPosition));
        const float gain = std::clamp(edge / std::max(1.f, edgeSamples), 0.f, 1.f);
        position += 1.;
        // A short edge window belongs to each slice. The slower phrase gain
        // and per-channel Condition gates are applied separately.
        sliceEnvelope=1.f;
        if(windowed) {
            auto curve=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3.f-2.f*x);};
            const float fs=edgeSamples/.003f;
            const double voicePosition=readPosition+1.;
            double release=packetPeriod-voicePosition-fs*.025f;
            if(playing>=0 && readSpan<packetPeriod-fs*.0266)
                release=readSpan-voicePosition;
            const float riseGain=curve(float(voicePosition)/(fs*.010f));
            const float fallGain=curve(float(release)/(fs*.016f));
            sliceEnvelope=riseGain*fallGain;
            lowBankSample=lowBankSample*1.2f*riseGain*fallGain;
            highBankSample*=1.2f*sliceEnvelope;
            return sample*1.2f*riseGain*fallGain;
        }
        return sample * gain;
    }
};
