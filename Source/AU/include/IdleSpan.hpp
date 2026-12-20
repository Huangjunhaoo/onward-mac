#pragma once
#include "onward/generated_session.hpp"
#include "onward/generated_state.hpp"
#include <cstring>
#include <algorithm>
namespace study {
// Only for a local payload with no asynchronous readers, IRQs or controls
// inside the interval. The instruction observer always uses MainCore::poll.
template<class State> inline bool idleSpan(State& s, unsigned count) {
 using W=std::uint32_t;
 if(s.failed()||s.get(0x24000710,1))return false;
 if(!count)return true;
 constexpr W counters[]={0x240208ec,0x240208f0,0x24020984,0x24020988};
 constexpr W wraps[]={65534,16384,32767,8192};
 W at[4];bool fast=count<=8192;
 for(unsigned j=0;j<4;++j){at[j]=s.get(counters[j]);fast&=at[j]<wraps[j];}
 constexpr W from[]={0x2402094c,0x2402096c};
 constexpr W to[]={0x24020944,0x24020964};
 for(unsigned family=0;family<2;++family)for(unsigned ear:{0u,4u}){
  for(W reg:{from[family],to[family]}){
   auto x=s.get(reg+ear);fast&=(x==0||x==wraps[family+2]);
  }
 }
 if(!fast){
  onward::GeneratedSession<State> stream(s);
  for(unsigned i=0;i<count;++i)if(stream.poll()||s.failed())return false;
  return true;
 }
 constexpr auto sampleOffset=[](){
  std::size_t n=0;
  for(int j=0;j<12;++j)n+=onward::GeneratedState::ranges[j][1];
  return n;
 }();
 static_assert(onward::GeneratedState::ranges[12][0]==0x30000000 &&
   onward::GeneratedState::ranges[12][1]>=2*65534*2 &&
   onward::GeneratedState::ranges[0][0]==0x24000000 &&
   0x8ac+4*(16385+16384)<=0x208b4);
 auto bytes=s.payload();
 for(unsigned family=0;family<2;++family)for(unsigned ear=0;ear<2;++ear){
  const unsigned o=ear*4,word=family?4u:2u;
  auto* first=bytes.data()+(family?0x8ac+4*ear*16385:sampleOffset+ear*65534*2);
  const bool clear=onward::asFloat(s.get(0x24029fc0+family*8+o))==0.f;
  if(!clear && onward::asFloat(s.get(0x24020904+family*8+o))!=1.f)continue;
  const auto a=s.get(from[family]+o),b=s.get(to[family]+o);
  if(!clear&&a==b)continue;
  const unsigned ring=family+(clear?0u:2u);
  const auto update=[&](unsigned i,unsigned n){
   if(clear)std::memset(first+word*i,0,word*n);
   else std::memcpy(first+word*(i+b),first+word*(i+a),word*n);
  };
  auto n=std::min(count,wraps[ring]-at[ring]);
  update(at[ring],n);
  if(n<count)update(0,count-n);
 }
 for(unsigned j=0;j<4;++j)s.put(counters[j],(at[j]+count)%wraps[j]);
 return true;
}
}
