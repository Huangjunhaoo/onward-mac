#pragma once
// Explicit control-stage/commit cuts; raw is a supplied internal P10 byte.
// This does not assign a public MIDI CC identity to the internal byte.
#include "onward/capture.hpp"
#include <cassert>
#include <cmath>
namespace onward {
template<class View> class ControlCore {
public:
    explicit ControlCore(View& state) noexcept:state_(state) {}
    void stage(std::uint8_t raw) {
        const auto desired=(raw>>6u)&1u;state_.put(0x240007a2,desired,1);state_.put(0x2400081c,desired);
        if(desired!=state_.get(0x24000820)) state_.put(0x24000840,1,1);
    }
    bool tick(std::uint32_t* committedRoute=nullptr) {
        const bool pending=state_.get(0x24000840,1)!=0;const auto old=asFloat(state_.get(0x24000844));
        const auto x=static_cast<float>(pending?static_cast<double>(old)-0.001:static_cast<double>(old)+0.001);
        state_.put(0x24000844,asBits(x));
        if(pending && x<=0.0f) {commit(committedRoute);return true;}
        if(!pending && x>=1.0f) state_.put(0x24000844,asBits(1.0f));
        return false;
    }
    void commit(std::uint32_t* committedRoute=nullptr) {
        state_.put(0x24000844,0);
        const auto flag=state_.get(0x2400081c);assert(flag<=1);
        const auto other=state_.get(0x24000830);
        state_.put(0x24000834,other);
        const auto index=state_.get(0x240007f4);assert(index<5);
        const auto reverse=state_.get(0x24000828);
        state_.put(0x240007d0,asBits(static_cast<float>(100u*(1u-other))));
        const auto hold=1u+500u*(1u-flag);state_.put(0x24029f4c,hold);
        const auto left=state_.get(0x24000000+4u*index),right=state_.get(0x24000014+4u*index),aux=state_.get(0x24029f6c);
        const auto route=state_.get(0x240007e4);
        state_.put(0x240007e0,route);
        if(committedRoute)*committedRoute=route;
        state_.put(0x2400083c,state_.get(0x24000838));state_.put(0x24000840,0,1);state_.put(0x2402a00c,0,2);
        const float direction=static_cast<float>(std::bit_cast<std::int32_t>(reverse));
        state_.put(0x24000898,asBits(direction));state_.put(0x2400089c,asBits(direction));state_.put(0x24000824,reverse);state_.put(0x24000820,flag);state_.put(0x24029f50,hold);
        const auto count=(2u-flag)*8u;state_.put(0x240000f4,count);state_.put(0x24029ed4,asBits(1.0f/static_cast<float>(count)));
        state_.put(0x240007f0,index);state_.put(0x240007f8,left);state_.put(0x240007fc,right);state_.put(0x24029f68,aux);
    }
private:
    View& state_;
};
} // namespace onward
