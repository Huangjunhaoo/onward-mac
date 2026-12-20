#pragma once
// Fixed, per-instance local backing for the reconstructed state identifiers.
// No physical pointer conversion, heap allocation, lock, I/O or global state.
// Descriptor duplication aliases the same logical bytes automatically.
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
namespace onward {
class FixedState {
public:
    inline static constexpr std::array<std::array<std::uint32_t,2>,6> ranges{{
        {0x24000000u,0x43000u},{0x30000000u,0x40100u},{0x2407e000u,0x2000u},
        {0x58020800u,0x20u},{0x38000000u,0x1000u},{0x20000000u,0x1000u}
    }};
    inline static constexpr std::size_t storageBytes=0x43000u+0x40100u+0x2000u+0x20u+0x1000u+0x1000u;
    FixedState() noexcept=default;
    FixedState(const FixedState&)=delete;FixedState& operator=(const FixedState&)=delete;
    FixedState(FixedState&&)=delete;FixedState& operator=(FixedState&&)=delete;
    // Reset/asset preparation belongs outside the audio callback.
    void reset() noexcept {ram_.fill(0);gPool_.fill(0);stack_.fill(0);gpio_.fill(0);dma_.fill(0);history_.fill(0);fault_=false;dummy_=0;}
    static bool contains(std::uint32_t address,std::size_t n=1) noexcept {
        if(n==0) return false;
        for(const auto& range:ranges) {const auto offset=address-range[0];if(n<=range[1] && offset<=range[1]-n) return true;}
        return false;
    }
    bool failed() const noexcept {return fault_;}
    bool tryRead(std::uint32_t address,std::uint32_t& value,unsigned n=4) const noexcept {
        value=0;if(n==0 || n>4 || !contains(address,n)) {fault_=true;return false;}
        for(unsigned i=0;i<n;++i) value|=static_cast<std::uint32_t>(*locate(address+i))<<(8u*i);
        return true;
    }
    bool tryWrite(std::uint32_t address,std::uint32_t value,unsigned n=4) noexcept {
        if(n==0 || n>4 || !contains(address,n)) {fault_=true;return false;}
        for(unsigned i=0;i<n;++i) *locate(address+i)=static_cast<std::uint8_t>(value>>(8u*i));
        return true;
    }
    std::uint32_t get(std::uint32_t address,unsigned n=4) const noexcept {
        std::uint32_t value=0;const bool ok=tryRead(address,value,n);assert(ok);(void)ok;return value;
    }
    void put(std::uint32_t address,std::uint32_t value,unsigned n=4) noexcept {
        const bool ok=tryWrite(address,value,n);assert(ok);(void)ok;
    }
    // Used by the offline bridge/initial asset loader. Invalid access never
    // escapes local storage even with assertions disabled; callers can mute on
    // failed(). It is not a device/MMIO accessor.
    std::uint8_t& byte(std::uint32_t address) noexcept {
        auto* value=locate(address);if(value) return *value;fault_=true;assert(false && "Out of fixed local state range");return dummy_;
    }
    const std::uint8_t& byte(std::uint32_t address) const noexcept {
        const auto* value=locate(address);if(value) return *value;fault_=true;assert(false && "Out of fixed local state range");return dummy_;
    }
private:
    std::uint8_t* locate(std::uint32_t a) noexcept {
        auto o=a-0x24000000u;if(o<ram_.size()) return ram_.data()+o;
        o=a-0x30000000u;if(o<gPool_.size()) return gPool_.data()+o;
        o=a-0x2407e000u;if(o<stack_.size()) return stack_.data()+o;
        o=a-0x58020800u;if(o<gpio_.size()) return gpio_.data()+o;
        o=a-0x38000000u;if(o<dma_.size()) return dma_.data()+o;
        o=a-0x20000000u;if(o<history_.size()) return history_.data()+o;
        return nullptr;
    }
    const std::uint8_t* locate(std::uint32_t a) const noexcept {return const_cast<FixedState*>(this)->locate(a);}
    std::array<std::uint8_t,0x43000> ram_{};
    std::array<std::uint8_t,0x40100> gPool_{};
    std::array<std::uint8_t,0x2000> stack_{};
    std::array<std::uint8_t,0x20> gpio_{};
    std::array<std::uint8_t,0x1000> dma_{};
    std::array<std::uint8_t,0x1000> history_{};
    mutable bool fault_=false;
    std::uint8_t dummy_=0;
};
} // namespace onward
