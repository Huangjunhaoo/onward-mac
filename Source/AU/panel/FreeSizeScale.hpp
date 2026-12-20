#pragma once
#include <algorithm>
#include <array>
#include "ControlPosition.hpp"
#include "onward/BenchTime.hpp"
#include <cmath>

namespace onward::freeSize {
inline constexpr double minimum=63.9324, maximum=1036.8375;
inline constexpr int intervals=252;

// A research control law, inferred from previously inspected recordings.
// Preserve the millisecond endpoints and the software processing clock.
inline constexpr unsigned freeTicks(unsigned index) {
    return 1998u + (30767u * index) / 255u;
}
inline constexpr double exactAtCC(int value) {
    const unsigned u=controlPosition::encode(value);
    const unsigned index=2*u/5+3*u*u*u/(5u*255u*255u);
    return minimum+(maximum-minimum)*double(freeTicks(index)-freeTicks(0))/
                                   double(freeTicks(intervals)-freeTicks(0));
}
inline constexpr double atCC(int value) {
    const double target=exactAtCC(value);
    if(target<=minimum || target>=maximum)return std::clamp(target,minimum,maximum);
    // Round to the panel lattice without crossing a half-sample edge.
    const int units=int((target-minimum)*1000.+.5);
    const double candidate=minimum+units*.001;
    const int delta=int(target*(bench::tickHz/1000.)+.5)-int(candidate*(bench::tickHz/1000.)+.5);
    return minimum+(units+delta)*.001;
}
inline double atPosition(double position) {
    const double x=std::clamp(position,0.,1.)*127.;
    const int a=int(x);
    return atCC(a)+(x-a)*(atCC(a+1)-atCC(a));
}
inline double positionForMs(double ms) {
    if(ms<=minimum)return 0.;
    if(ms>=maximum)return 1.;
    int lo=0,hi=127;
    while(hi-lo>1){
        const int mid=(lo+hi)/2;
        if(atCC(mid)<=ms)lo=mid;else hi=mid;
    }
    return (lo+(ms-atCC(lo))/(atCC(hi)-atCC(lo)))/127.;
}
// Legacy sessions stored the time at a position on the five-anchor linear
// dial. Preserve that position once when reading the old state.
inline double fromLegacyMs(double ms) {
    constexpr std::array<double,5> cc{0,32,64,96,127};
    constexpr std::array<double,5> oldMs{minimum,168.1505,334.1571,608.2857,maximum};
    ms=std::clamp(ms,minimum,maximum);
    const int hi=int(std::lower_bound(oldMs.begin()+1,oldMs.end()-1,ms)-oldMs.begin());
    const double slope=(oldMs[hi]-oldMs[hi-1])/(cc[hi]-cc[hi-1]);
    double pos=cc[hi-1]+(ms-oldMs[hi-1])/slope;
    if(std::abs(pos-std::round(pos))*slope<=.051)pos=std::round(pos);
    return atPosition(pos/127.);
}
}
