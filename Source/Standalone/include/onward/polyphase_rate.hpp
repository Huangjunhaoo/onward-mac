#pragma once
// Isolated, configurable host/internal SRC candidate. The 31,250 Hz value is
// the plan's software research constant, not a measured physical pedal rate.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace onward {
inline constexpr std::uint32_t researchInternalRateHz = 31250;

template <std::size_t Channels = 2, std::size_t Taps = 63,
          std::size_t MaxPhases = 1024, std::size_t HistoryFrames = 128>
class PolyphaseRate {
    friend class OfflineCheckpoint;
    static_assert(Channels > 0 && Taps >= 3 && (Taps & 1u) == 1u);
    static_assert(HistoryFrames >= Taps * 2);
public:
    static constexpr std::size_t halfTaps = Taps / 2;
    static constexpr std::size_t maxPhases = MaxPhases;
    static constexpr std::size_t historyFrames = HistoryFrames;

    bool prepare(std::uint32_t inputRate, std::uint32_t outputRate, std::uint32_t inUnits=0, std::uint32_t outUnits=0) noexcept {
        prepared_ = false;
        if (!supported(inputRate) || !supported(outputRate)) return false;
        if ((inUnits==0)!=(outUnits==0)) return false;
        if (!inUnits) { inUnits=inputRate; outUnits=outputRate; }
        const auto divisor = gcd(inUnits, outUnits);
        const auto phases = outUnits / divisor;
        if (phases == 0 || phases > MaxPhases) return false;
        inputRate_ = inputRate;
        outputRate_ = outputRate;
        phaseDenominator_ = phases;
        stepNumerator_ = inUnits / divisor;
        const double ratio = static_cast<double>(outUnits) / inUnits;
        const double cutoff = 0.45 * std::min(1.0, ratio);
        constexpr double pi = 3.1415926535897932384626433832795;
        for (std::uint32_t phase = 0; phase < phaseDenominator_; ++phase) {
            const double fraction = static_cast<double>(phase) / phaseDenominator_;
            double sum = 0.0;
            for (std::size_t tap = 0; tap < Taps; ++tap) {
                const double distance = static_cast<double>(tap) - halfTaps - fraction;
                const double windowPosition = static_cast<double>(tap) / (Taps - 1);
                const double window = 0.42 - 0.5 * std::cos(2.0 * pi * windowPosition)
                                           + 0.08 * std::cos(4.0 * pi * windowPosition);
                const double argument = 2.0 * cutoff * distance;
                const double sinc = std::abs(argument) < 1.0e-15
                                  ? 1.0 : std::sin(pi * argument) / (pi * argument);
                const double coefficient = 2.0 * cutoff * sinc * window;
                coefficients_[phase][tap] = static_cast<float>(coefficient);
                sum += coefficient;
            }
            if (!(std::abs(sum) > 1.0e-15)) return false;
            for (auto& coefficient : coefficients_[phase])
                coefficient = static_cast<float>(coefficient / sum);
        }
        reset();
        prepared_ = true;
        return true;
    }

    void reset() noexcept {
        for (auto& frame : history_) frame.fill(0.0f);
        inputFrames_ = 0;
        nextPositionNumerator_ = 0;
        outputFrames_ = 0;
    }

    bool prepared() const noexcept { return prepared_; }
    std::uint32_t inputRateHz() const noexcept { return inputRate_; }
    std::uint32_t outputRateHz() const noexcept { return outputRate_; }
    std::uint64_t inputFramesSeen() const noexcept { return inputFrames_; }
    std::uint64_t outputFramesProduced() const noexcept { return outputFrames_; }
    std::size_t phaseCount() const noexcept { return phaseDenominator_; }
    std::size_t groupDelayInputFrames() const noexcept { return halfTaps; }
    double groupDelayMilliseconds() const noexcept {
        return prepared_ ? 1000.0 * halfTaps / inputRate_ : 0.0;
    }

