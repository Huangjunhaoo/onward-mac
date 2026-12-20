#pragma once
// Internal audio-MCU packet snapshot, not panel defaults or public MIDI values.
// Caller invokes afterMapping only after an actual Mapper boundary; no DSP
// state is written here. One original receive is paired with each such boundary.
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
namespace onward {
struct ParameterSnapshot {
    std::array<std::uint8_t,14> base{};
    std::array<std::uint8_t,7> hidden{};
    void validate() const {
        if(base[0]!=0xc4u || base[7]!=0 || base[8]!=0)
            throw std::invalid_argument("Parameter snapshot needs C4 and zero P7/P8 placeholders");
    }
    std::array<std::uint8_t,14> slotFrame(unsigned slot) const {
        if(slot>=hidden.size())throw std::invalid_argument("Invalid parameter slot");
        auto packet=base;packet[7]=static_cast<std::uint8_t>(slot);packet[8]=hidden[slot];return packet;
    }
};
struct ParameterFrame {std::array<std::uint8_t,14> bytes;bool acquisition;unsigned slot;};
template<class View> class ParameterPublisher {
    friend class OfflineCheckpoint;
    View& state_;ParameterSnapshot snapshot_;std::uint64_t nextBlock_=0,lastCompletion_=0;
    unsigned phase_=0,mask_=0,revisions_=1,completed_=0;std::uint64_t packets_=0,acknowledged_=0;bool awaiting_=false;
    static void blockRange(std::uint64_t block,unsigned count) {
        if(block==0 || block>std::numeric_limits<std::uint64_t>::max()-(count-1u))throw std::invalid_argument("Parameter publication block range");
    }
public:
    ParameterPublisher(View& state,const ParameterSnapshot& snapshot,std::uint64_t firstBlock)
        :state_(state),snapshot_(snapshot),nextBlock_(firstBlock){snapshot_.validate();blockRange(firstBlock,8);if(state_.get(0x24042204u,1)!=0)throw std::invalid_argument("Parameter publisher needs fresh unlocked receiver");}
    ParameterPublisher(const ParameterPublisher&)=delete;
    ParameterPublisher& operator=(const ParameterPublisher&)=delete;
    void beginUpdate(const ParameterSnapshot& snapshot,std::uint64_t block){
        snapshot.validate();blockRange(block,7);
        if(!complete()||awaiting_||block<=lastCompletion_)throw std::logic_error("Overlapping parameter publication");
        snapshot_=snapshot;nextBlock_=block;phase_=1;mask_=0;++revisions_;
    }
    std::optional<ParameterFrame> beforeBlock(std::uint64_t block){
        if(awaiting_)throw std::logic_error("Parameter publication awaits Mapper boundary");
        if(complete()||block<nextBlock_)return std::nullopt;
        if(block!=nextBlock_)throw std::logic_error("Missed parameter publication boundary");
        awaiting_=true;++packets_;const unsigned slot=phase_==0?0:phase_-1u;
        return ParameterFrame{snapshot_.slotFrame(slot),phase_==0,slot};
    }
    void afterMapping(std::uint64_t block){
        if(!awaiting_||block!=nextBlock_)throw std::logic_error("Unexpected parameter Mapper acknowledgment");
        if(state_.get(0x24042204u,1)!=1 || state_.get(0x24042208u)!=0)throw std::logic_error("Parameter receiver not locked at zero");
        if(phase_!=0){
            const auto packet=snapshot_.slotFrame(phase_-1u);
            for(unsigned j=0;j<14;++j)if(state_.get(0x24000718u+j,1)!=packet[j])throw std::logic_error("Parameter raw packet not published");
            // Expose the new slot only after validating the full proposed mask.
            const unsigned confirmed=mask_|(1u<<(phase_-1u));
            for(unsigned j=0;j<7;++j)if((confirmed&(1u<<j))&&state_.get(0x24000744u+j*4u)!=snapshot_.hidden[j])throw std::logic_error("Parameter slot not consumed by Mapper");
            mask_=confirmed;
        }
        awaiting_=false;++acknowledged_;++phase_;
        if(complete()){if(mask_!=0x7fu)throw std::logic_error("Incomplete parameter slots");lastCompletion_=block;++completed_;}
        else ++nextBlock_;
    }
    bool complete() const noexcept{return phase_==8;}
    bool awaitingMapping() const noexcept{return awaiting_;}
    unsigned publishedMask() const noexcept{return mask_;}
    unsigned revision() const noexcept{return revisions_-1u;}
    unsigned requestedSnapshots() const noexcept{return revisions_;}
    unsigned completedSnapshots() const noexcept{return completed_;}
    std::uint64_t packets() const noexcept{return packets_;}
    std::uint64_t mapperAcknowledgments() const noexcept{return acknowledged_;}
    std::uint64_t lastCompletionBlock() const noexcept{return lastCompletion_;}
};
} // namespace onward
