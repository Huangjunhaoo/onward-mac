#pragma once
// New software instance policy, not an emulation of original physical boot.
// Caller supplies raw immutable initial words and internal controller values.
// Local ARM constructors have proven DSP identity in this image and are omitted.
// All backing is reset here; never call concurrently with audio processing.
#include "onward/startup_memory.hpp"
#include "onward/initialize.hpp"
#include "onward/mapper.hpp"
namespace onward {
struct SoftwareControls {
    std::array<std::uint32_t,7> hidden{};
    std::array<std::uint8_t,14> packet{};
    bool valid() const noexcept {
        if(packet[7]>6) return false;
        for(auto value:hidden) if(value>255) return false;
        return true;
    }
};
template<class View> class SoftwarePrepareCore {
public:
    explicit SoftwarePrepareCore(View& state) noexcept:state_(state) {}
    bool prepare(std::span<const std::uint32_t,202> initialWords,const SoftwareControls& controls) {
        if(!controls.valid()) return false; // Entire rejection precedes mutation.
        state_.reset();
        StartupMemoryCore<View>(state_).initialize(initialWords);
        InitializeCore<View>(state_).initialize();
        for(unsigned i=0;i<controls.hidden.size();++i) state_.put(0x24000744u+i*4u,controls.hidden[i]);
        for(unsigned i=0;i<controls.packet.size();++i) state_.put(0x24000718u+i,controls.packet[i],1);
        if constexpr(requires {state_.onPrepareBoundary(0u);}) state_.onPrepareBoundary(0u);
        MapperCore<View>(state_).map();
        if constexpr(requires {state_.onPrepareBoundary(1u);}) state_.onPrepareBoundary(1u);
        return true;
    }
private:
    View& state_;
};
} // namespace onward