    // Conservative exact preflight: false means the caller must provide more
    // output space; no phase, history, or sample state is changed.
    std::size_t requiredOutputFrames(std::size_t inputFrames) const noexcept {
        if (!prepared_ || inputFrames == 0) return 0;
        if (inputFrames > std::numeric_limits<std::uint64_t>::max() - inputFrames_)
            return std::numeric_limits<std::size_t>::max();
        const std::uint64_t end = inputFrames_ + inputFrames;
        if (end <= halfTaps) return 0;
        // floor(position / phases) + halfTaps < end
        // iff position < (end - halfTaps) * phases.
        const auto limit = std::numeric_limits<std::uint64_t>::max();
        if (end - halfTaps > limit / phaseDenominator_)
            return std::numeric_limits<std::size_t>::max();
        const auto stop = (end - halfTaps) * phaseDenominator_;
        if (stop <= nextPositionNumerator_) return 0;
        const auto count = 1 + (stop - nextPositionNumerator_ - 1) / stepNumerator_;
        if (count > std::numeric_limits<std::size_t>::max()
            || count > (limit - nextPositionNumerator_) / stepNumerator_)
            return std::numeric_limits<std::size_t>::max();
        return static_cast<std::size_t>(count);
    }

    bool process(std::span<const float> input, std::size_t inputFrames,
                 std::span<float> output, std::size_t outputCapacityFrames,
                 std::size_t& outputFrames) noexcept {
        outputFrames = 0;
        if (!prepared_ || inputFrames > input.size() / Channels ||
            outputCapacityFrames > output.size() / Channels) return false;
        const auto required = requiredOutputFrames(inputFrames);
        if (required == std::numeric_limits<std::size_t>::max() ||
            required > outputCapacityFrames) return false;
#if defined(__clang__) && defined(__aarch64__)
        if constexpr (Channels == 2) {
            // No aliasing with the caller. A bounded write cannot displace
            // any of the taps of the first newly available output.
            if (inputFrames && inputFrames <= HistoryFrames - Taps
                && nextPositionNumerator_ / phaseDenominator_ >= halfTaps
                && required >= batchSize
                && (reinterpret_cast<std::uintptr_t>(input.data()+inputFrames*Channels)
                       <= reinterpret_cast<std::uintptr_t>(output.data())
                 || reinterpret_cast<std::uintptr_t>(output.data()+required*Channels)
                       <= reinterpret_cast<std::uintptr_t>(input.data()))) {
                for (std::size_t i = 0; i < inputFrames; ++i) {
                    auto& dst = history_[(inputFrames_ + i) % HistoryFrames];
                    dst[0] = input[2*i];
                    dst[1] = input[2*i+1];
                }
                inputFrames_ += inputFrames;
                while (required - outputFrames >= batchSize) {
                    batchRender(output.data() + outputFrames*Channels);
                    outputFrames += batchSize;
                    nextPositionNumerator_ += batchSize*stepNumerator_;
                }
                while (outputFrames < required) {
                    render(output.data() + outputFrames*Channels);
                    ++outputFrames;
                    nextPositionNumerator_ += stepNumerator_;
                }
                outputFrames_ += required;
                return true;
            }
        }
#endif
        for (std::size_t frame = 0; frame < inputFrames; ++frame) {
            const auto slot = static_cast<std::size_t>(inputFrames_ % HistoryFrames);
            for (std::size_t channel = 0; channel < Channels; ++channel)
                history_[slot][channel] = input[frame * Channels + channel];
            ++inputFrames_;
            while (hasReadyOutput()) {
                render(output.data() + outputFrames * Channels);
                ++outputFrames;
                ++outputFrames_;
                nextPositionNumerator_ += stepNumerator_;
            }
        }
        return outputFrames == required;
    }

private:
    static bool supported(std::uint32_t rate) noexcept {
        return rate == researchInternalRateHz || rate == 44100u ||
               rate == 48000u || rate == 96000u;
    }
    static std::uint32_t gcd(std::uint32_t a, std::uint32_t b) noexcept {
        while (b != 0) { const auto r = a % b; a = b; b = r; }
        return a;
    }
    bool hasReadyOutput() const noexcept {
        if (inputFrames_ == 0) return false;
        const auto center = nextPositionNumerator_ / phaseDenominator_;
        return center + halfTaps < inputFrames_;
    }
    float sample(std::int64_t frame, std::size_t channel) const noexcept {
        if (frame < 0) return 0.0f;
        const auto slot = static_cast<std::size_t>(static_cast<std::uint64_t>(frame) % HistoryFrames);
        return history_[slot][channel];
    }
#if defined(__clang__) && defined(__aarch64__)
    static constexpr std::size_t batchSize = 3;
    void batchRender(float* out) const noexcept {
        using Pair = double __attribute__((ext_vector_type(2)));
        using Stereo = float __attribute__((ext_vector_type(2)));
        Pair sum[batchSize]{};
        const float* coeffs[batchSize];
        std::size_t first[batchSize];
        for (std::size_t j=0; j<batchSize; ++j) {
            const auto t = nextPositionNumerator_ + j*stepNumerator_;
            first[j] = (t/phaseDenominator_ - halfTaps) % HistoryFrames;
            coeffs[j] = coefficients_[t%phaseDenominator_].data();
        }
        for (std::size_t tap=0; tap<Taps; ++tap) {
            #pragma clang loop unroll(full)
            for (std::size_t j=0; j<batchSize; ++j) {
                Stereo x;
                __builtin_memcpy(&x,history_[(first[j]+tap)%HistoryFrames].data(),sizeof(x));
                sum[j] += __builtin_convertvector(x,Pair) * static_cast<double>(coeffs[j][tap]);
            }
        }
        for (std::size_t j=0; j<batchSize; ++j) {
            out[2*j]=static_cast<float>(sum[j][0]);
            out[2*j+1]=static_cast<float>(sum[j][1]);
        }
    }
#endif
    void render(float* destination) const noexcept {
        const auto center = nextPositionNumerator_ / phaseDenominator_;
        const auto phase = static_cast<std::size_t>(nextPositionNumerator_ % phaseDenominator_);
#if defined(__clang__) && defined(__aarch64__)
        if constexpr (Channels == 2) {
            // Two independent left-to-right sums, one lane per ear. Each
            // binary32 product is exactly representable in binary64.
            using Pair = double __attribute__((ext_vector_type(2)));
            using Stereo = float __attribute__((ext_vector_type(2)));
            if (center >= halfTaps) {
                Pair sum{0., 0.};
                const auto first = center - halfTaps;
                for (std::size_t tap = 0; tap < Taps; ++tap) {
                    Stereo input;
                    __builtin_memcpy(&input, history_[(first+tap)%HistoryFrames].data(), sizeof(input));
                    sum += __builtin_convertvector(input, Pair) * static_cast<double>(coefficients_[phase][tap]);
                }
                destination[0] = static_cast<float>(sum[0]);
                destination[1] = static_cast<float>(sum[1]);
                return;
            }
        }
#endif
        for (std::size_t channel = 0; channel < Channels; ++channel) {
            double sum = 0.0;
            for (std::size_t tap = 0; tap < Taps; ++tap) {
                const auto sourceFrame = static_cast<std::int64_t>(center)
                                       + static_cast<std::int64_t>(tap)
                                       - static_cast<std::int64_t>(halfTaps);
                sum += static_cast<double>(sample(sourceFrame, channel))
                     * coefficients_[phase][tap];
            }
            destination[channel] = static_cast<float>(sum);
        }
    }

