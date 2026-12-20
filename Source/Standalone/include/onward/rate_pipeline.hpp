#pragma once
// Isolated streaming host/internal-rate pipeline. This is software research
// glue; it does not assert a physical pedal clock or host policy.
#include "onward/polyphase_rate.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace onward {
template <class Driver, std::size_t Channels = 2, std::size_t BlockFrames = 32,
          std::size_t MaxHostFrames = 512, std::size_t OutputQueueFrames = 8192>
class RatePipeline {
    static_assert(Channels > 0 && BlockFrames > 0 && MaxHostFrames > 0);
    static constexpr std::size_t internalScratchFrames = MaxHostFrames + 64;
    static constexpr std::size_t outputScratchFrames = 128;
public:
    explicit RatePipeline(Driver& driver) noexcept : driver_(driver) {}
    RatePipeline(const RatePipeline&) = delete;
    RatePipeline& operator=(const RatePipeline&) = delete;

    bool prepare(std::uint32_t hostRate, std::uint32_t internalRate = researchInternalRateHz) noexcept {
        prepared_ = false;
        if (!incoming_.prepare(hostRate, internalRate) ||
            !outgoing_.prepare(internalRate, hostRate)) return false;
        reset();
        prepared_ = true;
        return true;
    }

    // Caller owns DSP state reset. This clears only rate conversion, partial
    // block assembly, and queued output.
    void reset() noexcept {
        incoming_.reset(); outgoing_.reset();
        pending_.fill(0.0f); blockOutput_.fill(0.0f);
        pendingFrames_ = 0; blocks_ = 0;
        queueRead_ = queueWrite_ = queueCount_ = 0;
        hostInputFrames_ = 0; hostOutputFrames_ = 0; failed_ = false;
    }

    // Converts one bounded host input chunk, calls Driver once per complete
    // internal block, and queues the rate-converted output. All capacity and
    // queue checks precede input-state mutation. No end padding is implicit.
    bool processHostInput(std::span<const float> input, std::size_t hostFrames) noexcept {
        if (!prepared_ || failed_ || hostFrames > MaxHostFrames ||
            hostFrames > input.size() / Channels) return false;
        if (hostFrames == 0) return true;
        const auto internalRequired = incoming_.requiredOutputFrames(hostFrames);
        if (internalRequired == std::numeric_limits<std::size_t>::max() ||
            internalRequired > internalScratchFrames) return false;
        if (internalRequired > std::numeric_limits<std::size_t>::max() - pendingFrames_)
            return false;
        const auto completeBlocks = (pendingFrames_ + internalRequired) / BlockFrames;
        if (completeBlocks > std::numeric_limits<std::size_t>::max() / BlockFrames)
            return false;
        const auto completedInternalFrames = completeBlocks * BlockFrames;
        const auto outputRequired = outgoing_.requiredOutputFrames(completedInternalFrames);
        if (outputRequired == std::numeric_limits<std::size_t>::max() ||
            outputRequired > OutputQueueFrames - queueCount_) return false;

        std::size_t producedInternal = 0;
        if (!incoming_.process(input, hostFrames, internalScratch_, internalScratchFrames,
                               producedInternal) || producedInternal != internalRequired) {
            failed_ = true; return false;
        }
        hostInputFrames_ += hostFrames;
        for (std::size_t frame = 0; frame < producedInternal; ++frame) {
            for (std::size_t channel = 0; channel < Channels; ++channel)
                pending_[pendingFrames_ * Channels + channel] =
                    internalScratch_[frame * Channels + channel];
            if (++pendingFrames_ == BlockFrames) {
                driver_.processBlock(pending_, blockOutput_, blocks_);
                if constexpr (requires { driver_.failed(); }) {
                    if (driver_.failed()) { failed_ = true; return false; }
                }
                std::size_t producedHost = 0;
                if (!outgoing_.process(blockOutput_, BlockFrames, outputScratch_,
                                       outputScratchFrames, producedHost) ||
                    producedHost > OutputQueueFrames - queueCount_) {
                    failed_ = true; return false;
                }
                for (std::size_t i = 0; i < producedHost; ++i) {
                    for (std::size_t channel = 0; channel < Channels; ++channel)
                        outputQueue_[queueWrite_ * Channels + channel] =
                            outputScratch_[i * Channels + channel];
                    queueWrite_ = (queueWrite_ + 1) % OutputQueueFrames;
                    ++queueCount_;
                }
                pendingFrames_ = 0; ++blocks_;
            }
        }
        return true;
    }

    // Host output availability is variable during startup and around 32-frame
    // boundaries. A host adapter may drain what is ready and fill the remainder
    // according to its separately declared latency policy.
    bool drainHostOutput(std::span<float> output, std::size_t capacityFrames,
                         std::size_t& framesWritten) noexcept {
        framesWritten = 0;
        if (!prepared_ || capacityFrames > output.size() / Channels) return false;
        const auto count = std::min(capacityFrames, queueCount_);
        for (std::size_t frame = 0; frame < count; ++frame) {
            for (std::size_t channel = 0; channel < Channels; ++channel)
                output[frame * Channels + channel] =
                    outputQueue_[queueRead_ * Channels + channel];
            queueRead_ = (queueRead_ + 1) % OutputQueueFrames;
        }
        queueCount_ -= count; hostOutputFrames_ += count; framesWritten = count;
        return true;
    }

    bool prepared() const noexcept { return prepared_; }
    bool failed() const noexcept { return failed_; }
    std::uint32_t hostRateHz() const noexcept { return incoming_.inputRateHz(); }
    std::uint32_t internalRateHz() const noexcept { return incoming_.outputRateHz(); }
    std::size_t pendingInternalFrames() const noexcept { return pendingFrames_; }
    std::size_t queuedHostFrames() const noexcept { return queueCount_; }
    std::uint64_t completedBlocks() const noexcept { return blocks_; }
    std::uint64_t hostInputFrames() const noexcept { return hostInputFrames_; }
    std::uint64_t hostOutputFrames() const noexcept { return hostOutputFrames_; }

private:
    Driver& driver_;
    PolyphaseRate<Channels> incoming_{}, outgoing_{};
    std::array<float, Channels * BlockFrames> pending_{}, blockOutput_{};
    std::array<float, Channels * internalScratchFrames> internalScratch_{};
    std::array<float, Channels * outputScratchFrames> outputScratch_{};
    std::array<float, Channels * OutputQueueFrames> outputQueue_{};
    std::size_t pendingFrames_ = 0, queueRead_ = 0, queueWrite_ = 0, queueCount_ = 0;
    std::uint64_t blocks_ = 0, hostInputFrames_ = 0, hostOutputFrames_ = 0;
    bool prepared_ = false, failed_ = false;
};
} // namespace onward
