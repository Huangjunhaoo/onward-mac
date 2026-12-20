#pragma once
// No startup policy is inferred here. Caller imports the complete generated
// state once and supplies the explicit observed event order thereafter.
#include "onward/main.hpp"
#include "onward/receiver.hpp"
#include <span>
#include <stdexcept>
namespace onward {
template<class View> class GeneratedSession {
public:
    explicit GeneratedSession(View& state):state_(state),main_(state),receiver_(state){}
    GeneratedSession(const GeneratedSession&)=delete;
    GeneratedSession& operator=(const GeneratedSession&)=delete;
    void supplyPcm32(std::span<const std::uint32_t,128> words){for(unsigned i=0;i<128;++i)state_.untracedPut(0x38000000u+i*4u,words[i],4);}
    void stageWire(std::span<const std::uint8_t,14> bytes){for(unsigned i=0;i<14;++i)state_.untracedPut(0x38000400u+i,bytes[i],1);}
    void ready(unsigned half){if(half>1)throw std::runtime_error("Invalid ready half");main_.ready(half);}
    void receive(){receiver_.complete();}
    // Internal clock event at a caller-specified session boundary.
    // The renderer consumes a changed parity once. Keep the raw word:
    // signed range checks belong to the renderer and parameter mapper.
    void clockEdge() {
        const auto previous = state_.get(0x240208c0u);
        state_.put(0x240208c0u, previous == 0u ? 1u : 0u);
        const auto elapsed = state_.get(0x240421d0u);
        state_.put(0x240208d8u, elapsed - 800u);
        state_.put(0x240421d0u, 0u);
        state_.put(0x240208c8u, 1u);
        state_.put(0x240208ccu, 1u);
    }
    [[nodiscard]] bool poll(){return main_.poll();}
private:
    View& state_;MainCore<View> main_;ReceiverCore<View> receiver_;
};
} // namespace onward
