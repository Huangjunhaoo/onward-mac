#pragma once
// Software SPSC event delivery in a caller-defined uint64 frame domain.
// No MIDI/CC mapping, parameter coalescing, priority inference or device IO.
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>
namespace onward {
enum class QueuePush {accepted,full,outOfOrder};
template<class Payload,std::size_t Capacity=64> class TimelineQueue {
    static_assert(Capacity>0 && (Capacity&(Capacity-1u))==0 && Capacity<=1048576);
    static_assert(std::is_trivially_copyable_v<Payload> && std::is_trivially_copy_assignable_v<Payload>);
    static_assert(std::is_trivially_default_constructible_v<Payload> && std::is_nothrow_copy_constructible_v<Payload> && std::is_nothrow_copy_assignable_v<Payload>);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
public:
    struct Event {std::uint64_t frame=0;Payload payload{};};
    static constexpr std::size_t capacity=Capacity;
    TimelineQueue() noexcept=default;
    TimelineQueue(const TimelineQueue&)=delete;TimelineQueue& operator=(const TimelineQueue&)=delete;
    // Producer only. Equal timestamps remain separate FIFO events; hidden-slot
    // updates and gesture edges must not be lost by guessing a coalescing rule.
    QueuePush tryPush(std::uint64_t frame,const Payload& payload) noexcept {
        if(hasLast_ && frame<lastFrame_) return QueuePush::outOfOrder;
        const auto write=write_.load(std::memory_order_relaxed),read=read_.load(std::memory_order_acquire);
        if(write-read>=Capacity) return QueuePush::full;
        slots_[write&(Capacity-1u)]={frame,payload};lastFrame_=frame;hasLast_=true;
        write_.store(write+1u,std::memory_order_release);return QueuePush::accepted;
    }
    // Consumer only. One acquire snapshot bounds a drain to at mostCapacity
    // entries. Later producer publications wait until the next call.
    template<class Receiver> std::size_t drainThrough(std::uint64_t inclusiveFrame,Receiver&& receive) noexcept {
        static_assert(std::is_nothrow_invocable_v<Receiver,const Event&>);
        auto read=read_.load(std::memory_order_relaxed);const auto end=write_.load(std::memory_order_acquire);std::size_t count=0;
        while(read!=end) {
            const Event event=slots_[read&(Capacity-1u)];if(event.frame>inclusiveFrame) break;
            read_.store(++read,std::memory_order_release);receive(event);++count;
        }
        return count;
    }
    bool emptyForConsumer() const noexcept {return read_.load(std::memory_order_relaxed)==write_.load(std::memory_order_acquire);}
    // Both producer and consumer must be stopped. Does not reset any DSP/clock.
    void resetWhenQuiescent() noexcept {read_.store(0,std::memory_order_relaxed);write_.store(0,std::memory_order_relaxed);lastFrame_=0;hasLast_=false;}
private:
    std::array<Event,Capacity> slots_{};
    alignas(64) std::atomic<std::uint64_t> read_{0};
    alignas(64) std::atomic<std::uint64_t> write_{0};
    std::uint64_t lastFrame_=0;
    bool hasLast_=false;
};
} // namespace onward
