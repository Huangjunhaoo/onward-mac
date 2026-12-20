#pragma once
#include <cstdint>
namespace onward {
// The performance view records a failed sample transfer without throwing.
// Other views keep their own observed get/put operations in original order.
template<class View>
[[nodiscard]] inline bool readPool(View& s,std::uint32_t address,std::uint32_t& value,unsigned width=4) {
    if constexpr(requires{ s.tryPoolRead(address,value,width); })
        return s.tryPoolRead(address,value,width);
    else { value=s.get(address,width);return true; }
}
template<class View>
[[nodiscard]] inline bool writePool(View& s,std::uint32_t address,std::uint32_t value,unsigned width=4) {
    if constexpr(requires{ s.tryPoolWrite(address,value,width); })
        return s.tryPoolWrite(address,value,width);
    else { s.put(address,value,width);return true; }
}
} // namespace onward
