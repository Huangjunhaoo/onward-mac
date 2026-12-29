#pragma once
#include "WarmStart.hpp"
#include "DryMix.hpp"
#include "WetReturn.hpp"
#include "IdleSpan.hpp"
#include "LocalClock.hpp"
#include "onward/generated_state.hpp"
#include "onward/fixed_callback.hpp"
#include "FreshInstanceProfile.hpp"
namespace study {
// No IO. A single consumer owns this interface. Control changes are serialized
// in input order and received at the next internal 32-frame boundary.
struct LiveState: onward::GeneratedState {
 uint64_t frame=0,failedLoads=0;
 unsigned partialFrames=0;
 float partialLevel=0;
 // Diagnostic only, never added to serialized DSP memory or presets.
 struct TransferFailure {
  uint64_t frame{};
  uint32_t address{};
  unsigned width{};
  bool write{};
 } firstTransferFailure{};
 bool tryPoolRead(uint32_t a,uint32_t& v,unsigned n) noexcept {
  if(tryRead(a,v,n))return true;
  if(!firstTransferFailure.width)firstTransferFailure={frame,a,n,false};
  return false;
 }
 bool tryPoolWrite(uint32_t a,uint32_t v,unsigned n) noexcept {
  if(tryWrite(a,v,n))return true;
  if(!firstTransferFailure.width)firstTransferFailure={frame,a,n,true};
  return false;
 }
 bool tryObservedFreezeRead(uint32_t a,uint32_t& v) noexcept {
  if(tryPoolRead(a,v,4))return true;
  ++failedLoads;return false;
 }
 void onFrameEnd(unsigned,const std::array<uint32_t,2>&) noexcept {++frame;}
 float trim=1,trimTarget=1;
 struct Trim {uint64_t at;float gain;};
 std::array<Trim,256> trims{};
 unsigned trimHead=0,trimCount=0;
 float queuedGain=1;
 bool enqueueGain(uint64_t t,float gain)noexcept{
  if(gain==queuedGain)return true;
  if(trimCount==trims.size())return false;
  trims[(trimHead+trimCount++)%trims.size()]={t,gain};
  queuedGain=gain;return true;
 }
 uint64_t nextPulse[64]{};
 unsigned head=0,pulses=0;
 bool edge(uint64_t when) noexcept {
  if(pulses==64)return false;
  nextPulse[(head+pulses)%64]=when;++pulses;return true;
 }
 void onFrameBegin(unsigned) {
  while(trimCount&&trims[trimHead].at<=frame){
   trimTarget=trims[trimHead].gain;
   trimHead=(trimHead+1)%trims.size();--trimCount;
  }
  while(pulses && nextPulse[head]<=frame){
   onward::GeneratedSession<LiveState>(*this).clockEdge();
   head=(head+1)%64;--pulses;
  }
 }
 void trimFreeze(std::array<float,2>& pair) noexcept {
  trim+=.004f*(trimTarget-trim);
  if(trim!=1){pair[0]*=trim;pair[1]*=trim;}
 }
};
inline float dryLevel(const onward::performance::Knobs& k) noexcept {
 if(k[24]>.5f)return 0;
 if(k[2]<.5f&&k[3]<.5f)return 1;
 // External dry gain only. R535 measured the same DI in three orders.
 // Preserve the exact full-wet endpoint and interpolate fractional panel steps.
 constexpr std::array<float,64> gain{
  1.000000f, 1.000000f, 1.000000f, 0.833637f, 0.833637f, 0.833637f, 0.833637f, 0.833637f,
  0.694689f, 0.694689f, 0.694689f, 0.694689f, 0.694689f, 0.578668f, 0.578668f, 0.578668f,
  0.578668f, 0.481860f, 0.481860f, 0.481860f, 0.481860f, 0.401190f, 0.401190f, 0.401190f,
  0.401190f, 0.333937f, 0.333937f, 0.333937f, 0.277956f, 0.277956f, 0.277956f, 0.231264f,
  0.231264f, 0.231264f, 0.192405f, 0.192405f, 0.192405f, 0.160083f, 0.160083f, 0.133180f,
  0.133180f, 0.133180f, 0.110767f, 0.092110f, 0.092110f, 0.076634f, 0.076634f, 0.063689f,
  0.052969f, 0.052969f, 0.044060f, 0.036602f, 0.030430f, 0.025297f, 0.021023f, 0.017490f,
  0.014525f, 0.010021f, 0.008322f, 0.005737f, 0.003278f, 0.001825f, 0.000787f, 0.000000f,
 };
 const float mix = k[0];
 if (!(mix > 50.f)) return 1.f;
 if (mix >= 100.f) return 0.f;
 const float position = (mix - 50.f) * (63.f / 50.f);
 const unsigned i = std::min(62u, static_cast<unsigned>(position));
 const float fraction = std::min(1.f, position - float(i));
 return gain[i] + fraction * (gain[i+1] - gain[i]);
}
struct Producer {
 static constexpr bool benchTime=true;
 Panel current,scheduled;
 struct Event{uint64_t frame;Panel panel;unsigned g,f;};
 // The input SRC holds 31 host frames plus at most one pending DSP block.
 // Coalesce panel positions for the same mapper tick, retain trigger counts.
 std::array<Event,8> queue{};
 unsigned head=0,size=0,requestsG=0,requestsF=0;
 bool changed=true;
 static DryMix::Point dryPoint(const onward::performance::Knobs& k,const Panel& p) noexcept {
  unsigned route=k[24]>.5f ? 0u : unsigned(k[2]>.5f)+2u*unsigned(k[3]>.5f);
  return {dryLevel(k),route,p.mixCommand,p.calibrateMix};
 }
 struct Dry {uint64_t at;DryMix::Point level;};
 std::array<Dry,16> levels{};
 unsigned read=0,waiting=0;
 uint32_t rate=0,latency=0;
 bool overflow=false;
 static unsigned add(unsigned a,unsigned b)noexcept{return a>UINT32_MAX-b?UINT32_MAX:a+b;}
 bool submit(LiveState& s,uint64_t when) noexcept{
  if(!changed&&!requestsG&&!requestsF)return true;
  const auto boundary=std::max<uint64_t>(32,(when+31)&~uint64_t(31));
  if(!s.enqueueGain(when,current.freezeTrim))return false;
  if(!size||queue[(head+size-1)%queue.size()].frame!=boundary){
   if(size>=queue.size())return false;
   auto& q=queue[(head+size++)%queue.size()];q.frame=boundary;q.g=q.f=0;
  }
  auto& q=queue[(head+size-1)%queue.size()];q.panel=current;
  q.g=add(q.g,requestsG);q.f=add(q.f,requestsF);
  changed=false;requestsG=requestsF=0;return true;
 }
 void advance(uint64_t frame) noexcept{
  while(size&&queue[head].frame<=frame){
   auto& q=queue[head];scheduled=q.panel;
   map.pendingG=add(map.pendingG,q.g);map.pendingF=add(map.pendingF,q.f);
   head=(head+1)%queue.size();--size;
  }
 }
 void pushDry(uint64_t boundary,DryMix::Point value)noexcept{
  if(waiting==levels.size()){overflow=true;return;}
  levels[(read+waiting++)%levels.size()]={onward::bench::clockFor(rate).toHost(boundary)+latency,value};
 }
 DryMix::Point dryAt(uint64_t t)noexcept{
  while(waiting&&levels[read].at<=t){
   targetDry=levels[read].level;read=(read+1)%levels.size();--waiting;
  }
  return targetDry;
 }
 Mapping map;
 unsigned slot=0;
 uint64_t blocks=0;
 DryMix::Point targetDry{};
 const Panel* initial=nullptr;
 unsigned warmBlocks=0,soundBlocks=0;
 Producer()=default;
 explicit Producer(const Panel& p)noexcept:initial(&p){}
 void onInitialized(LiveState& s) {
  warmBlocks=warmStart(s);
  if(!warmBlocks || s.failedLoads)throw std::runtime_error("Unresolved silent start");
  if(initial){
   soundBlocks=settleSound(s,*initial);
   initial=nullptr;
   if(!soundBlocks||s.failedLoads)throw std::runtime_error("Initial sound did not settle");
   slot=soundBlocks%7;
  }
  s.frame=0;
 }
 template<class Supply,class Run> bool call(LiveState& s,const char*,uint32_t entry,Supply supply,Run run){
  if(entry==0x080051ac || entry==0x080051e0) {
   if(warmBlocks){
    bool locked=s.get(0x24042204,1)==1;
    const auto boundary=(s.frame&~uint64_t(31))+32;
    advance(boundary);
    auto packet=map.make(scheduled,32./onward::bench::tickHz,locked).slotFrame(slot);
    for(unsigned i=0;i<14;++i)s.untracedPut(0x38000400u+i,packet[i],1);
    onward::ReceiverCore<LiveState>(s).complete();
    if(locked)slot=(slot+1)%7;
    const auto& k=map.effective;
    pushDry(boundary,dryPoint(k,scheduled));
   }
   ++blocks;
  }
  supply();
  const auto result=run();
  // Explicit software scheduling hypothesis. MainCore has already executed
  // one maintenance pass. StreamingAudioCore still supplies the final idle.
  // Startup and instruction observers retain their frozen poll sequences.
  if(entry==0x08006b86 && result==1 && !idleSpan(s,510)){
   if(s.failed())return false;
   throw std::runtime_error("Unexpected active work during the idle interval");
  }
  return result==1;
 }
};
class Instrument {
 using Adapter=onward::FixedCallbackCore<LiveState,Producer>;
 Producer producer;
 LocalClock localClock;
 Adapter unit;
 WetReturn wetReturn;
 DryMix dryMix;
 uint32_t rate;
 double monoL=0,monoR=0,feedLeft=0;
 float dryGain=1,monitor=1,trim=1,inGain=1;
 // Keep the 3 ms input crossfade. Round to the exact end of a
 // full-scale ramp at both ends. A float accumulator stalls short
 // of 1, and x + (y - x) can still depend on the unused input.
 float inputBlend(double& mix,float target,float own,float other) const noexcept {
  mix+=smooth*(target-mix);
  if(std::abs(target-mix)<=0x1p-25)mix=target;
  if(mix==1.0)return other;
  if(mix==0.0)return own;
  return own+float(mix)*(other-own);
 }
 float smooth;
 std::array<float,64>x{},wet{};
 std::array<float,512>dry{};
 uint64_t hostFrame=0;
 bool first=true;
 // Save the silent, settled state once at prepare time. An AU reset must
 // never rerun the warm-up loop, build SRC tables or allocate an engine.
 LiveState preparedState;
 Producer preparedProducer;
 void savePrepared() noexcept {
  preparedState=state();
  preparedProducer=producer;
 }
 public:
 explicit Instrument(uint32_t hz):unit(hz,fresh_profile::initialWords,{},producer,false),wetReturn(hz),rate(hz),smooth(float(-std::expm1(-1./(.003*hz)))){producer.rate=hz;producer.latency=unit.latencyFrames();savePrepared();}
 Instrument(uint32_t hz,const Panel& p):producer(p),unit(hz,fresh_profile::initialWords,{},producer,false),wetReturn(hz),rate(hz),smooth(float(-std::expm1(-1./(.003*hz)))){producer.rate=hz;producer.latency=unit.latencyFrames();savePrepared();}
 void reset() noexcept {
  unit.resetLive(preparedState);
  producer=preparedProducer;
  localClock={};wetReturn.reset();dryMix={};
  monoL=monoR=feedLeft=0;
  dryGain=monitor=trim=inGain=1;
  x.fill(0);wet.fill(0);dry.fill(0);
  hostFrame=0;first=true;
 }
 unsigned soundPreparationBlocks()const noexcept{return producer.soundBlocks;}
 void set(const Panel& p) noexcept {producer.current=p;producer.changed=true;}
 int latency()const noexcept{return unit.latencyFrames();}
 LiveState& state() noexcept{return unit.coreForConsumer().state();}
 unsigned preparationBlocks()const noexcept{return producer.warmBlocks;}
 uint64_t blocks() const noexcept{return producer.blocks;}
 void anchorTap() noexcept {localClock.reset();}
 void trigger(bool freeze,unsigned count=1) noexcept {auto& q=freeze?producer.requestsF:producer.requestsG;q=Producer::add(q,count);}
 int clocksFor(const Panel& panel)const noexcept {
  // Preview the same modulation phase without advancing time or publishing
  // a new token. All controllers before this F8 count, later ones wait.
  if(!panel.options[onward::performance::size])
   return division[std::clamp(int(panel.knobs[5]),0,8)];
  auto preview=producer.map;
  preview.make(panel,0,false);
  return division[std::clamp(int(preview.effective[5]),0,8)];
 }
 bool pulse() noexcept {return state().edge(onward::bench::clockFor(rate).toDSP(hostFrame));}
 uint64_t time()const noexcept{return hostFrame;}
 // The dry path follows the mapper boundary at the matching output time.
 bool process(const float* left,const float* right,float* outL,float* outR,unsigned n) noexcept {
  const auto& p=producer.current;
  for(unsigned i=0;i<n;++i)if(!std::isfinite(left[i])||!std::isfinite(right[i]))return false;
  if(n&&!producer.submit(state(),onward::bench::clockFor(rate).toDSP(hostFrame)))return false;
  for(unsigned i=0;i<n;){
   unsigned part=std::min<unsigned>(n-i,32-(hostFrame&31u));
   if(p.knobs[22]>.5f && !(p.receivedBpm>0)){
    if(p.options[onward::performance::size] && p.options[onward::performance::ramp] && p.expression<0)
     part=std::min(part,localClock.untilNextTick(rate,p.knobs[23]));
    if(!localClock.advance(rate,p.knobs[23],clocksFor(p),part,[&](unsigned off){
     return state().edge(onward::bench::clockFor(rate).toDSP(hostFrame+off));
    }))return false;
   }else localClock.reset();
   // R550/551 two-cable MISO: right input retains its own signal.
   // Keep the two existing mono selectors isolated. All coefficients use
   // the same ramp so selection changes never briefly enable full double feed.
   const bool sum=p.miso&&p.cablePair;
   float l=p.miso&&!sum&&!p.second?1:0,r=p.miso&&!sum&&p.second?1:0;
   if(first){
    monoL=l;monoR=r;feedLeft=sum?1.:0.;inGain=p.input;trim=p.output;monitor=!p.muted;first=false;
    Mapping initial;initial.make(p,0,false);
    producer.targetDry=Producer::dryPoint(initial.effective,p);
    dryGain=producer.targetDry.level; dryMix.reset(producer.targetDry);
   }
   if(p.knobs[24]>.5f)dryGain=0;
   for(unsigned j=0;j<part;++j){
    inGain+=smooth*(p.input-inGain);
    float a=std::clamp(left[i+j],-1.f,1.f),b=std::clamp(right[i+j],-1.f,1.f);
    x[2*j]=std::clamp(inGain*inputBlend(monoR,r,a,b),-1.f,1.f);
    float rightIn=inputBlend(monoL,l,b,a);
    if(sum||feedLeft!=0)
     rightIn+=inputBlend(feedLeft,sum?1.f:0.f,0.f,a);
    x[2*j+1]=std::clamp(inGain*rightIn,-1.f,1.f);
   }
   if(unit.process(x,wet,part)!=onward::FixedCallbackStatus::ok||producer.overflow)return false;
   for(unsigned j=0;j<part;++j,++hostFrame){
    auto offset=2*(hostFrame%unit.latencyFrames());
    trim+=smooth*(p.output-trim);monitor+=smooth*(float(!p.muted)-monitor);const auto level=producer.dryAt(hostFrame);
    if(p.knobs[24]>.5f)dryMix.reset({});
    else if(!dryMix.step(level,hostFrame,rate,smooth,dryGain))return false;
    float z[2];
    for(int ear=0;ear<2;++ear){
     z[ear]=monitor*trim*(wetReturn.process(ear,wet[j*2+ear])+dryGain*dry[offset+ear]);
     dry[offset+ear]=x[j*2+ear];if(!std::isfinite(z[ear]))return false;
    }
    outL[i+j]=std::clamp(z[0],-1.f,1.f);outR[i+j]=std::clamp(z[1],-1.f,1.f);
   }
   i+=part;
  }
  return true;
 }

};
}
