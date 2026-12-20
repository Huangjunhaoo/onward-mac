#pragma once
// Alternative software bootstrap follows main's observed callback-before-map
// ordering. It supplies local data/BSS/AA0 and control bytes, without pre-map.
// Peripheral boot/IRQ/controller and physical DIV0_TRP remain unverified.
#include "onward/software_prepare.hpp"
namespace onward {
template<class View> class SoftwareBootstrapCore {
public:
    explicit SoftwareBootstrapCore(View& state) noexcept:state_(state) {}
    bool prepare(std::span<const std::uint32_t,202> words,const SoftwareControls& controls) {
        if(!controls.valid()) return false;
        state_.reset();StartupMemoryCore<View>(state_).initialize(words);
        InitializeCore<View>(state_).initialize();
        for(unsigned i=0;i<controls.hidden.size();++i) state_.put(0x24000744u+i*4u,controls.hidden[i]);
        for(unsigned i=0;i<controls.packet.size();++i) state_.put(0x24000718u+i,controls.packet[i],1);
        if constexpr(requires {state_.onBootstrapReady();}) state_.onBootstrapReady();
        return true;
    }
private:
    View& state_;
};
} // namespace onward
