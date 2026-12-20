#pragma once
// Bounded SPSC delivery. Producer owns submission ordering; consumer alone
// touches the audio processor. A rejected consumer delivery stays queued.
#include "onward/parameter_sequence.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
namespace onward {
enum class SnapshotPush {accepted,full,invalid,outOfOrder,closed,limit};
template<std::size_t Capacity=64> class SnapshotDelivery {
    static_assert(Capacity>0&&(Capacity&(Capacity-1u))==0&&Capacity<=1048576);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
public:
    struct Event {std::uint64_t firstBlock=0;ParameterSnapshot value;};
    static constexpr std::size_t capacity=Capacity;
    SnapshotDelivery() noexcept=default;
    SnapshotDelivery(const SnapshotDelivery&)=delete;
    SnapshotDelivery& operator=(const SnapshotDelivery&)=delete;
    // Producer only; copying completes before release publication. Full/order
    // rejections leave the last accepted schedule and revision count intact.
    SnapshotPush tryPush(const ParameterSnapshot& value,std::uint64_t firstBlock) noexcept {
        if(closed_.load(std::memory_order_relaxed))return SnapshotPush::closed;
        if(value.base[0]!=0xc4u||value.base[7]!=0||value.base[8]!=0||firstBlock==0)return SnapshotPush::invalid;
        if(submitted_>=std::numeric_limits<unsigned>::max())return SnapshotPush::limit;
        const unsigned span=submitted_==0?8u:7u;
        if(firstBlock>std::numeric_limits<std::uint64_t>::max()-(span-1u))return SnapshotPush::invalid;
        if(submitted_&&firstBlock<=lastEnd_)return SnapshotPush::outOfOrder;
        const auto write=write_.load(std::memory_order_relaxed);
        const auto read=read_.load(std::memory_order_acquire);
        if(write-read>=Capacity)return SnapshotPush::full;
        slots_[write&(Capacity-1u)]={firstBlock,value};
        lastEnd_=firstBlock+span-1u;++submitted_;
        write_.store(write+1u,std::memory_order_release);
        return SnapshotPush::accepted;
    }
    // Producer only. Consumer sees the final publication before finite close.
    void closeProducer() noexcept {closed_.store(true,std::memory_order_release);}
    // Consumer only. One acquire bounds work. Commit occurs only after receive
    // accepts its private copy; false preserves that event and all later slots.
    template<class Receiver>std::size_t transfer(Receiver&& receive) noexcept {
        static_assert(std::is_nothrow_invocable_r_v<bool,Receiver,const Event&>);
        auto read=read_.load(std::memory_order_relaxed);
        const auto end=write_.load(std::memory_order_acquire);
        std::size_t count=0;
        while(read!=end){
            const Event event=slots_[read&(Capacity-1u)];
            if(!receive(event))break;
            read_.store(++read,std::memory_order_release);++count;
        }
        return count;
    }
    bool emptyForConsumer()const noexcept{return read_.load(std::memory_order_relaxed)==write_.load(std::memory_order_acquire);}
    bool producerClosedForConsumer()const noexcept{return closed_.load(std::memory_order_acquire);}
private:
    std::array<Event,Capacity>slots_{};
    alignas(64)std::atomic<std::uint64_t>read_{0};
    alignas(64)std::atomic<std::uint64_t>write_{0};
    std::atomic<bool>closed_{false};
    std::uint64_t lastEnd_=0,submitted_=0; // Producer only.
};
} // namespace onward
