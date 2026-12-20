#pragma once
#include "FreeSizeScale.hpp"
#include "onward/BenchTime.hpp"
struct ParamSpec {const char *id,*label; float lo,hi,step,initial; const char *choices;};
inline constexpr ParamSpec spec[]={
#include "Parameters.inc"
};
#include "PerformanceControls.hpp"
#include "onward/parameter_sequence.hpp"
namespace study {
using namespace onward::performance;
inline constexpr int division[]{96,72,48,36,24,18,12,8,6};
struct Panel {
 uint64_t mixCommand=0;
 bool calibrateMix=false;
 Knobs knobs{};
 Options options{};
 bool manual=false,holdG=false,holdF=false;
 bool miso=false,second=false,muted=false,cablePair=false;
 float freezeTrim=1,input=1,output=1;
 int expression=-1;
 bool reverseExpression=false;
 float receivedBpm=0;
 Panel(){
  for(size_t i=0;i<knobs.size();++i)knobs[i]=spec[i].initial;
  for(size_t i=0;i<options.size();++i)options[i]=settings[i].initial;
  knobs[3]=1;
 }
};
inline float sensitivity(float db) noexcept {
 constexpr float scale[]={-12,-40,-42,-44,-60};
 constexpr float amount[]={0,32,64,96,127};
 int i=0;while(i<3 && db<scale[i+1])++i;
 return (amount[i]+(amount[i+1]-amount[i])*(db-scale[i])/(scale[i+1]-scale[i]))/127.f;
}
inline void express(Knobs& k,const Options& o,float f) noexcept {
 if(!hasTargets(o)){k[0]=f*100;return;}
 constexpr int idx[]={4,16,9,13,12};
 for(int i=0;i<5;++i)if(o[size+i]){
  int j=(i==0 && k[22]>.5f)?5:idx[i];
  float start=o[sweep]?1.f:0.f;
  float end=j==4?float(onward::freeSize::positionForMs(k[j])):(k[j]-spec[j].lo)/(spec[j].hi-spec[j].lo);
  float z=start+(end-start)*f;
  k[j]=j==4?float(onward::freeSize::atPosition(z)):std::round(spec[j].lo+z*(spec[j].hi-spec[j].lo));
 }
}
// The position increments before the L-402 test. A saturated primary
// window crosses below zero after 401 decrements, giving L-2 ticks.
// Only turn free-running user periods into a wire word here. Received
// edge durations and raw packets are already native quantities.
inline long cycleWord(double ms,bool follow) noexcept {
 constexpr long firstDecline=402, decrements=401;
 const long offset=follow?0:firstDecline+1-decrements;
 return std::clamp(std::lround(ms*(onward::bench::tickHz/1000.))+offset,1000l,32766l);
}
inline uint8_t byte(float x){return static_cast<uint8_t>(std::lround(255.f*std::clamp(x,0.f,1.f)));}
inline float center(float raw){return raw<=64?raw/128.f:.5f+(raw-64.f)/126.f;}
// OCTAVE, TEXTURE, FILTER and USER FADE use a seven-bit position.
 // Keep the full-range MIDI to percent law for MIX and BALANCE separate.
 // This is a model of the observed response, not a wire capture.
inline uint8_t position7(float value) noexcept {
 return onward::controlPosition::encode(static_cast<int>(std::lround(value)));
}
struct Mapping {
 Modulation modulation;
 bool tokenG{},tokenF{};
 unsigned pendingG=0,pendingF=0;
 Knobs effective{};
 void retrigger(bool freeze) noexcept {auto& q=freeze?pendingF:pendingG;if(q!=UINT32_MAX)++q;}
 // Reconstruct a software producer. Public controls and internal bytes stay distinct.
 onward::ParameterSnapshot make(const Panel& panel,double seconds,bool publish=true){
  auto& k=effective;k=panel.knobs;const auto& o=panel.options;
  if(panel.expression>=0){
   float f=std::clamp(panel.expression,0,127)/127.f;
   express(k,o,panel.reverseExpression?1-f:f);
   modulation={};
  }else modulation.apply(k,o,seconds);
  const bool engageG=k[2]>.5f,engageF=k[3]>.5f;
  if(publish){
   if(!engageG)pendingG=0;
   if(!engageF)pendingF=0;
   if(pendingG){tokenG=!tokenG;--pendingG;}
   if(pendingF){tokenF=!tokenF;--pendingF;}
  }
  const bool follow=k[22]>.5f && panel.receivedBpm>0;
  const double tempo=std::clamp(follow?panel.receivedBpm:k[23],20.f,300.f);
  const int clocks=division[std::clamp(int(k[5]),0,8)];
  const double ms=k[22]>.5f?60000.*clocks/(24.*tempo):k[4];
  const auto period=cycleWord(ms,follow);
  onward::ParameterSnapshot snap{};
  auto& p=snap.base;p[0]=onward::controlPosition::frameMarker;
  p[1]=8u | unsigned(k[22]>.5f) | (o[trails]?16u:0u);
  p[2]=byte(k[0]*.01f);p[3]=position7(k[12]);p[4]=byte(k[16]/127);
  p[5]=byte(k[9]/127);p[6]=position7(k[13]);
  p[9]=(int(k[17])+1)|((int(k[10])+1)<<2)|((int(k[14])+1)<<4);
  p[10]=(!panel.manual)|((k[6]<.5f)<<1)|((k[26]<.5f)<<2)|((!o[duck])<<3)|((!o[sidechain])<<4)|((k[27]<.5f)<<6);
  p[11]=engageF|((panel.holdF&&engageF)<<1)|(engageG<<2)|((panel.holdG&&engageG)<<3)|(tokenG<<4)|(tokenF<<5)|((k[27]>.5f)<<7);
  p[12]=period&255;p[13]=(period>>8)&255;
  auto& h=snap.hidden;
  h[0]=byte(sensitivity(k[8]));h[1]=byte(k[1]*.01f);
  h[2]=byte(o[depth]/127);h[3]=byte(k[18]/127);
  // USER FADE uses a seven-bit position. Preserve eight equal bins
  // through the receiver's floor(8 * wire / 255) operation. Supplying
  // a full-range 255 creates a ninth, half-cycle setting at the top.
  // This models the observed bucket law, not a readout of the wire.
  h[4]=position7(k[11]);
  h[5]=position7(k[15]);
  // The three routing pairs use 1 = Glitch, 2 = both, 3 = Freeze.
  h[6]=(int(k[21])+1)|((int(k[19])+1)<<2)|((int(k[20])+1)<<4);
  return snap;
 }
};
}
