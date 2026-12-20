#pragma once
// Restricted original-window cosine path,0..6.284 radians. This is not a
// general replacement for a host cosine or the original large-argument libm.
#include "onward/capture.hpp"
#include <cassert>
#include <cmath>
namespace onward {
class WindowCore {
public:
    static constexpr std::uint32_t angleStepBits=0x39c90fdb;
    static float cosine(float x) {
        assert(std::isfinite(x) && x>=0.0f && static_cast<double>(x)<=6.284);
        const auto band=(asBits(x)>>20u)&0x7ffu;const double xd=x;
        if(band<0x3f4) {
            if(band<0x398) return 1.0f;
            return cosineKernel(xd*xd,0);
        }
        const double scaled=xd*literal(0x20);
        const auto q=(static_cast<std::uint64_t>(scaled)+0x800000ull)>>24u;
        const double residual=std::fma(-static_cast<double>(q),literal(0x28),xd);
        const double z=residual*residual;const unsigned base=(q&2u)==0?0u:14u;
        if((q&1u)==0) return cosineKernel(z,base);
        double a=literal(static_cast<unsigned>(q&3u)*8u)*residual;
        const double b=z*a;
        const double coeff=std::fma(literal(0x68,base),z,literal(0x60,base));
        const double high=z*b;a=std::fma(literal(0x58,base),b,a);
        return static_cast<float>(std::fma(coeff,high,a));
    }
    template<class View> static float generate(View& state) {
        float x=0.0f;
        for(unsigned i=0;i<16384;++i) {
            const float y=cosine(x),difference=1.0f-y,window=difference*0.5f;
            state.put(0x2402a028u+i*4u,asBits(window));
            if constexpr(requires {state.onWindowItem(i,x,y);}) state.onWindowItem(i,x,y);
            x=x+asFloat(angleStepBits);
        }
        return x;
    }
private:
    // Byte-identified floating constants, expressed as mathematical literals.
    // No original opcode, firmware image or generated table is embedded here.
    inline static constexpr std::array<std::uint64_t,28> words {
        0x3ff0000000000000ull,0xbff0000000000000ull,0xbff0000000000000ull,0x3ff0000000000000ull,
        0x41645f306dc9c883ull,0x3ff921fb54442d18ull,0x3ff0000000000000ull,0xbfdffffffd0c621cull,
        0x3fa55553e1068f19ull,0xbf56c087e89a359dull,0x3ef99343027bf8c3ull,0xbfc555545995a603ull,
        0x3f81107605230bc4ull,0xbf2994eb3774cf24ull,
        0x3ff0000000000000ull,0xbff0000000000000ull,0xbff0000000000000ull,0x3ff0000000000000ull,
        0x41645f306dc9c883ull,0x3ff921fb54442d18ull,0xbff0000000000000ull,0x3fdffffffd0c621cull,
        0xbfa55553e1068f19ull,0x3f56c087e89a359dull,0xbef99343027bf8c3ull,0xbfc555545995a603ull,
        0x3f81107605230bc4ull,0xbf2994eb3774cf24ull
    };
    static double literal(unsigned offset,unsigned base=0) noexcept {return std::bit_cast<double>(words[base+offset/8u]);}
    static float cosineKernel(double z,unsigned base) {
        const double square=z*z;
        const double coeff=std::fma(z,literal(0x50,base),literal(0x48,base));
        double a=std::fma(z,literal(0x38,base),literal(0x30,base));
        const double cube=z*square;a=std::fma(square,literal(0x40,base),a);
        return static_cast<float>(std::fma(coeff,cube,a));
    }
};
} // namespace onward
