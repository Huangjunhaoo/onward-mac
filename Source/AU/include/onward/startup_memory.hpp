#pragma once
// Local data/BSS slice only. Caller supplies202 immutable initial words.
// No original opcode, whole firmware image, SystemInit, constructor or device IO.
#include "onward/consumers.hpp"
namespace onward {
template<class View> class StartupMemoryCore {
public:
    static constexpr std::uint32_t bssBegin=0x24000328u,bssEnd=0x24042368u;
    explicit StartupMemoryCore(View& view) noexcept:state_(view),consumers_(view) {}
    void initialize(std::span<const std::uint32_t,202> words) {
        consumers_.copyInitial(words);
        if constexpr(requires {state_.onStartupBoundary(0u);}) state_.onStartupBoundary(0u);
        for(auto address=bssBegin;address<bssEnd;address+=4u) state_.put(address,0);
        if constexpr(requires {state_.onStartupBoundary(1u);}) state_.onStartupBoundary(1u);
    }
private:
    View& state_;ConsumerCore<View> consumers_;
};
} // namespace onward
