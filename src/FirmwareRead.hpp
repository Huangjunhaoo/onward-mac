#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// All increments use internal frames or Glitch ticks, never host milliseconds.
namespace onward {
struct WindowCursor {
    float position{}, envelope{};
    bool advance(int length, float step, bool reference, bool edgeMode) {
        const float before = position;
        position += step;
        if (edgeMode && reference && before <= 401)
            envelope = float(double(envelope) + .0025);
        if (edgeMode && !reference && position <= 402)
            position = float(double(position) + .0025);
        const float tail = reference ? 402.f : 402.f * std::max(1.f, step);
        envelope = float(double(envelope) + (position < length-tail ? .0025 : -.0025));
        if (envelope < 0) {
            position = envelope = 0;
            return true;
        }
        envelope = std::min(envelope, 1.f);
        return false;
    }
};

inline float octaveWeight(float smoothed) {
    const float level = std::max(0.f, float(2.125*std::abs(double(smoothed)-.5)-.0625));
    return level*level;
}
struct OctaveState {
    float value{.5f};
    float advance(float target,double coefficient) {
        value=float(std::fma(double(target-value),coefficient,double(value)));
        return octaveWeight(value);
    }
    float nominalStep() const { return value>.5f ? 2.f : .5f; }
};

// Isolated forward speed-hit branch. Caller supplies a stable filled int16 bank,
// a valid period (804..32766) and a settled positive speed from the firmware table.
struct GlitchRead {
    WindowCursor unit, variable;
    OctaveState octave;
    template<class Sample> float tick(Sample sampleAt, int length, float selectedStep,
               bool edgeMode, float octaveTarget, bool fixedSpeedHit) {
        const float weight=octave.advance(octaveTarget,.03);
        const float speed=fixedSpeedHit ? selectedStep : octave.nominalStep();
        unit.advance(length, 1, true, edgeMode);
        variable.advance(length, speed, false, edgeMode);
        const int sample = int(variable.position);
        const int next = sample+1>length ? sample+1-length : sample+1;
        const float start = sampleAt(sample);
        const float value = std::fma(variable.position-sample, sampleAt(next)-start, start);
        const float u = unit.envelope;
        const float referenceGain=u*u*(3-2*u);
        const float reference=sampleAt(int(unit.position))*referenceGain;
        const float shifted=value*(referenceGain*variable.envelope);
        return std::fma(fixedSpeedHit ? 1.f : weight,shifted-reference,reference);
    }
};

} // namespace onward
