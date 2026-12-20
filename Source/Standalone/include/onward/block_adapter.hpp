#pragma once
// Software framing at one declared internal frame per supplied frame. No SRC,
// host clock/rate inference, hardware callbacks, control mapping or audio IO.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
namespace onward {
using PCMFrame=std::array<std::uint32_t,2>;
template<class Driver> class BlockAdapter {
public:
    static constexpr std::size_t blockFrames=32,latencyFrames=32;
    explicit BlockAdapter(Driver& driver) noexcept:driver_(driver) {}
    BlockAdapter(const BlockAdapter&)=delete;BlockAdapter& operator=(const BlockAdapter&)=delete;
    // Reset buffering only. Caller separately owns DSP state/reset/event policy.
    void resetBuffering() noexcept {input_.fill({});output_.fill({});inputCount_=outputCount_=readIndex_=0;blocks_=0;finished_=false;}
    std::size_t pendingInputFrames() const noexcept {return inputCount_;}
    std::size_t queuedOutputFrames() const noexcept {return outputCount_;}
    std::uint64_t completedBlocks() const noexcept {return blocks_;}
    bool finished() const noexcept {return finished_;}
    bool process(std::span<const PCMFrame> input,std::span<PCMFrame> output) {
        if(finished_ || input.size()!=output.size() || !compatible(input,output)) return false;
        for(std::size_t i=0;i<input.size();++i) {
            const auto incoming=input[i]; // Exact in-place processing is supported.
            output[i]=pop();
            input_[inputCount_++]=incoming;
            if(inputCount_==blockFrames) {
                // After exactly32 pops the preceding block must be exhausted.
                driver_.processBlock(input_,output_,blocks_++);
                inputCount_=0;readIndex_=0;outputCount_=blockFrames;
            }
        }
        return true;
    }
    // Terminal drain only on a complete block boundary, without DSP advance or
    // implicit padding. Invalid length/partial input leaves every field intact.
    bool finish(std::span<PCMFrame> output,std::size_t& written) noexcept {
        written=0;if(finished_ || inputCount_!=0 || output.size()<outputCount_) return false;
        const auto count=outputCount_;for(std::size_t i=0;i<count;++i) output[i]=pop();
        written=count;finished_=true;return true;
    }
private:
    static bool compatible(std::span<const PCMFrame> input,std::span<PCMFrame> output) noexcept {
        if(input.empty() || input.data()==output.data()) return true;
        const auto a=reinterpret_cast<std::uintptr_t>(input.data()),b=reinterpret_cast<std::uintptr_t>(output.data());
        const auto distance=a>b?a-b:b-a;
        return distance>=input.size_bytes(); // Equal lengths, reject partial overlap.
    }
    PCMFrame pop() noexcept {
        if(outputCount_==0) return {};
        const auto result=output_[readIndex_++];--outputCount_;return result;
    }
    Driver& driver_;
    std::array<PCMFrame,blockFrames> input_{},output_{};
    std::size_t inputCount_=0,outputCount_=0,readIndex_=0;
    std::uint64_t blocks_=0;
    bool finished_=false;
};
} // namespace onward
