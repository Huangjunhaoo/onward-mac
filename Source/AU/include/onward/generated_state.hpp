#pragma once
// Explicit software backing for the fifteen recorded ranges. No device access.
// The complete source-generated payload is supplied before processing.
#include <array>
#include <bit>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
namespace onward {
class GeneratedState {
public:
    inline static constexpr std::array<std::array<std::uint32_t,2>,15> ranges{{
        {0x24000000u,274432u},{0x38000000u,4096u},{0x40011000u,64u},
        {0x40015800u,80u},{0x40020000u,4096u},{0x58000c00u,256u},
        {0x58020000u,12288u},{0x58024400u,1280u},{0x58025400u,1536u},
        {0x5c001000u,32u},{0xe000e100u,1024u},{0xe000ed00u,256u},
        {0x30000000u,262400u},{0x20000000u,4096u},{0x24043000u,241664u}
    }};
    inline static constexpr std::size_t storageBytes=807600;
    // Consumer-thread diagnosis is kept outside the serialized DSP state.
    struct FreezeFault {
        std::uint32_t address{}, position{}, offset{};
        unsigned slot{}, ear{}, bank{}, family{}, frame{};
        bool present{};
    };
    const FreezeFault& freezeFault() const noexcept {return freezeFault_;}
    void noteFreezeFault(unsigned slot,unsigned ear,unsigned bank,unsigned family,
                         std::uint32_t address,std::uint32_t position,std::uint32_t offset) noexcept {
        if(!freezeFault_.present) freezeFault_={address,position,offset,slot,ear,bank,family,0,true};
    }
    void noteFailedFrame(unsigned frame) noexcept {
        if(freezeFault_.present) freezeFault_.frame=frame;
    }
    GeneratedState()=default;
    GeneratedState(const GeneratedState&)=delete;
protected:
    // A live instance may restore its own pristine, already prepared image.
    // The backing arrays never move, so session references stay valid.
    GeneratedState& operator=(const GeneratedState&) noexcept = default;
public:
    std::span<std::uint8_t,storageBytes> payload() noexcept {return data_;}
    std::span<const std::uint8_t,storageBytes> payload() const noexcept {return data_;}
    static bool contains(std::uint32_t a,std::size_t n=1) noexcept {
        for(auto r:ranges)if(n>0&&n<=r[1]&&a-r[0]<=r[1]-n)return true;
        return false;
    }
    bool failed() const noexcept {return fault_;}
    [[gnu::always_inline]] bool tryRead(std::uint32_t a,std::uint32_t& value,unsigned n=4) const noexcept {
        value=0;const auto* p=locate(a,n);
        if(n==0||n>4||!p){fault_=true;return false;}
        if constexpr(std::endian::native==std::endian::little) {
            if(n==4){std::memcpy(&value,p,4);return true;}
            if(n==2){std::uint16_t tmp;std::memcpy(&tmp,p,2);value=tmp;return true;}
        }
        for(unsigned i=0;i<n;++i)value|=std::uint32_t(p[i])<<(8u*i);
        return true;
    }
    [[gnu::always_inline]] bool tryWrite(std::uint32_t a,std::uint32_t value,unsigned n=4) noexcept {
        auto* p=locate(a,n);if(n==0||n>4||!p){fault_=true;return false;}
        if constexpr(std::endian::native==std::endian::little) {
            if(n==4){std::memcpy(p,&value,4);return true;}
            if(n==2){const auto tmp=static_cast<std::uint16_t>(value);std::memcpy(p,&tmp,2);return true;}
        }
        for(unsigned i=0;i<n;++i)p[i]=static_cast<std::uint8_t>(value>>(8u*i));
        return true;
    }
    [[gnu::always_inline]] std::uint32_t get(std::uint32_t a,unsigned n=4) const {
        std::uint32_t value=0;if(!tryRead(a,value,n))throw std::runtime_error("Outside generated-state read contract");return value;
    }
    [[gnu::always_inline]] void put(std::uint32_t a,std::uint32_t value,unsigned n=4) {
        if(!tryWrite(a,value,n))throw std::runtime_error("Outside generated-state write contract");
    }
    std::uint32_t untracedGet(std::uint32_t a,unsigned n=4) const {return get(a,n);}
    void untracedPut(std::uint32_t a,std::uint32_t value,unsigned n=4) {put(a,value,n);}
private:
    FreezeFault freezeFault_{};
    [[gnu::always_inline]] std::uint8_t* locate(std::uint32_t a,std::size_t n) noexcept {
        // Form a checked integer offset first. Adding a full MCU address
        // to the host pointer before subtracting the range base is invalid.
        if(n==0 || n>4)return nullptr;
        const auto local=a-ranges[0][0];
        if(local<=ranges[0][1]-n)return data_.data()+local;
        constexpr auto poolOffset=[]{
            std::size_t bytes=0;
            for(unsigned i=0;i<12;++i)bytes+=ranges[i][1];
            return bytes;
        }();
        const auto pool=a-ranges[12][0];
        if(pool<=ranges[12][1]-n)return data_.data()+(poolOffset+pool);
        if(a-ranges[1][0]<=ranges[1][1]-n)return data_.data()+(ranges[0][1]+(a-ranges[1][0]));
        return locateOther(a,n);
    }
    [[gnu::noinline]] std::uint8_t* locateOther(std::uint32_t a,std::size_t n) noexcept {
        std::size_t offset=ranges[0][1];
        for(unsigned i=1;i<ranges.size();++i) {
            const auto delta=a-ranges[i][0];
            if(delta<=ranges[i][1]-n)return data_.data()+(offset+delta);
            offset+=ranges[i][1];
        }
        return nullptr;
    }
    [[gnu::always_inline]] const std::uint8_t* locate(std::uint32_t a,std::size_t n) const noexcept {return const_cast<GeneratedState*>(this)->locate(a,n);}
    std::array<std::uint8_t,storageBytes> data_{};
    mutable bool fault_=false;
};
} // namespace onward
