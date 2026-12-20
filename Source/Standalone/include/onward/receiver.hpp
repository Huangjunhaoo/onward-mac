#pragma once
// Reconstructed 0x08005214 over explicitly local state. No physical UART/MIDI.
// Contract: a locked offset is0..13; no asynchronous mutation within this call.
// The acquisition call only latches a position. It does not publish a packet.
#include <bit>
#include <cstdint>
namespace onward {
template<class View> class ReceiverCore {
public:
    explicit ReceiverCore(View& state) noexcept : state_(state) {}
    void complete() {
        constexpr std::uint32_t flag=0x24042204u,offset=0x24042208u,scratch=0x2404220cu;
        constexpr std::uint32_t wire=0x38000400u,parameters=0x24000718u;
        if((state_.get(flag,1)^1u)!=0) {
            for(std::uint32_t i=0;i<14;++i) {
                if(state_.get(wire+i,1)==0xc4u) {
                    state_.put(offset,i);state_.put(flag,1u,1);break;
                }
            }
            return;
        }
        for(std::uint32_t i=0;i<14;++i) {
            state_.put(scratch,i-state_.get(offset));
            if(std::bit_cast<std::int32_t>(state_.get(scratch))<0)
                state_.put(scratch,state_.get(scratch)+14u);
            const auto destination=state_.get(scratch);
            const auto value=state_.get(wire+i,1);
            state_.put(parameters+destination,value,1);
        }
    }
private:
    View& state_;
};
} // namespace onward
