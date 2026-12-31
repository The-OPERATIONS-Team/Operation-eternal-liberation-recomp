#include "abi.h"
#include "np2_structs.pb.h"
#include <type_traits>

// Test-only DLL. Nothing here is linked into the shipped module.
extern "C" __declspec(dllexport) int32_t __cdecl round_trip(
    const uint8_t* wire, uint32_t length, uint8_t* out, uint32_t capacity)
{
    if (!wire || length > 32768) return -1;
    try {
        np2_structs::SetUserInfo src, dst;
        if (!src.ParseFromArray(wire, static_cast<int>(length)) ||
            src.userbinattr_size() > 64 || src.serverid().value() > UINT16_MAX)
            return -1;
        if (src.has_serverid()) dst.mutable_serverid()->set_value(src.serverid().value());
        for (const auto& attr : src.userbinattr()) {
            if (attr.id().value() > UINT16_MAX || attr.data().size() > 1024) return -1;
            auto* copy = dst.add_userbinattr();
            if (attr.has_id()) copy->mutable_id()->set_value(attr.id().value());
            copy->set_data(attr.data());
        }
        const auto n = dst.ByteSizeLong();
        if (n > 32768) return -1;
        const auto size = static_cast<int32_t>(n);
        if (n && n <= capacity && (!out || !dst.SerializeToArray(out, size))) return -1;
        return size;
    } catch (...) {
        return -1;
    }
}
static_assert(std::is_same_v<decltype(&round_trip), RoundTrip>);
