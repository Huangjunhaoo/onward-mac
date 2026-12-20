#pragma once
// Stopped-session archive for the offline research application only.
// A single IO traversal specifies the file layout. Reference members, code,
// caches of derived coefficients and unconsumed caller input never go on disk.
#include "onward/fixed_callback.hpp"
#include "onward/generated_state.hpp"
#include <bit>
#include <cstring>
#include <vector>
namespace onward {
class OfflineCheckpoint {
public:
    using Runtime=FixedCallbackCore<GeneratedState>;
    using U=std::uint64_t;
    using Bytes=std::vector<std::uint8_t>;
    static constexpr U maxHost=4800000;
    static constexpr U magic=0x383431545543574full; // OWCUT148
    static constexpr U newPlan=0x3834314e414c504full; // OPLAN148
    struct Program {
        std::uint32_t rate{};
        std::vector<AudioSnapshotEvent> snapshots;
        std::vector<AudioWireEvent> wire;
    };
    static void check(bool ok,const char* msg) { if(!ok)throw std::invalid_argument(msg); }
    class Stream {
        std::span<const std::uint8_t> source_;
        Bytes* dest_=nullptr;
    public:
        explicit Stream(Bytes& dest):dest_(&dest){}
        explicit Stream(std::span<const std::uint8_t> src):source_(src){}
        bool loading() const {return !dest_;}
        void bytes(std::span<std::uint8_t> data){
            if(dest_){dest_->insert(dest_->end(),data.begin(),data.end());return;}
            check(data.size()<=source_.size(),"Truncated checkpoint");
            std::memcpy(data.data(),source_.data(),data.size());source_=source_.subspan(data.size());
        }
        U number(U v){
            std::array<std::uint8_t,8> raw{};
            for(int i=0;i<8;++i)raw[i]=std::uint8_t(v>>(8*i));
            bytes(raw);v=0;
            for(int i=0;i<8;++i)v|=U(raw[i])<<(8*i);
            return v;
        }
        void expect(U v,const char* name){check(number(v)==v,name);}
        void word(std::uint32_t& v){
            std::array<std::uint8_t,4> raw=std::bit_cast<std::array<std::uint8_t,4>>(v);
            bytes(raw);v=std::bit_cast<std::uint32_t>(raw);
        }
        void real(float& v){
            auto w=std::bit_cast<std::uint32_t>(v);word(w);v=std::bit_cast<float>(w);
            check(std::isfinite(v),"Nonfinite history");
        }
        void end()const{check(source_.empty(),"Trailing bytes");}
    };
    static void program(Stream& io,Program& p,bool fresh){
        static_assert(std::endian::native==std::endian::little && sizeof(float)==4);
        io.expect(fresh?newPlan:magic,"Checkpoint identity");io.expect(1,"Format version");
        const U rate=io.number(p.rate),ns=io.number(p.snapshots.size()),nw=io.number(p.wire.size());
        check(rate==44100||rate==48000||rate==96000,"Rate");
        check(ns<=64&&nw<=4096&&!(ns&&nw),"Control ownership");
        p.rate=std::uint32_t(rate);
        if(io.loading()){p.snapshots.resize(ns);p.wire.resize(nw);}
        U last=0;
        for(auto& e:p.snapshots){
            e.block=io.number(e.block);io.bytes(e.value.base);io.bytes(e.value.hidden);e.value.validate();
            const U span=last?7:8;
            check(e.block>last&&e.block<=maxHost,"Publication order");last=e.block+span-1;
        }
        bool first=true;
        for(auto& e:p.wire){
            e.block=io.number(e.block);io.bytes(e.bytes);
            check((first||e.block>last)&&e.block<=maxHost,"Wire order");last=e.block;first=false;
        }
    }
private:
    static U count(U n,U in,U out){return n<=31?0:((n-31)*out+in-1)/in;}
    static void rate(Stream& io,PolyphaseRate<2>& src,U in,U out){
        const U pos=out*src.stepNumerator_;
        io.expect(src.inputRate_,"SRC input rate");io.expect(src.outputRate_,"SRC output rate");
        io.expect(in,"SRC input count");io.expect(out,"SRC output count");io.expect(pos,"SRC phase");
        if(io.loading()){
            src.inputFrames_=in;src.outputFrames_=out;src.nextPositionNumerator_=pos;
        }else check(src.inputFrames_==in&&src.outputFrames_==out&&src.nextPositionNumerator_==pos,"SRC clock");
        for(auto& pair:src.history_)for(auto& v:pair)io.real(v);
    }
    static U controls(Stream& io,StreamingAudioCore<GeneratedState>& c,const Program& p,U blocks){
        U consumed=0,rev=0,done=0,last=0,next=0,phase=0,mask=0;
        for(const auto& e:p.wire)consumed+=e.block<blocks;
        if(io.loading())c.nextWire_=consumed;
        check(c.nextWire_==consumed,"Wire cursor");
        io.expect(consumed,"Read packet count");
        // As in block(), an initial publisher exists after the first block
        // even before acquisition. Later revisions begin only when due.
        for(auto& e:p.snapshots){
            if(!blocks||(rev&&blocks<=e.block))break;
            const U start=rev?1:0;
            ++rev;
            const U sent=blocks<=e.block?0:std::min<U>(blocks-e.block,8-start);
            phase=start+sent;consumed+=sent;
            mask=phase?((U(1)<<(phase-1))-1):0;
            next=e.block+sent-(phase==8);
            if(phase==8){last=next;++done;}
            if(io.loading()){
                auto target=c.popTarget();
                if(rev==1)c.publisher_.emplace(c.s(),target.value,target.block);
                auto& a=*c.publisher_;
                a.snapshot_=target.value;a.phase_=phase;a.nextBlock_=next;a.mask_=mask;
                a.lastCompletion_=last;a.completed_=done;a.revisions_=rev;
                a.packets_=a.acknowledged_=consumed;
            }
        }
        check(c.submitted_==p.snapshots.size()&&c.targetCount_+rev==p.snapshots.size(),"Pending targets");
        check(bool(c.publisher_)==(rev!=0),"Active publisher");
        if(rev){
            auto& a=*c.publisher_;const auto& t=p.snapshots[rev-1].value;
            check(!a.awaiting_&&a.phase_==phase&&a.nextBlock_==next&&a.mask_==mask&&
                  a.lastCompletion_==last&&a.completed_==done&&a.revisions_==rev&&
                  a.packets_==consumed&&a.acknowledged_==consumed&&
                  a.snapshot_.base==t.base&&a.snapshot_.hidden==t.hidden,"Publisher mismatch");
        }
        io.expect(rev,"Active revision");io.expect(done,"Completion count");io.expect(last,"Last completion");
        io.expect(next,"Next slot");io.expect(phase,"Phase");io.expect(mask,"Confirmed mask");
        io.expect(consumed,"Consumed controls");
        return consumed;
    }
    static void validatePacket(GeneratedState& s,const Program& p,U blocks){
        if(p.snapshots.empty())return;
        std::array<unsigned,7> hidden{};std::array<std::uint8_t,14> packet{};
        bool first=true,locked=false,any=false;
        for(const auto& e:p.snapshots){
            if(e.block>=blocks)break;
            locked=true;
            for(unsigned j=0;j<7&&e.block+unsigned(first)+j<blocks;++j){
                packet=e.value.slotFrame(j);hidden[j]=e.value.hidden[j];any=true;
            }
            first=false;
        }
        check(s.untracedGet(0x24042204u,1)==unsigned(locked),"Lock state");
        if(locked)check(s.untracedGet(0x24042208u)==0,"Acquisition position");
        if(any)for(unsigned i=0;i<14;++i)check(s.untracedGet(0x24000718u+i,1)==packet[i],"Visible packet");
        for(unsigned i=0;i<7;++i)check(s.untracedGet(0x24000744u+i*4u)==hidden[i],"Visible slot");
    }
public:
    // Call after program(), on a fresh instance with an identical closed
    // schedule for loading. The owner only publishes after all checks pass.
    static void state(Stream& io,Runtime& rt,const Program& p){
        auto& c=*rt.core_;auto& s=c.s();
        check(!rt.failed_&&!rt.finished_&&!rt.controlsPendingForConsumer()&&
              !c.failed_&&!c.finished_&&!c.finishing_&&!s.failed()&&!s.freezeFault().present,"Stopped session required");
        check(p.rate==c.rate_&&rt.transferred_==p.snapshots.size()&&
              (!rt.queuedControls_||rt.delivery_.producerClosedForConsumer()),"Close producer first");
        const U host=io.number(c.hostInput_);check(host&&host<=maxHost,"Host boundary");
        const U valid=count(host,c.rate_,31250),blocks=valid/32,pending=valid%32;
        const U made=count(blocks*32,31250,c.rate_),zeros=std::min<U>(host,rt.latency_),drained=host-zeros;
        check(made>=drained&&made-drained<=c.outputQueue_.size()/2,"Output occupancy");
        const U queued=made-drained;
        const U events=controls(io,c,p,blocks),steps=3*blocks+events;
        io.expect(blocks,"Internal blocks");io.expect(steps,"Steps");io.expect(pending,"Partial input");
        io.expect(queued,"Pending output");io.expect(zeros,"Delay");
        if(io.loading()){
            rt.emitted_=host;rt.startupZeros_=zeros;rt.publishedBlocks_.store(blocks);
            c.hostInput_=host;c.hostDrained_=drained;c.hostProduced_=made;c.valid_=valid;
            c.blocks_=blocks;c.steps_=steps;c.pendingFrames_=pending;c.queued_=queued;
            c.read_=drained%(c.outputQueue_.size()/2);c.write_=made%(c.outputQueue_.size()/2);
        }else{
            check(rt.emitted_==host&&rt.startupZeros_==zeros&&rt.publishedBlocksForProducer()==blocks&&
                  c.hostDrained_==drained&&c.hostProduced_==made&&c.valid_==valid&&c.blocks_==blocks&&
                  c.steps_==steps&&c.pendingFrames_==pending&&c.queued_==queued&&
                  c.read_==drained%(c.outputQueue_.size()/2)&&c.write_==made%(c.outputQueue_.size()/2),"Callback clock");
        }
        rate(io,c.incoming_,host,valid);rate(io,c.outgoing_,blocks*32,made);
        for(auto& w:c.ring_)io.word(w);
        for(U j=0;j<2*pending;++j)io.real(c.pending_[j]);
        for(U j=0;j<2*queued;++j)io.real(c.outputQueue_[(c.read_*2+j)%c.outputQueue_.size()]);
        io.bytes(s.payload());io.end();
        validatePacket(s,p,blocks);
        check(!s.failed(),"State access");
    }
};
} // namespace onward

