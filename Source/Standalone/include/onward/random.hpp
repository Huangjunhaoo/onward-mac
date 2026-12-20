#pragma once
#include "onward/capture.hpp"
#include <cstdint>
namespace onward {
template<class View> class RandomCore {
public:
    explicit RandomCore(View& state) noexcept : state_(state) {}
    float next(const char* purpose=nullptr) {
        // Full32-bit persistent state, modulo2^32 multiplication. The output
        // masks31 bits only after state update. It can round to exactly1.0f.
        const std::uint32_t state=state_.get(0x24000134)*16807u;
        state_.put(0x24000134,state);
        const float result=static_cast<float>(static_cast<double>(state&0x7fffffffu)/2147483648.0);
        // Optional offline observer. A production View without this member
        // compiles the branch away; no trace container or allocation lives here.
        if constexpr(requires { state_.onRandomDraw(state,result,purpose); })
            state_.onRandomDraw(state,result,purpose);
        return result;
    }
private:
    View& state_;
};
} // namespace onward