    std::array<std::array<float, Channels>, HistoryFrames> history_{};
    std::array<std::array<float, Taps>, MaxPhases> coefficients_{};
    std::uint64_t inputFrames_ = 0;
    std::uint64_t outputFrames_ = 0;
    std::uint64_t nextPositionNumerator_ = 0;
    std::uint32_t inputRate_ = 0;
    std::uint32_t outputRate_ = 0;
    std::uint32_t stepNumerator_ = 0;
    std::uint32_t phaseDenominator_ = 0;
    bool prepared_ = false;
};

// Buffers internal frames into the 32-frame control/callback cadence. A host
// block boundary never resets this accumulator or advances a partial block.
template <std::size_t Channels = 2, std::size_t BlockFrames = 32>
class InternalBlockAssembler {
public:
    static_assert(Channels > 0 && BlockFrames > 0);
    template <class Driver>
    bool consume(std::span<const float> interleaved, std::size_t frames,
                 Driver& driver) noexcept {
        if (frames > interleaved.size() / Channels) return false;
        for (std::size_t frame = 0; frame < frames; ++frame) {
            for (std::size_t channel = 0; channel < Channels; ++channel)
                pending_[pendingFrames_ * Channels + channel] = interleaved[frame * Channels + channel];
            if (++pendingFrames_ == BlockFrames) {
                driver.processBlock(pending_, blocks_++);
                pendingFrames_ = 0;
            }
        }
        return true;
    }
    void resetBuffering() noexcept { pending_.fill(0.0f); pendingFrames_ = 0; blocks_ = 0; }
    std::size_t pendingFrames() const noexcept { return pendingFrames_; }
    std::uint64_t completedBlocks() const noexcept { return blocks_; }
private:
    std::array<float, Channels * BlockFrames> pending_{};
    std::size_t pendingFrames_ = 0;
    std::uint64_t blocks_ = 0;
};
} // namespace onward
