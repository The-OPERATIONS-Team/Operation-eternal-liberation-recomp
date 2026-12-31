#include "rpcn_proto.h"
#include "np2_structs.pb.h"
#include <cstring>
#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/wire_format_lite.h>

// A uint32 accessor has already discarded high varint bits. Check the last
// port wrapper at wire width too, before accepting it as a PS3 uint16.
// An empty final wrapper must not inherit an earlier port via message merge.
static bool valid_wire_port(const uint8_t* data, int size, uint32_t expected)
{
    using google::protobuf::internal::WireFormatLite;
    google::protobuf::io::CodedInputStream in(data, size);
    uint64_t port = 0;
    while (in.CurrentPosition() < size) {
        const auto tag = in.ReadTag();
        if (!tag) return false;
        if (tag != (np2_structs::SignalingAddr::kPortFieldNumber << 3 | 2)) {
            if (!WireFormatLite::SkipField(&in, tag)) return false;
            continue;
        }
        int length;
        if (!in.ReadVarintSizeAsInt(&length) || length > size - in.CurrentPosition())
            return false;
        const auto limit = in.PushLimit(length);
        port = 0;
        while (in.BytesUntilLimit() > 0) {
            const auto field = in.ReadTag();
            if (!field) return false;
            if (field == (np2_structs::uint16::kValueFieldNumber << 3)) {
                const int start = in.CurrentPosition();
                if (!in.ReadVarint64(&port) || port > UINT16_MAX ||
                    in.CurrentPosition() - start > 3) return false;
            } else if (!WireFormatLite::SkipField(&in, field)) return false;
        }
        in.PopLimit(limit);
    }
    return port == expected;
}

// Keep the original nested bytes for the range check. Re-serializing the
// parsed address would silently normalize an overflowing uint32 port.
static bool helper_address(const uint8_t*& data, int& size)
{
    using google::protobuf::internal::WireFormatLite;
    google::protobuf::io::CodedInputStream in(data, size);
    const uint8_t* addr = nullptr;
    int length = 0;
    while (in.CurrentPosition() < size) {
        const auto tag = in.ReadTag();
        if (!tag) return false;
        if (tag == (np2_structs::MatchingSignalingInfo::kAddrFieldNumber << 3 | 2)) {
            // Reject ambiguous split addresses rather than merging peers.
            if (addr || !in.ReadVarintSizeAsInt(&length) || length > size - in.CurrentPosition())
                return false;
            addr = data + in.CurrentPosition();
            if (!in.Skip(length)) return false;
        } else if (!WireFormatLite::SkipField(&in, tag)) return false;
    }
    if (!addr || !length) return false;
    data = addr;
    size = length;
    return true;
}

static int32_t copy_endpoint(const np2_structs::SignalingAddr& msg, const uint8_t* data,
                             int size, RpcnProtoEndpoint* out)
{
    if (msg.ip().size() != 4) return 0;
    const auto port = msg.port().value();
    const auto first = static_cast<uint8_t>(msg.ip()[0]);
    if (!first || first >= 224 || !port || port > UINT16_MAX ||
        !valid_wire_port(data, size, port)) return 0;
    std::memcpy(out->ip, msg.ip().data(), 4);
    out->port = static_cast<uint16_t>(port);
    return 1;
}

static int32_t __cdecl decode_endpoint(const uint8_t* data, uint32_t size,
                                       RpcnProtoEndpoint* out) noexcept
{
    if (!data || !out || !size || size > RPCN_NOTIFICATION_MAX) return 0;
    try {
        np2_structs::SignalingAddr msg;
        const int n = static_cast<int>(size);
        if (!msg.ParseFromArray(data, n)) return 0;
        return copy_endpoint(msg, data, n, out);
    } catch (...) {
        return 0;
    }
}

static int32_t __cdecl decode_helper(const uint8_t* data, uint32_t size,
                                    RpcnProtoEndpoint* out) noexcept
{
    if (!data || !out || !size || size > RPCN_NOTIFICATION_MAX - 4) return 0;
    try {
        np2_structs::MatchingSignalingInfo msg;
        int n = static_cast<int>(size);
        if (!msg.ParseFromArray(data, n) || !msg.has_addr() || !helper_address(data, n))
            return 0;
        return copy_endpoint(msg.addr(), data, n, out);
    } catch (...) {
        return 0;
    }
}

int32_t __cdecl encode_search(const RpcnProtoSearch*, uint8_t*, uint32_t) noexcept;
int32_t __cdecl decode_search(const uint8_t*, uint32_t, RpcnProtoRoomSink, void*) noexcept;

int32_t __cdecl encode_enter(uint32_t, const RpcnProtoEnter*, uint8_t*, uint32_t) noexcept;
int32_t __cdecl decode_enter(uint32_t, const uint8_t*, uint32_t, RpcnProtoEnterSink, void*) noexcept;

int32_t __cdecl encode_room(uint32_t, const RpcnProtoRoomRequest*, uint8_t*, uint32_t) noexcept;
int32_t __cdecl decode_external(const uint8_t*, uint32_t, RpcnProtoRoomSink, void*) noexcept;
int32_t __cdecl decode_internal(const uint8_t*, uint32_t, RpcnProtoEnterSink, void*) noexcept;

int32_t __cdecl decode_members(uint32_t, const uint8_t*, uint32_t, RpcnProtoMemberSink, void*) noexcept;
int32_t __cdecl decode_notice(uint32_t, uint64_t, const uint8_t*, uint32_t, RpcnProtoNoticeSink, void*) noexcept;

int32_t __cdecl encode_tus(uint32_t, const RpcnProtoTusRequest*, uint8_t*, uint32_t) noexcept;
int32_t __cdecl decode_tus(uint32_t, const uint8_t*, uint32_t, uint32_t, RpcnProtoTusSink, void*) noexcept;

extern "C" __declspec(dllexport) const RpcnProtoApi* __cdecl
rpcn_proto_get_api(uint32_t version) noexcept
{
    static const RpcnProtoApi api = {RPCN_PROTO_ABI, sizeof(RpcnProtoApi), decode_endpoint, decode_helper,
                                     encode_search, decode_search, encode_enter, decode_enter,
                                     encode_room, decode_external, decode_internal,
                                     decode_members, decode_notice, encode_tus, decode_tus};
    return version == RPCN_PROTO_ABI ? &api : nullptr;
}
