#pragma once
// Explicit research adapter from normalized float blocks to the isolated
// fixed-state MainCore. Its PCM scaling policy is not a pedal/host fact.
#include "onward/main.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace onward {
struct InternalP10Event {
    std::uint64_t relativeBlock;
    std::uint8_t rawByte;
};
struct InternalP11Event {
    std::uint64_t relativeBlock;
    std::uint8_t rawByte;
};

template <class View>
bool applyInternalP10EventsBeforeReady(View& state,
                                       std::span<const InternalP10Event> events,
                                       std::uint64_t relativeBlock,
                                       std::size_t& nextEvent,
                                       std::size_t& appliedEvents) noexcept {
    if (nextEvent > events.size()) return false;
    if (nextEvent < events.size() && events[nextEvent].relativeBlock < relativeBlock)
        return false;
    while (nextEvent < events.size() && events[nextEvent].relativeBlock == relativeBlock) {
        // Explicit internal P10 staging byte only; no MIDI/CC assignment is implied.
        state.put(0x24000722u, events[nextEvent].rawByte, 1);
        ++nextEvent;
        ++appliedEvents;
    }
    return true;
}

template <class View>
bool applyInternalP11EventsBeforeReady(View& state,
                                       std::span<const InternalP11Event> events,
                                       std::uint64_t relativeBlock,
                                       std::size_t& nextEvent,
                                       std::size_t& appliedEvents) noexcept {
    if (nextEvent > events.size()) return false;
    if (nextEvent < events.size() && events[nextEvent].relativeBlock < relativeBlock)
        return false;
    while (nextEvent < events.size() && events[nextEvent].relativeBlock == relativeBlock) {
        // An explicit internal P11 byte only; this is not a MIDI/CC mapping.
        state.put(0x24000723u, events[nextEvent].rawByte, 1);
        ++nextEvent;
        ++appliedEvents;
    }
    return true;
}

template <class View, std::size_t Channels = 2, std::size_t BlockFrames = 32>
class MainFloatDriver {
    static_assert(Channels == 2 && BlockFrames == 32,
                  "The reconstructed MainCore consumes stereo 32-frame blocks");
public:
    explicit MainFloatDriver(View& state,
                             std::span<const InternalP11Event> events = {},
                             std::span<const InternalP10Event> p10Events = {}) noexcept
        : state_(state), main_(state), events_(events), p10Events_(p10Events) {}
    MainFloatDriver(const MainFloatDriver&) = delete;
    MainFloatDriver& operator=(const MainFloatDriver&) = delete;

    void processBlock(const std::array<float, Channels * BlockFrames>& input,
                      std::array<float, Channels * BlockFrames>& output,
                      std::uint64_t block) noexcept {
        if (failed_) return;
        if constexpr (requires { state_.onDriverBlockBegin(block); })
            state_.onDriverBlockBegin(block);
        const unsigned half = static_cast<unsigned>(block & 1u);
        const std::uint32_t offsetWords = half * 64u;
        for (std::size_t frame = 0; frame < BlockFrames; ++frame) {
            for (std::size_t channel = 0; channel < Channels; ++channel) {
                float sample = input[frame * Channels + channel];
                if (!std::isfinite(sample)) { failed_ = true; return; }
                sample = std::clamp(sample, -1.0f, 0x1.fffffep-1f);
                // Research adapter policy: normalized float -> signed PCM32,
                // scale by 2^31 and truncate toward zero.
                const auto pcm = static_cast<std::int32_t>(
                    static_cast<double>(sample) * 2147483648.0);
                state_.put(0x38000000u + (offsetWords +
                    static_cast<std::uint32_t>(frame * Channels + channel)) * 4u,
                    std::bit_cast<std::uint32_t>(pcm));
            }
        }
        if (!applyInternalP10EventsBeforeReady(state_, p10Events_, block,
                                               nextP10Event_, appliedP10Events_) ||
            !applyInternalP11EventsBeforeReady(state_, events_, block,
                                               nextEvent_, appliedEvents_)) {
            failed_ = true;
            return;
        }
        main_.ready(half);
        if constexpr (requires { state_.onReadyBoundary(block); })
            state_.onReadyBoundary(block);
        if constexpr (requires { state_.onAudioCallbackBegin(block); })
            state_.onAudioCallbackBegin(block);
        if (!main_.poll()) { failed_ = true; return; }
        if constexpr (requires { state_.onMapClearMaintainBoundary(block); })
            state_.onMapClearMaintainBoundary(block);
        for (std::size_t frame = 0; frame < BlockFrames; ++frame) {
            for (std::size_t channel = 0; channel < Channels; ++channel) {
                const auto word = state_.get(0x38000200u + (offsetWords +
                    static_cast<std::uint32_t>(frame * Channels + channel)) * 4u);
                const auto pcm = std::bit_cast<std::int32_t>(word);
                output[frame * Channels + channel] =
                    static_cast<float>(static_cast<double>(pcm) / 2147483648.0);
            }
        }
        if constexpr (requires { state_.onIdleMaintenanceBegin(block); })
            state_.onIdleMaintenanceBegin(block);
        if (main_.poll() || state_.failed()) { failed_ = true; return; }
        if constexpr (requires { state_.onIdleMaintainBoundary(block); })
            state_.onIdleMaintainBoundary(block);
        ++processedBlocks_;
    }

    bool failed() const noexcept { return failed_; }
    std::uint64_t processedBlocks() const noexcept { return processedBlocks_; }
    std::size_t scheduledEvents() const noexcept { return events_.size(); }
    std::size_t appliedEvents() const noexcept { return appliedEvents_; }
    std::size_t scheduledP10Events() const noexcept { return p10Events_.size(); }
    std::size_t appliedP10Events() const noexcept { return appliedP10Events_; }
    bool allEventsApplied() const noexcept {
        return nextEvent_ == events_.size() && nextP10Event_ == p10Events_.size();
    }
    View& state() noexcept { return state_; }

private:
    View& state_;
    MainCore<View> main_;
    std::span<const InternalP11Event> events_;
    std::span<const InternalP10Event> p10Events_;
    std::size_t nextEvent_ = 0;
    std::size_t appliedEvents_ = 0;
    std::size_t nextP10Event_ = 0;
    std::size_t appliedP10Events_ = 0;
    std::uint64_t processedBlocks_ = 0;
    bool failed_ = false;
};
} // namespace onward
