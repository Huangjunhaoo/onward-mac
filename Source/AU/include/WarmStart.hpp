#pragma once
#include "../panel/Controls.hpp"
#include "onward/generated_session.hpp"
#include <bit>
namespace study {
// Software start with no signal. Run the normal mapper, audio steps and
// maintenance until both length smoothers and every usable slot are valid.
// A zero period can persist across many outer wraps. Never patch slot RAM.
template<class State> bool periodsReady(const State& s) {
 for(unsigned ear:{0u,1u}) {
  for(unsigned a:{0x24028d60u,0x24028d68u})
   if(!(std::bit_cast<float>(s.get(a+4*ear))>=1.f))return false;
  for(unsigned lane:{0x24028bd0u,0x24028d70u})
   for(unsigned slot=0;slot<16;++slot)
    if(!s.get(lane+4*(slot+50*ear)))return false;
 }
 return true;
}
template<class State> unsigned warmStart(State& s){
 onward::GeneratedSession<State> stream(s);
 Panel boot;boot.knobs[2]=boot.knobs[3]=boot.knobs[16]=0;boot.manual=true;
 // Pin the R210B silent schedule even as new user defaults change.
 boot.knobs[11]=0;boot.knobs[18]=64;
 boot.knobs[22]=0;boot.knobs[27]=1;
 Mapping m;auto snap=m.make(boot,0);
 // Boot is a frozen wire schedule (R210B), independent of user knob units.
 constexpr uint16_t startupLength=10442;
 snap.base[12]=uint8_t(startupLength);snap.base[13]=uint8_t(startupLength>>8);
 constexpr std::array<uint32_t,128> zero{};
 for(unsigned b=0;b<16384;++b){
  if(b){stream.stageWire(snap.slotFrame(b==1?0:(b-2)%7));stream.receive();}
  stream.ready(b%2);stream.supplyPcm32(zero);
  if(!stream.poll()||stream.poll()||s.failed()) return 0;
  if((b&1) && b>=8 && periodsReady(s))return b+1;
 }
 return 0;
}
// Preparation only. A new software instance represents a pedal already
// switched to its initial sound. A real-time switch during playback always
// follows the regular trigger path, including retriggers into a busy bank.
template<class State> bool capturable(const State& s,const Panel& p) {
 if(!periodsReady(s))return false;
 if(s.get(0x240007a4,1)!=unsigned(p.knobs[2]>.5f) ||
    s.get(0x240007a6,1)!=unsigned(p.knobs[3]>.5f))return false;
 for(auto o:{0u,4u}){
  if(p.knobs[2]>.5f && (s.get(0x240209bc+o)||s.get(0x240209dc+o)||
        !s.get(0x240209cc+o)||s.get(0x2400009c+o)<=s.get(0x24029f5c+o)))return false;
  if(p.knobs[3]>.5f && (s.get(0x240209c4+o)||s.get(0x240209e4+o)||
        !s.get(0x240209d4+o)))return false;
 }
 return true;
}
template<class State> unsigned settleSound(State& s,const Panel& p){
 onward::GeneratedSession<State> stream(s);
 Mapping preview;const auto wire=preview.make(p,0);
 constexpr std::array<uint32_t,128> zero{};
 // Stop on the first even boundary after a full hidden-control rotation
 // with both the writer and reader ready. The upper bound is a fault,
 // never a replacement readiness signal.
 for(unsigned b=0;b<32768;++b){
  stream.stageWire(wire.slotFrame(b%7));stream.receive();
  stream.ready(b%2);stream.supplyPcm32(zero);
  if(!stream.poll()||stream.poll()||s.failed())return 0;
  if((b&1) && b>=7 && capturable(s,p))return b+1;
 }
 return 0;
}
}
