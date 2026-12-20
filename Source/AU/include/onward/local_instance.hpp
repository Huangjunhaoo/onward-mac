#pragma once
// Owned local software instance. Construction only; no runtime reset policy.
// The caller supplies202 data words. The named allocation prior is not a board
// boot image. State owns explicit local backing; no device or frontend IO here.
#include "onward/generated_session.hpp"
#include "onward/startup_memory.hpp"
#include "onward/initialize.hpp"
#include <algorithm>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
namespace onward {
enum class LocalAllocationProfile : std::uint8_t { MainA5AuxZero };
template<class View> class LocalInstanceCore {
    static LocalAllocationProfile validate(LocalAllocationProfile profile) {
        if(profile!=LocalAllocationProfile::MainA5AuxZero)
            throw std::invalid_argument("Unknown local allocation profile");
        return profile;
    }
    const LocalAllocationProfile profile_;
    View state_;
    GeneratedSession<View> session_;
public:
    template<class... Args>
    explicit LocalInstanceCore(LocalAllocationProfile profile,
                               std::span<const std::uint32_t,202> words,
                               Args&&... args)
        :profile_(validate(profile)),state_(std::forward<Args>(args)...),session_(state_) {
        static_assert(View::storageBytes==807600 && View::ranges.size()==15);
        static_assert(View::ranges[0][0]==0x24000000u && View::ranges[0][1]==274432u);
        auto bytes=state_.payload();
        std::fill(bytes.begin(),bytes.end(),std::uint8_t{0});
        std::fill(bytes.begin(),bytes.begin()+View::ranges[0][1],std::uint8_t{0xa5});
        if constexpr(requires {state_.onAllocationBoundary();}) state_.onAllocationBoundary();
        StartupMemoryCore<View>(state_).initialize(words);
        InitializeCore<View>(state_).initialize();
    }
    LocalInstanceCore(const LocalInstanceCore&)=delete;
    LocalInstanceCore& operator=(const LocalInstanceCore&)=delete;
    LocalInstanceCore(LocalInstanceCore&&)=delete;
    LocalInstanceCore& operator=(LocalInstanceCore&&)=delete;
    View& state() noexcept {return state_;}
    const View& state() const noexcept {return state_;}
    GeneratedSession<View>& session() noexcept {return session_;}
    LocalAllocationProfile allocationProfile() const noexcept {return profile_;}
};
} // namespace onward
