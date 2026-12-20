#pragma once
// Complete local DSP initializer only. Caller owns prior state and startup.
// The untouched reciprocal slots, second F bank and runtime words are deliberate.
#include "onward/window.hpp"
namespace onward {
template<class View> class InitializeCore {
    View& state;
public:
    explicit InitializeCore(View& view) noexcept:state(view) {}
    float initialize() {
        const float endAngle=WindowCore::generate(state);
        if constexpr(requires {state.onInitializeBoundary(0u,endAngle);}) state.onInitializeBoundary(0u,endAngle);
        for(unsigned slot=0;slot<50;++slot) {
            for(unsigned ear=0;ear<2;++ear) {
                const auto offset=(ear*50u+slot)*4u;
                state.put(0x24028bd0u+offset,1000);
                state.put(0x24028f00u+offset,0);
                state.put(0x24028d70u+offset,1000);
                state.put(0x24028f00u+offset,0);
            }
        }
        for(unsigned index=0;index<65534;++index)
            for(unsigned ear=0;ear<2;++ear)
                state.put(0x30000000u+(ear*65534u+index)*2u,0,2);
        for(unsigned index=0;index<8192;++index)
            for(unsigned ear=0;ear<2;++ear)
                state.put(0x240008acu+(ear*16385u+index)*4u,0);
        if constexpr(requires {state.onInitializeBoundary(1u,endAngle);}) state.onInitializeBoundary(1u,endAngle);
        return endAngle; // C++ diagnostic, not a reconstructed ARM return ABI.
    }
};
} // namespace onward
