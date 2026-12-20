#pragma once
// H_SOFTWARE_PERIOD1000: an explicit research startup hypothesis. This is NOT
// an assertion about original boot, and is not selected as a product default.
// It isolates finite positive-period DSP behavior while physical startup is open.
#include "onward/software_prepare.hpp"
namespace onward {
template<class View> class SoftwarePeriodSeedCore {
public:
    explicit SoftwarePeriodSeedCore(View& state) noexcept:state_(state) {}
    bool prepare(std::span<const std::uint32_t,202> words,const SoftwareControls& controls) {
        if(!SoftwarePrepareCore<View>(state_).prepare(words,controls)) return false;
        for(auto address:std::array<std::uint32_t,4>{0x24028d60u,0x24028d64u,0x24028d68u,0x24028d6cu}) state_.put(address,asBits(1000.0f));
        if constexpr(requires {state_.onPeriodSeedReady();}) state_.onPeriodSeedReady();
        return true;
    }
private:
    View& state_;
};
} // namespace onward
