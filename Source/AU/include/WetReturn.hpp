#pragma once
#include <cmath>
namespace study {
// Small-signal wet-to-dry transfer, calibrated with the four R539 tones.
// Host boundary only: no changes to the internal DSP, source, dry or trim.
// The magnitude model does not identify physical codec phase. Use the
// minimum-phase solution, with one independent history per channel.
class WetReturn {
    double b0{}, b1{}, a1{}, history[2]{};
public:
    explicit WetReturn(unsigned hz) noexcept {
        constexpr double attenuationDb = -1.4586313651836156;
        constexpr double corner = 10919.958364982578;
        struct Constraint { double power, slope; };
        auto at=[&](double frequency) {
            double x=frequency/corner;
            double power=1.0/(1.0+x*x);
            double sn=std::sin(3.14159265358979323846*frequency/double(hz));
            return Constraint{power,(1.0-power)/(4.0*sn*sn)};
        };
        // Meet DC and two interior points of 1/(1+(f/fc)^2) in power.
        auto lo=at(6000.0),hi=at(12000.0);
        double a=(lo.slope-hi.slope)/(lo.power-hi.power);
        double b=lo.slope-a*lo.power;
        a1=2.0*a/(1.0+2.0*a+std::sqrt(1.0+4.0*a));
        double zero=2.0*b/(1.0-2.0*b+std::sqrt(1.0-4.0*b));
        b0=std::pow(10.0,attenuationDb/20.0)*(1.0-a1)/(1.0+zero);
        b1=b0*zero;
    }
    void reset() noexcept {history[0]=history[1]=0.;}
    float process(int ear,float in) noexcept {
        double y=b0*in+history[ear];
        double next=b1*in+a1*y;
        history[ear]=(std::abs(next)<1.e-30 ? 0.0 : next);
        return static_cast<float>(y);
    }
};
}
