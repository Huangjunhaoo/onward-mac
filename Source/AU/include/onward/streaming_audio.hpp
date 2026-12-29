#pragma once
// Owned software audio processor, independent of WAV/Cocoa/device IO.
// Parameter submission and processing share one caller thread. A UI/host must
// provide its own cross-thread delivery; no concurrency/real-time claim here.
#include "onward/local_instance.hpp"
#include "onward/parameter_sequence.hpp"
#include "onward/polyphase_rate.hpp"
#include "onward/BenchTime.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
namespace onward {
struct AudioWireEvent {std::uint64_t block;std::array<std::uint8_t,14> bytes;};
struct AudioSnapshotEvent {std::uint64_t block;ParameterSnapshot value;};
struct AudioControlPlan {bool typed=false;std::span<const AudioWireEvent> wire{};std::span<const AudioSnapshotEvent> snapshots{};};
struct NoAudioObserver {
    template<class View,class Supply,class Run>
    bool call(View&,const char*,std::uint32_t,Supply supply,Run run){supply();return run()==1;}
};
// Keep gradual underflow and nearest rounding for the DSP even when
// the calling audio thread flushes tiny values. Nested scopes restore
// the caller's control word and flags on every exit, including failure.
class AudioRoundingScope {
    std::fenv_t previous_{};
    bool saved_;
public:
    AudioRoundingScope() noexcept:saved_(std::fegetenv(&previous_)==0){}
    AudioRoundingScope(const AudioRoundingScope&)=delete;
    AudioRoundingScope& operator=(const AudioRoundingScope&)=delete;
    bool nearest() noexcept{return saved_ && std::fesetenv(FE_DFL_ENV)==0;}
    ~AudioRoundingScope(){if(saved_)(void)std::fesetenv(&previous_);}
};
template<class View,class Observer=NoAudioObserver,std::size_t MaxHostFrames=512,std::size_t QueueFrames=8192>
class StreamingAudioCore {
    friend class OfflineCheckpoint;
    using Instance=LocalInstanceCore<View>;
    static_assert(MaxHostFrames>0&&MaxHostFrames<=512&&QueueFrames>=4096);
    static AudioControlPlan validate(AudioControlPlan plan){
        if(plan.typed){if(!plan.wire.empty()||plan.snapshots.empty()||plan.snapshots.size()>512)throw std::invalid_argument("Audio parameter plan");std::uint64_t last=0;bool first=true;for(const auto& event:plan.snapshots){event.value.validate();const auto span=first?8u:7u;if(event.block<=last||event.block>std::numeric_limits<std::uint64_t>::max()-(span-1u))throw std::invalid_argument("Audio parameter plan order");last=event.block+span-1u;first=false;}}
        else{if(!plan.snapshots.empty()||plan.wire.size()>4096)throw std::invalid_argument("Audio raw control plan");for(std::size_t i=1;i<plan.wire.size();++i)if(plan.wire[i].block<=plan.wire[i-1].block)throw std::invalid_argument("Audio raw control order");}
        return plan;
    }
    static std::uint32_t validateRate(std::uint32_t rate){if(rate!=44100&&rate!=48000&&rate!=96000)throw std::invalid_argument("Audio host rate");return rate;}
    template<class... Args>static std::unique_ptr<Instance> makeInstance(std::span<const std::uint32_t,202> words,Args&&...args){AudioRoundingScope rounding;if(!rounding.nearest())throw std::runtime_error("Audio initialization RNE unavailable");return std::make_unique<Instance>(LocalAllocationProfile::MainA5AuxZero,words,std::forward<Args>(args)...);}
    AudioControlPlan plan_;const std::uint32_t rate_;std::unique_ptr<Instance> instance_;Observer& observer_;
    static constexpr bool tuned=requires{ Observer::benchTime; };
    // Only the live processor opts in. The instruction reference and its
    // checkpoint stream continue to use their declared nominal clock.
    const bench::Timebase timebase_=tuned?bench::clockFor(rate_):bench::Timebase{researchInternalRateHz,rate_};
    PolyphaseRate<2,63,tuned?4608:1024> incoming_{},outgoing_{};
    std::optional<ParameterPublisher<View>> publisher_;
    std::array<AudioSnapshotEvent,512> targets_{};std::size_t targetRead_=0,targetCount_=0;std::uint64_t submitted_=0,lastScheduled_=0;
    std::array<std::uint32_t,128> ring_{};std::array<float,64> pending_{};
    std::array<float,MaxHostFrames*2> clamped_{};
    // Finite-stream close retains the frozen 512-host-frame flush contract,
    // including instantiations whose ordinary input limit is smaller.
    std::array<float,1152> converted_{};
    std::array<float,4096> convertedOutput_{};
    std::array<float,QueueFrames*2> outputQueue_{};
    std::size_t pendingFrames_=0,nextWire_=0,read_=0,write_=0,queued_=0;
    std::uint64_t hostInput_=0,hostDrained_=0,hostProduced_=0,valid_=0,blocks_=0,steps_=0,inputFlush_=0,outputFlush_=0;
    std::uint64_t targetInternal_=0,targetHost_=0;bool finishing_=false,finished_=false,failed_=false;
    View& s() noexcept{return instance_->state();}
    template<class Supply,class Run>bool invoke(const char* kind,std::uint32_t entry,Supply supply,Run run){++steps_;return observer_.call(s(),kind,entry,supply,run);}
    static bool finiteSnapshot(const ParameterSnapshot& p) noexcept{return p.base[0]==0xc4u&&p.base[7]==0&&p.base[8]==0;}
    void output(std::span<const float> samples,std::size_t frames){
        std::size_t made=0;if(!outgoing_.process(samples,frames,convertedOutput_,2048,made))throw std::runtime_error("Audio output SRC");
        const auto take=finishing_?static_cast<std::size_t>(std::min<std::uint64_t>(made,targetHost_-hostProduced_)):made;
        if(take>QueueFrames-queued_)throw std::runtime_error("Audio output queue");
        for(std::size_t i=0;i<take;++i){outputQueue_[write_*2]=convertedOutput_[i*2];outputQueue_[write_*2+1]=convertedOutput_[i*2+1];write_=(write_+1)%QueueFrames;++queued_;}hostProduced_+=take;
    }
    AudioSnapshotEvent popTarget(){auto event=targets_[targetRead_];targetRead_=(targetRead_+1)%targets_.size();--targetCount_;return event;}
    void block(){
        auto& session=instance_->session();std::optional<ParameterFrame> publication;
        if(!publisher_&&targetCount_){auto event=popTarget();publisher_.emplace(s(),event.value,event.block);}
        if(publisher_){if(publisher_->complete()&&targetCount_){const auto& event=targets_[targetRead_];if(event.block<blocks_)throw std::runtime_error("Missed audio parameter target");if(event.block==blocks_){auto next=popTarget();publisher_->beginUpdate(next.value,next.block);}}publication=publisher_->beforeBlock(blocks_);if(publication){const auto& bytes=publication->bytes;invoke("receive",0x08005214u,[&]{session.stageWire(bytes);},[&]{session.receive();return -1;});}}
        if(nextWire_<plan_.wire.size()&&plan_.wire[nextWire_].block<blocks_)throw std::runtime_error("Missed audio raw target");
        if(nextWire_<plan_.wire.size()&&plan_.wire[nextWire_].block==blocks_){const auto& bytes=plan_.wire[nextWire_++].bytes;invoke("receive",0x08005214u,[&]{session.stageWire(bytes);},[&]{session.receive();return -1;});}
        // Optional explicit block-boundary events, after control transfer
        // and before publishing the ready half. No wall clock is sampled.
        if constexpr(requires{observer_.offlineClockEdges(blocks_);}) {
            const unsigned count=observer_.offlineClockEdges(blocks_);
            if(count>2) throw std::runtime_error("Invalid offline clock edge count");
            for(unsigned i=0;i<count;++i)
                invoke("edge",0x08001a60u,[]{},[&]{session.clockEdge();return -1;});
        }
        const unsigned half=static_cast<unsigned>(blocks_&1u),offset=half*64u;invoke(half?"ready1":"ready0",half?0x080051e0u:0x080051acu,[]{},[&]{session.ready(half);return -1;});
        for(unsigned j=0;j<64;++j){float value=pending_[j];if(!std::isfinite(value))throw std::runtime_error("Audio nonfinite SRC");value=std::clamp(value,-1.0f,0x1.fffffep-1f);const auto pcm=static_cast<std::int32_t>(static_cast<double>(value)*2147483648.0);ring_[offset+j]=std::bit_cast<std::uint32_t>(pcm);if constexpr(requires{observer_.onInputWord(ring_[offset+j]);})observer_.onInputWord(ring_[offset+j]);}
        if(!invoke("poll",0x08006b86u,[&]{session.supplyPcm32(ring_);},[&]{return session.poll()?1:0;})) {
            if(s().failed()){failed_=true;return;}
            throw std::runtime_error("Audio expected active poll");
        }
        if(publication){publisher_->afterMapping(blocks_);if constexpr(requires{observer_.onParameter(s(),*publication,*publisher_,blocks_);})observer_.onParameter(s(),*publication,*publisher_,blocks_);}
        std::array<float,64> rendered{};for(unsigned j=0;j<64;++j){const auto raw=s().untracedGet(0x38000200u+(offset+j)*4u);if constexpr(requires{observer_.onOutputWord(raw);})observer_.onOutputWord(raw);rendered[j]=static_cast<float>(static_cast<double>(std::bit_cast<std::int32_t>(raw))/2147483648.0);}
        // Only the explicit offline file renderer supplies a custom schedule.
        unsigned idleCount=1;
        if constexpr(requires{observer_.offlineIdleCount(blocks_);})
            idleCount=observer_.offlineIdleCount(blocks_);
        if(idleCount>2)throw std::runtime_error("Invalid offline idle count");
        for(unsigned i=0;i<idleCount;++i) {
            if(invoke("poll",0x08006b86u,[]{},[&]{return session.poll()?1:0;}))
                throw std::runtime_error("Audio idle unexpectedly active");
            if(s().failed()){
                if constexpr(requires { s().firstTransferFailure; }) {
                    if(s().firstTransferFailure.width){failed_=true;return;}
                }
                throw std::runtime_error("Audio state fault");
            }
        }
        output(rendered,32);++blocks_;pendingFrames_=0;
    }
    // Only the live producer allows early computation. Wire/snapshot file
    // replays stay on the whole-block path. The DSP reads only its own input
    // sample; the receiver buffer is consumed by the end-of-block mapper.
    void partialInput(){
        if constexpr(requires{ s().partialFrames; s().partialLevel; }) {
            auto& state=s();
            if(state.partialFrames>=pendingFrames_||finishing_)return;
            const unsigned offset=(blocks_&1u)*64u;
            for(unsigned i=2*state.partialFrames;i<2*pendingFrames_;++i) {
                const float v=std::clamp(pending_[i],-1.f,0x1.fffffep-1f);
                const auto value=static_cast<std::int32_t>(static_cast<double>(v)*2147483648.0);
                state.untracedPut(0x38000000u+(offset+i)*4u,std::bit_cast<std::uint32_t>(value));
            }
            BlockCore<View> engine(state);
            if(!engine.processRange(offset,state.partialFrames,static_cast<unsigned>(pendingFrames_),state.partialLevel)) {
                failed_=true;return;
            }
            state.partialFrames=static_cast<unsigned>(pendingFrames_);
        }
    }
    void consume(std::span<const float> input,std::size_t frames){
        std::size_t made=0;if(!incoming_.process(input,frames,converted_,576,made))throw std::runtime_error("Audio input SRC");
        for(std::size_t j=0;j<made&&(!finishing_||valid_<targetInternal_);++j){for(unsigned c=0;c<2;++c){const auto value=converted_[j*2+c];if constexpr(requires{observer_.onSourceWord(std::bit_cast<std::uint32_t>(value));})observer_.onSourceWord(std::bit_cast<std::uint32_t>(value));pending_[pendingFrames_*2+c]=value;}++valid_;if(++pendingFrames_==32){block();if(failed_)return;}}
        partialInput();
    }
public:
    template<class...Args>StreamingAudioCore(std::uint32_t hostRate,std::span<const std::uint32_t,202> words,AudioControlPlan controls,Observer& observer,Args&&...args)
        :plan_(validate(controls)),rate_(validateRate(hostRate)),instance_(makeInstance(words,std::forward<Args>(args)...)),observer_(observer){
        // Silent preparation also advances the DSP and sets future grain positions.
        AudioRoundingScope rounding;
        if(!rounding.nearest())throw std::runtime_error("Audio preparation rounding");
        if constexpr(requires{observer_.onInitialized(s());})observer_.onInitialized(s());
        if(!incoming_.prepare(rate_,researchInternalRateHz,timebase_.host,timebase_.internal)||!outgoing_.prepare(researchInternalRateHz,rate_,timebase_.internal,timebase_.host))throw std::runtime_error("Audio SRC prepare");
        for(unsigned j=0;j<128;++j)ring_[j]=s().untracedGet(0x38000000u+j*4u);
        for(const auto& target:plan_.snapshots)if(!tryQueueSnapshot(target.value,target.block))throw std::invalid_argument("Audio parameter queue");plan_.snapshots={};
    }
    StreamingAudioCore(const StreamingAudioCore&)=delete;StreamingAudioCore& operator=(const StreamingAudioCore&)=delete;
    StreamingAudioCore(StreamingAudioCore&&)=delete;StreamingAudioCore& operator=(StreamingAudioCore&&)=delete;
    // Only the live, empty-plan stream uses this entry. Its observer supplies
    // all controls. All storage and SRC coefficients stay in place.
    void resetLive(const View& prepared) noexcept requires (tuned) {
        static_assert(std::is_trivially_copy_assignable_v<View>);
        s()=prepared;
        incoming_.reset();outgoing_.reset();
        for(unsigned j=0;j<ring_.size();++j)
            ring_[j]=s().untracedGet(0x38000000u+j*4u);
        pending_.fill(0.f);
        // Empty queues by index. Scratch buffers are fully overwritten before use.
        publisher_.reset();
        targetRead_=targetCount_=submitted_=lastScheduled_=0;
        pendingFrames_=nextWire_=read_=write_=queued_=0;
        hostInput_=hostDrained_=hostProduced_=valid_=blocks_=steps_=inputFlush_=outputFlush_=0;
        targetInternal_=targetHost_=0;
        finishing_=finished_=failed_=false;
    }
    // Same processing thread only. Snapshots are copied into fixed storage.
    bool tryQueueSnapshot(const ParameterSnapshot& snapshot,std::uint64_t firstBlock) noexcept {
        if(finished_||failed_||!plan_.wire.empty()||!finiteSnapshot(snapshot)||targetCount_==targets_.size()||submitted_>=std::numeric_limits<unsigned>::max())return false;
        const unsigned count=submitted_==0?8:7;
        if(firstBlock==0||firstBlock<blocks_||(submitted_&&firstBlock<=lastScheduled_)||firstBlock>std::numeric_limits<std::uint64_t>::max()-(count-1u))return false;
        if(submitted_==0&&s().get(0x24042204u,1)!=0)return false;
        targets_[(targetRead_+targetCount_)%targets_.size()]={firstBlock,snapshot};++targetCount_;++submitted_;lastScheduled_=firstBlock+count-1u;return true;
    }
    // Invalid size/nonfinite/capacity requests are rejected before state mutation.
    bool processInput(std::span<const float> input,std::size_t frames){
        if(finished_||failed_||frames>MaxHostFrames||frames>input.size()/2)return false;
        for(std::size_t j=0;j<frames*2;++j)if(!std::isfinite(input[j]))return false;
        if(frames==0)return true;
        if(frames>std::numeric_limits<std::uint64_t>::max()-hostInput_)return false;
        const auto required=incoming_.requiredOutputFrames(frames);if(required>MaxHostFrames+64)return false;
        const auto complete=((pendingFrames_+required)/32)*32;const auto produced=outgoing_.requiredOutputFrames(complete);if(produced>QueueFrames-queued_)return false;
        AudioRoundingScope rounding;if(!rounding.nearest())return false;
        for(std::size_t j=0;j<frames*2;++j)clamped_[j]=std::clamp(input[j],-1.0f,1.0f);
        try{consume(std::span<const float>(clamped_.data(),frames*2),frames);if(failed_)return false;hostInput_+=frames;return true;}catch(...){failed_=true;throw;}
    }
    bool drainOutput(std::span<float> destination,std::size_t capacity,std::size_t& written) noexcept {
        written=0;if(capacity>destination.size()/2)return false;const auto count=std::min(capacity,queued_);
        for(std::size_t j=0;j<count;++j){destination[j*2]=outputQueue_[read_*2];destination[j*2+1]=outputQueue_[read_*2+1];read_=(read_+1)%QueueFrames;}queued_-=count;hostDrained_+=count;written=count;return true;
    }
    // Explicit finite-stream close. Normal input processing never pads/resets.
    bool finish(){
        if(finished_||failed_||hostInput_==0||hostInput_>(std::numeric_limits<std::uint64_t>::max()-rate_+1u)/researchInternalRateHz)return false;
        const auto valid=timebase_.toDSP(hostInput_);if(valid>std::numeric_limits<std::uint64_t>::max()-31u)return false;
        const auto finalBlocks=(valid+31u)/32u;
        if((!plan_.wire.empty()&&plan_.wire.back().block>=finalBlocks)||(submitted_&&lastScheduled_>=finalBlocks)||hostProduced_>hostInput_||hostInput_-hostProduced_>QueueFrames-queued_)return false;
        AudioRoundingScope rounding;if(!rounding.nearest())return false;targetInternal_=valid;targetHost_=hostInput_;finishing_=true;std::array<float,1024> zero{};
        try{
            while(valid_<targetInternal_){if(inputFlush_>=4096)throw std::runtime_error("Audio input flush bound");consume(zero,512);if(failed_)return false;inputFlush_+=512;}
            if(pendingFrames_){for(std::size_t j=pendingFrames_*2;j<pending_.size();++j)pending_[j]=0;block();if(failed_)return false;}
            if(nextWire_!=plan_.wire.size()||targetCount_||(publisher_&&!publisher_->complete()))throw std::runtime_error("Audio controls incomplete");
            while(hostProduced_<targetHost_){if(outputFlush_>=4096)throw std::runtime_error("Audio output flush bound");output(zero,512);outputFlush_+=512;}
            finished_=true;return true;
        }catch(...){failed_=true;throw;}
    }
    View& state() noexcept{return s();}const View& state() const noexcept{return instance_->state();}
    bool failed() const noexcept{return failed_;}bool finished() const noexcept{return finished_;}
    std::uint64_t hostInputFrames() const noexcept{return hostInput_;}std::uint64_t hostOutputFrames() const noexcept{return hostProduced_;}
    std::uint64_t validInternalFrames() const noexcept{return valid_;}std::uint64_t completedBlocks() const noexcept{return blocks_;}
    std::uint64_t executedSteps() const noexcept{return steps_;}std::size_t pendingInternalFrames() const noexcept{return pendingFrames_;}
    std::size_t queuedHostFrames() const noexcept{return queued_;}std::uint64_t hostFramesDrained() const noexcept{return hostDrained_;}
    std::uint64_t inputFlushHostFrames() const noexcept{return inputFlush_;}std::uint64_t outputFlushInternalFrames() const noexcept{return outputFlush_;}
    const ParameterPublisher<View>* parameterPublisher() const noexcept{return publisher_?&*publisher_:nullptr;}
};
} // namespace onward
