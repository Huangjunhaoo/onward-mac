#pragma once
#include "FirmwareRead.hpp"

namespace onward {
struct FreezeClock {
    float x{}, y{}, jitter{}, base{.0000635f};
    float advance(float draw) {
        jitter = float(std::fma(double(draw)-.5-double(jitter), .01, double(jitter)));
        const float delta = float(std::fma(double(jitter), .0005, double(base)));
        x += delta; y += delta;
        if (x >= 1) x = 0;
        if (y >= 1) y = 0;
        return float(std::fma(double(jitter)*jitter, 3.176, .205));
    }
    void selectedFourBeforeOverride() { base += base; }
    void endBlock(float lastCondition) {
        base = float(.0000635+.0001*lastCondition*lastCondition*lastCondition);
    }
};

using FreezeBank = std::array<float,8192>;
struct Head {
    float position{}, step{1}, writeGuard{}, condition{1};
    int length=1000;
    float windowScale{};
    void restart(int samples, float fraction) {
        length=samples;
        windowScale=16384.f*(1.f/(samples+1));
        position=samples*fraction;
    }
    void followWriter(int index, int cursor, bool recording, bool primary) {
        const float radius = primary ? 200.f*std::max(1.f,step) : 200.f;
        const bool near = std::abs(cursor-index)<radius;
        writeGuard = float(std::clamp(double(writeGuard)+(recording && near ? -.005 : .005),0.,1.));
    }
};
// Single held capture. Control/event source is injectable; capture arbitration
// and the RNG calls of the other engine are outside this component.
struct HeldRead {
    FreezeClock clock;
    OctaveState octaveState;
    std::array<float,16384> window;
    std::array<std::array<std::array<Head,16>,2>,2> heads{}; // family, ear, slot
    std::array<float,2> period{}, target{};
    HeldRead() {
        float angle = 0;
        for (float& value : window) {
            value = .5f*(1.f-float(std::cos(double(angle))));
            angle += 0x1.921fb6p-12f;
        }
    }
    template<class Sample, class OnReset>
    std::array<float,2> tick(Sample sampleAt, bool linked, bool nominalSteps,
                              float octave, float draw, OnReset onReset,
                              int writeCursor, bool recording, bool clean) {
        const int count = linked ? 8 : 16;
        const float weight=octaveState.advance(octave,.01);
        const float start = clock.advance(draw);
        for (int ear=0;ear<2;++ear)
            period[ear]=float(std::fma(double(target[ear]-period[ear]),.0001,double(period[ear])));
        std::array<std::array<float,2>,2> sum{};
        for (int slot=0; slot<count; ++slot) {
            for (int family=0; family<2; ++family) {
                const float phase = (family==0 ? clock.x : clock.y) + float(slot)/count;
                const int outer = std::clamp(int((phase-std::floor(phase))*16384),0,16383);
                for (int ear=0; ear<2; ++ear) {
                    auto& h = heads[family][ear][slot];
                    if (!clean && h.windowScale==0.f) h.restart(8192,0.f);
                    if (nominalSteps) h.step = family ? octaveState.nominalStep() : 1.f;
                    h.position += h.step;
                    if (outer==0) {
                        if (family==0 && slot==0) target[ear]=8192.f;
                        const int length=family ? heads[0][ear][slot].length : int(period[ear]);
                        h.restart(length,start);
                        h.step = onReset(family, ear, slot);
                        if (linked && ear==1) {
                            // 0x080012c2..1314 copies X geometry and both
                            // steps. The per-ear collision ramps stay local.
                            const auto& left=heads[family][0][slot];
                            h.step=left.step;h.condition=left.condition;
                            if (family==0) {
                                h.length=left.length;
                                h.position=left.position;
                                h.windowScale=left.windowScale;
                                heads[1][1][slot].step=heads[1][0][slot].step;
                            }
                        }
                    }
                    // SDIV with a zero divisor returns zero on this path. With a
                    // zero-length integer read window its Hann weight is zero.
                    const int sample = h.length ? int(h.position)%h.length : int(h.position);
                    h.followWriter(sample,writeCursor,recording,family==0);
                    if (!h.length || (!linked && (slot%2)!=ear)) continue;
                    const int inner = int(sample*h.windowScale)&16383;
                    const float gain = window[outer]*window[inner]*h.writeGuard*h.condition;
                    sum[family][ear]=std::fma(sampleAt(ear,sample),gain,sum[family][ear]);
                }
            }
        }
        for (int ear=0;ear<2;++ear)
            sum[0][ear]=std::fma(weight,sum[1][ear]-sum[0][ear],sum[0][ear]);
        return sum[0];
    }
};
}
