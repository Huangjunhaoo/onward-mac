#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace study {
// Local 24 PPQN source. The phase numerator is carried between calls so that
// neither host block boundaries nor tempo changes quantize musical time.
class LocalClock {
 std::uint64_t pulses=0;
 std::uint32_t fraction=0;
 bool running=false;
public:
 void reset() noexcept {running=false;}
 // Sampling a moving division before the pulse would let the host
 // block length change which phase of the ramp is used. Split just
 // before the next tick. A tick due now is handled by advance().
 unsigned untilNextTick(unsigned hz,float bpm) const noexcept {
  const std::uint32_t den=hz*600u;
  const std::uint32_t step=24u*static_cast<unsigned>(std::lround(std::clamp(bpm,20.f,300.f)*10.f));
  const auto phase=!running?0u:(fraction>=den?fraction-den:fraction);
  return (den-phase+step-1u)/step;
 }
 template<class Emit> bool advance(unsigned hz,float bpm,int division,unsigned n,Emit&& emit) noexcept {
  if(!n)return true;
  const std::uint32_t den=hz*600u;
  const std::uint32_t step=24u*static_cast<unsigned>(std::lround(std::clamp(bpm,20.f,300.f)*10.f));
  if(!running){running=true;fraction=0;pulses=0;if(!emit(0))return false;}
  unsigned i=0;
  while(i<n){
   if(fraction>=den){
    fraction-=den;
    if(++pulses%static_cast<unsigned>(division)==0 && !emit(i))return false;
   }
   const unsigned advance=std::min(n-i,(den-fraction+step-1)/step);
   fraction+=step*advance;i+=advance;
  }
  return true;
 }
};
}
