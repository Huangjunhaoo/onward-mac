#pragma once
#include "FirmwareRead.hpp"

// The host still supplies the capture, event and output handoff used by 0.2.30.
// Advance the verified forward dual-window reader on the internal Glitch clock.
struct PlaybackSlice {
    static constexpr double tickRate=31250.;
    onward::GlitchRead reader;
    double elapsed=0;
    int length=0, lastBank=-1;
    uint64_t lastEvent=0, lastPacket=0;
    float mix=0, sample=0, prior=0, current=0;
    bool reading=false;

    float tick(bool enabled, uint64_t event, const GlitchCycle& cycle,
               const ReverseCapture& a, const ReverseCapture& b, double ratio,
               float factor, float edgeMs, float fs, float previous) {
        // This adapter covers full-rate external-edge forward playback.
        // Sub-804 windows require another firmware event selection.
        const int base=std::clamp(int(std::lround(edgeMs*tickRate/1000.))-800,1000,32766);
        const int requestedLength=int(base*factor);
        const bool active=enabled && cycle.playing>=0 && ratio>0 && requestedLength>=804
            && std::min(cycle.readSpan,cycle.packetPeriod)>=2.;
        if(!active && mix==0.f) { reading=false; return previous; }

        const float joinStep=1.f/(.003f*fs);
        mix=std::clamp(mix+(active ? joinStep : -joinStep),0.f,1.f);
        if(active) {
            if(!reading || event!=lastEvent || cycle.packetClock.count!=lastPacket || cycle.playing!=lastBank) {
                reader={}; elapsed=0; prior=current=0; length=requestedLength;
            }
            const auto& bank=cycle.playing==0 ? a : b;
            auto source=[&](int index) {
                const double hostPosition=index*(fs/tickRate);
                float value=bank.read(hostPosition);
                if(bank.writing) {
                    const float fresh=GlitchCycle::smoothCurve((bank.length-1.-hostPosition)/(.003*fs));
                    float old=0;
                    if(cycle.upperOutgoingBank>=0 && cycle.writeFrame[cycle.upperOutgoingBank]==cycle.upperOutgoingWrite)
                        old=(cycle.upperOutgoingBank==0 ? a : b).read(hostPosition);
                    value=old+fresh*(value-old);
                }
                return std::floor(std::clamp(value*32768.f,-32768.f,32767.f))/32768.f;
            };
            elapsed+=tickRate/fs;
            while(elapsed>=1.) {
                elapsed-=1.;
                prior=current;
                current=reader.tick(source,length,float(ratio),true,.5f,true);
            }
            sample=float(prior+elapsed*(current-prior))*cycle.sliceEnvelope*cycle.relockGain;
            lastBank=cycle.playing;lastEvent=event;lastPacket=cycle.packetClock.count;
        }
        reading=active;
        return previous+mix*(sample-previous);
    }
};
