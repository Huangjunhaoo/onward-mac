#pragma once
#include <array>
#include <bit>
#include <cstdint>
// Local control and signal defaults. The public profile interface uses
// byte offsets into its own emulated state. Unused storage stays zero.
// There is no C library state, address table, board configuration or ROM input.
namespace fresh_profile {
consteval auto makeAudioDefaults(){
    std::array<std::uint32_t,202> state{};
    const auto set=[&](unsigned byteOffset,float x){
        state[byteOffset/4]=std::bit_cast<std::uint32_t>(x);
    };
    // Five paired responses selected by a committed routing change.
    constexpr std::array<float,5> a{0,0,1,.5f,.5f},b{0,1,1,1.5f,1.5f};
    for(unsigned j=0;j<5;++j){set(4*j,a[j]);set(20+4*j,b[j]);}
    state[40/4]=1;
    // Per-ear unity, octave intervals in reciprocal pairs, and a neutral end.
    for(unsigned offset=44;offset<=128;offset+=4)set(offset,1);
    for(unsigned base:{52u,76u}){
        for(unsigned j=0;j<2;++j){
            const auto speed=float(2u<<j);
            set(base+8*j,1.f/speed);
            set(base+8*j+4,speed);
        }
    }
    for(unsigned ear:{0u,4u})set(132+ear,.1f);
    state[140/4]=1;
    set(144,1);set(148,1);
    state[152/4]=31250;
    // Both engines begin with no young capture and two passes available.
    for(unsigned offset=156;offset<=176;offset+=4)state[offset/4]=2u*32767u;
    for(unsigned offset:{180u,184u})state[offset/4]=2;
    // Fade divisor table, active slots and neutral rates.
    for(unsigned j=0;j<14;++j)set(188+4*j,j<8 ? float(8-j) : j==8 ? .5f : .25f);
    state[244/4]=8;
    for(unsigned offset:{248u,252u,256u})set(offset,1);
    for(unsigned j=0;j<5;++j){
        set(260+4*j,1.f/float(2u<<j));
        set(280+4*j,1.f/float(2u<<(j&1u)));
    }
    set(300,1);set(304,1);
    state[308/4]=1; // multiplicative random generator
    set(312,-1);set(316,1);set(320,1);
    // Constants for the finite output nonlinearity.
    set(796,1.e-30f);set(800,2);set(804,1);
    return state;
}
inline constexpr auto initialWords=makeAudioDefaults();
}
