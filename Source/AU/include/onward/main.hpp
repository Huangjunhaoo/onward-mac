#pragma once
// Sequential bounded main poll and explicit ready notifications, not a CPU/IRQ
// scheduler. Repeated ready notifications overwrite one shared pending flag.
#include "onward/block.hpp"
#include "onward/mapper.hpp"
namespace onward {
template<class View> class MainCore {
public:
    explicit MainCore(View& state) noexcept:state_(state),block_(state),mapper_(state),capture_(state) {}
    void ready(unsigned half) {assert(half<2);state_.put(0x24000710,half+1u,1);state_.put(0x24000714,half*64u,2);state_.put(0x24000712,half*32u,2);}
    [[nodiscard]] bool poll() {
        const bool active=state_.get(0x24000710,1)!=0;
        if(active) {if(!block_.process32(state_.get(0x24000714,2))) return false;if constexpr(requires {state_.onPollAfterBlock();}) state_.onPollAfterBlock();mapper_.map();state_.put(0x24000710,0,1);}
        if(!capture_.maintain())return false;
        return active;
    }
private:
    View& state_;BlockCore<View> block_;MapperCore<View> mapper_;CaptureCore<View> capture_;
};
} // namespace onward
