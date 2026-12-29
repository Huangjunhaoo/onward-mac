#pragma once
// Fixed-size software callback adapter. Startup output zeros implement only
// the declared front-end delay; no artificial DSP input or runtime reset.
#include "onward/streaming_audio.hpp"
#include "onward/snapshot_delivery.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>
namespace onward {
inline constexpr std::uint32_t fixedCallbackLatency(std::uint32_t rate)noexcept{
    // Exact sup_n(n-A(n)) from frozen R131 latency_proof.json, where A(n) is
    // the output availability of the unchanged two SRCs/32-frame scheduler.
    return rate==44100?118u:rate==48000?126u:rate==96000?221u:0u;
}
enum class FixedCallbackStatus {ok,invalid,closed,lateControl,fault};
template<class View,class Observer=NoAudioObserver,std::size_t MaxCallbackFrames=2048,std::size_t ControlCapacity=64>
class FixedCallbackCore {
    friend class OfflineCheckpoint;
    using Core=StreamingAudioCore<View,Observer>;
    static_assert(MaxCallbackFrames>0&&MaxCallbackFrames<=2048);
    static bool validateControls(AudioControlPlan plan,bool queued){
        if(queued&&(plan.typed||!plan.wire.empty()||!plan.snapshots.empty()))throw std::invalid_argument("Mixed queued/preloaded controls");
        return queued;
    }
    const bool queuedControls_;const std::uint32_t latency_;
    SnapshotDelivery<ControlCapacity>delivery_{};
    std::unique_ptr<Core>core_;
    std::atomic<std::uint64_t>publishedBlocks_{0};
    std::uint64_t emitted_=0,startupZeros_=0,transferred_=0;
    bool finished_=false,failed_=false,late_=false;
    FixedCallbackStatus status_=FixedCallbackStatus::ok;
    FixedCallbackStatus fault(std::span<float> out,std::size_t frames)noexcept{
        failed_=true;status_=late_?FixedCallbackStatus::lateControl:FixedCallbackStatus::fault;
        std::fill_n(out.data(),frames*2,0.0f);return status_;
    }
    bool emit(std::span<float> output,std::size_t frames)noexcept{
        const auto zeros=static_cast<std::size_t>(std::min<std::uint64_t>(frames,latency_-startupZeros_));
        const auto real=frames-zeros;
        if(core_->queuedHostFrames()<real)return false;
        std::fill_n(output.data(),zeros*2,0.0f);
        std::size_t written=0;
        if(!core_->drainOutput(output.subspan(zeros*2),real,written)||written!=real)return false;
        startupZeros_+=zeros;emitted_+=frames;return true;
    }
public:
    template<class...Args>
    FixedCallbackCore(std::uint32_t rate,std::span<const std::uint32_t,202>words,AudioControlPlan plan,Observer& observer,bool queuedControls,Args&&...args)
        :queuedControls_(validateControls(plan,queuedControls)),latency_(fixedCallbackLatency(rate)),
         core_(std::make_unique<Core>(rate,words,plan,observer,std::forward<Args>(args)...)){}
    FixedCallbackCore(const FixedCallbackCore&)=delete;FixedCallbackCore& operator=(const FixedCallbackCore&)=delete;
    FixedCallbackCore(FixedCallbackCore&&)=delete;FixedCallbackCore& operator=(FixedCallbackCore&&)=delete;
    // The AU uses direct controls and never enables the SPSC delivery queue.
    void resetLive(const View& prepared) noexcept {
        assert(!queuedControls_);
        core_->resetLive(prepared);
        emitted_=startupZeros_=transferred_=0;
        finished_=failed_=late_=false;
        status_=FixedCallbackStatus::ok;
        publishedBlocks_.store(0,std::memory_order_release);
    }
    // One producer thread only. Accepted means queued, not already mapped.
    SnapshotPush submitSnapshot(const ParameterSnapshot& value,std::uint64_t firstBlock)noexcept{
        return queuedControls_?delivery_.tryPush(value,firstBlock):SnapshotPush::invalid;
    }
    void closeControlProducer()noexcept{if(queuedControls_)delivery_.closeProducer();}
    // Consumer/preparation thread only. Queue full in the core leaves the
    // bridge event untouched; a past deadline is a sticky visible fault.
    bool transferPendingControls()noexcept{
        if(!queuedControls_)return true;
        delivery_.transfer([&](const auto& event)noexcept->bool{
            if(event.firstBlock<core_->completedBlocks()){late_=failed_=true;status_=FixedCallbackStatus::lateControl;return false;}
            if(!core_->tryQueueSnapshot(event.value,event.firstBlock))return false;
            ++transferred_;return true;
        });
        return !failed_;
    }
    // Consumer only; input/output must be disjoint or exactly in-place.
    // Invalid requests leave DSP, queues and destination unchanged. Runtime
    // processing faults silence this callback, stop further DSP and stay sticky.
    FixedCallbackStatus process(std::span<const float>input,std::span<float>output,std::size_t frames)noexcept{
        if(frames>MaxCallbackFrames||frames>input.size()/2||frames>output.size()/2)return status_=FixedCallbackStatus::invalid;
        if(failed_)return fault(output,frames);
        if(finished_)return status_=FixedCallbackStatus::closed;
        if(frames==0)return status_=FixedCallbackStatus::ok;
        if(frames>std::numeric_limits<std::uint64_t>::max()-core_->hostInputFrames()||frames>std::numeric_limits<std::uint64_t>::max()-emitted_)return status_=FixedCallbackStatus::invalid;
        const auto source=reinterpret_cast<std::uintptr_t>(input.data()),destination=reinterpret_cast<std::uintptr_t>(output.data()),bytes=frames*2*sizeof(float);
        if(source!=destination&&source<destination+bytes&&destination<source+bytes)return status_=FixedCallbackStatus::invalid;
        for(std::size_t j=0;j<frames*2;++j)if(!std::isfinite(input[j]))return status_=FixedCallbackStatus::invalid;
        if(!transferPendingControls())return fault(output,frames);
        try{
            for(std::size_t offset=0;offset<frames;){
                const auto count=std::min<std::size_t>(512,frames-offset);
                if(!core_->processInput(input.subspan(offset*2,count*2),count)||!emit(output.subspan(offset*2,count*2),count))return fault(output,frames);
                offset+=count;
            }
        }catch(...){return fault(output,frames);}
        publishedBlocks_.store(core_->completedBlocks(),std::memory_order_release);
        return status_=FixedCallbackStatus::ok;
    }
    // Explicit finite-stream close; producer must have stopped and closed.
    // A continuous host never calls this on ordinary callback/transport edges.
    bool finish()noexcept{
        if(finished_||failed_||(queuedControls_&&!delivery_.producerClosedForConsumer()))return false;
        if(!transferPendingControls()||(queuedControls_&&!delivery_.emptyForConsumer()))return false;
        try{if(!core_->finish()){if(core_->failed()){failed_=true;status_=FixedCallbackStatus::fault;}return false;}}catch(...){failed_=true;status_=FixedCallbackStatus::fault;return false;}
        finished_=true;publishedBlocks_.store(core_->completedBlocks(),std::memory_order_release);return true;
    }
    // After finite close, emits remaining declared startup zeros (if the
    // source was shorter than latency) then all retained original real output.
    // Combined process+drain output length is exactly input length+latency.
    bool drainFiniteOutput(std::span<float>destination,std::size_t capacity,std::size_t& written)noexcept{
        written=0;if(!finished_||failed_||capacity>destination.size()/2||capacity>MaxCallbackFrames)return false;
        const auto available=static_cast<std::uint64_t>(latency_-startupZeros_)+core_->queuedHostFrames();
        const auto take=static_cast<std::size_t>(std::min<std::uint64_t>(capacity,available));
        if(!emit(destination,take)){failed_=true;status_=FixedCallbackStatus::fault;return false;}
        written=take;return true;
    }
    std::uint32_t latencyFrames()const noexcept{return latency_;}
    std::uint64_t publishedBlocksForProducer()const noexcept{return publishedBlocks_.load(std::memory_order_acquire);}
    // Following accessors and core inspection are consumer-thread only.
    std::uint64_t outputFrames()const noexcept{return emitted_;}
    std::uint64_t startupZeroFrames()const noexcept{return startupZeros_;}
    std::uint64_t transferredSnapshots()const noexcept{return transferred_;}
    bool controlsPendingForConsumer()const noexcept{return queuedControls_&&!delivery_.emptyForConsumer();}
    bool failed()const noexcept{return failed_;}bool finished()const noexcept{return finished_;}
    FixedCallbackStatus status()const noexcept{return status_;}
    Core& coreForConsumer()noexcept{return *core_;}
    const Core& coreForConsumer()const noexcept{return *core_;}
};
} // namespace onward
