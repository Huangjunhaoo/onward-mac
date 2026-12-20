#pragma once
// Independent reconstruction, capture module R160E (isolated). No original firmware bytes,
// installed-product code, JUCE, host, audio-device or MIDI dependency.
//
// The View owns bounded, local state. Addresses below are state identifiers for
// trace correspondence; they are never dereferenced as host/device pointers.
// A production View may use a fixed array; tracing/serialization belongs outside
// this allocation-free algorithm. No physical sample rate is assumed here.
#include "onward/pool_access.hpp"
#include <array>
#include <bit>
#include <cstdint>

namespace onward {
enum class Engine : unsigned { glitch, freeze };
struct CaptureLayout {
    std::uint32_t request, allow, gain, bank, writeOffset, current, old;
    std::uint32_t activity, handoff, sustain, unity, counter, age, stride;
};
inline constexpr CaptureLayout glitchCapture {
    0x240209dc, 0x240209cc, 0x24020924, 0x24020934, 0x2402093c,
    0x2402094c, 0x24020944, 0x240209bc, 0x240208f4, 0x24029f90,
    0x24029fb0, 0x240208e4, 0x2400009c, 32767
};
inline constexpr CaptureLayout freezeCapture {
    0x240209e4, 0x240209d4, 0x2402092c, 0x24020954, 0x2402095c,
    0x2402096c, 0x24020964, 0x240209c4, 0x240208fc, 0x24029fa8,
    0x24029fb8, 0x240208dc, 0x240000ac, 8192
};
constexpr const CaptureLayout& layout(Engine engine) noexcept {
    return engine == Engine::glitch ? glitchCapture : freezeCapture;
}
inline float asFloat(std::uint32_t bits) noexcept { return std::bit_cast<float>(bits); }
inline std::uint32_t asBits(float value) noexcept { return std::bit_cast<std::uint32_t>(value); }

template<class View> class CaptureCore {
public:
    explicit CaptureCore(View& state) noexcept : state_(state) {}

    // Selection0/1 addresses one ear; selection2 addresses both. It does not
    // restart an existing write-gain fade or clear a prefetch/sample buffer.
    void request(Engine engine, unsigned selection) {
        if constexpr(requires { state_.onCaptureRequest(engine,selection); })
            state_.onCaptureRequest(engine,selection);
        const auto& p = layout(engine);
        if (selection == 2) {
            state_.put(p.request + 4u, 1);
            state_.put(p.request, state_.get(p.request + 4u));
            state_.put(p.sustain + 4u, 0);
            state_.put(p.sustain, state_.get(p.sustain + 4u));
            state_.put(p.age + 4u, 0);
            state_.put(p.age, state_.get(p.age + 4u));
            if (engine == Engine::freeze) {
                state_.put(0x24020978, 0);
                state_.put(0x24020974, state_.get(0x24020978));
            }
        } else {
            const auto o = 4u * selection;
            state_.put(p.request + o, 1);
            state_.put(p.sustain + o, 0);
            if (engine == Engine::freeze) state_.put(0x24020974 + o, 0);
            state_.put(p.age + o, 0);
        }
    }

    void switchBank(Engine engine, unsigned ear) {
        const auto& p = layout(engine);
        const auto o = 4u * ear;
        const auto bank = state_.get(p.bank + o) == 0 ? 1u : 0u;
        state_.put(p.bank + o, bank);
        state_.put(p.writeOffset + o, state_.get(p.bank + o) * p.stride);
        state_.put(p.old + o, state_.get(p.current + o));
        state_.put(p.current + o, state_.get(p.writeOffset + o));
        if (engine == Engine::glitch
            && asFloat(state_.get(0x24029fc0 + o)) == 0.0f
            && state_.get(0x240208bc) != 1) {
            for (const auto a : std::array<std::uint32_t, 6>{
                0x24029ef0, 0x24029f08, 0x24029ef8,
                0x24029f18, 0x24029f98, 0x24029fa0}) state_.put(a + o, 0);
            state_.put(0x240008a8 + ear, 0, 1);
        }
        state_.put(p.activity + o, 1);
        state_.put(p.request + o, 0);
        if (engine == Engine::freeze) {
            state_.put(p.allow + o, 0);
            state_.put(p.handoff + o, 0);
            state_.put(p.sustain + o, 0);
        } else {
            state_.put(p.sustain + o, 0);
            state_.put(p.allow + o, 0);
            state_.put(p.handoff + o, 0);
        }
        state_.put(p.unity + o, asBits(1.0f));
        state_.put(p.gain + o, 0);
        if (engine == Engine::glitch) {
            state_.put(0x24029f5c + o, state_.get(0x24029f40) + 4000u);
        } else {
            state_.put(0x24020974 + o, 0);
            state_.put(0x2402097c + o,
                       asBits(static_cast<float>(state_.get(0x240007a7, 1))));
        }
    }

    // One scheduler call, not one host frame or millisecond. The literal0.004
    // is double; converting it to float before subtraction changes boundaries.
    void schedule(Engine engine) {
        const auto& p = layout(engine);
        for (unsigned ear = 0; ear < 2; ++ear) {
            const auto o = 4u * ear;
            const auto requestFlag = state_.get(p.request + o);
            float value = asFloat(state_.get(p.gain + o));
            if (requestFlag == 1 && state_.get(p.allow + o) == 1) {
                value = static_cast<float>(static_cast<double>(value) - 0.004);
                state_.put(p.gain + o, asBits(value));
                if (value < 0.0f) {
                    switchBank(engine, ear);
                    value = asFloat(state_.get(p.gain + o));
                    state_.put(p.counter + o, 0);
                }
            } else {
                value = static_cast<float>(static_cast<double>(value) + 0.004);
                state_.put(p.gain + o, asBits(value));
            }
            if (value <= 0.0f) state_.put(p.gain + o, 0);
            else if (value >= 1.0f) state_.put(p.gain + o, asBits(1.0f));
        }
    }

    // One explicit idle/main-loop invocation. A host adapter must supply its
    // schedule; assuming one invocation per audio frame is incorrect.
    bool maintain() {
        // Snapshot the handoff weights at entry, before any pool updates.
        auto glitchAudible = state_.get(0x24029fc0);
        const std::array<std::uint32_t, 2> glitchWeight {
            state_.get(0x24020904), state_.get(0x24020908)
        };
        const std::array<std::uint32_t, 2> freezeWeight {
            state_.get(0x2402090c), state_.get(0x24020910)
        };
        const auto gc = state_.get(0x240208ec);
        const auto fc = state_.get(0x240208f0);
        const auto gi = state_.get(0x24020984);
        const auto fi = state_.get(0x24020988);
        for (unsigned ear = 0; ear < 2; ++ear) {
            const auto o = 4u * ear;
            const auto g = 0x30000000u + ear * 65534u * 2u;
            const auto f = 0x240008acu + ear * 16385u * 4u;
            if (asFloat(glitchAudible) == 0.0f)
                { if (!writePool(state_, g + gc * 2u, 0, 2)) return false; }
            else if (asFloat(glitchWeight[ear]) == 1.0f) {
                const auto src = state_.get(0x2402094c + o);
                const auto dst = state_.get(0x24020944 + o);
                std::uint32_t sample;
                if (!readPool(state_, g + (src + gi) * 2u, sample, 2) ||
                    !writePool(state_, g + (dst + gi) * 2u, sample, 2)) return false;
            }
            const bool clearFreeze = asFloat(state_.get(0x24029fc8 + o)) == 0.0f;
            // Left Freeze clear samples right Glitch before writing the zero.
            if (ear == 0 && clearFreeze) glitchAudible = state_.get(0x24029fc4);
            if (clearFreeze)
                { if (!writePool(state_, f + fc * 4u, 0, 4)) return false; }
            else if (asFloat(freezeWeight[ear]) == 1.0f) {
                const auto src = state_.get(0x2402096c + o);
                const auto dst = state_.get(0x24020964 + o);
                std::uint32_t sample;
                if (!readPool(state_, f + (src + fi) * 4u, sample, 4) ||
                    !writePool(state_, f + (dst + fi) * 4u, sample, 4)) return false;
            }
            if (ear == 0 && !clearFreeze) glitchAudible = state_.get(0x24029fc4);
        }
        state_.put(0x240208ec, gc + 1u >= 65534u ? 0u : gc + 1u);
        state_.put(0x240208f0, fc + 1u >= 16384u ? 0u : fc + 1u);
        state_.put(0x24020984, gi + 1u >= 32767u ? 0u : gi + 1u);
        state_.put(0x24020988, fi + 1u >= 8192u ? 0u : fi + 1u);
        return true;
    }
private:
    View& state_;
};
} // namespace onward

