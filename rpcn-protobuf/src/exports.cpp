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

static int32_t __cdecl decode_endpoint(const uint8_t* data, uint32_t size,
                                       RpcnProtoEndpoint* out) noexcept
{
    if (!data || !out || !size || size > 65536) return 0;
    try {
        np2_structs::SignalingAddr msg;
        if (!msg.ParseFromArray(data, static_cast<int>(size)) || msg.ip().size() != 4)
            return 0;
        const auto port = msg.port().value();
        const auto first = static_cast<uint8_t>(msg.ip()[0]);
        if (!first || first >= 224 || !port || port > UINT16_MAX ||
            !valid_wire_port(data, static_cast<int>(size), port)) return 0;
        std::memcpy(out->ip, msg.ip().data(), 4);
        out->port = static_cast<uint16_t>(port);
        return 1;
    } catch (...) {
        return 0;
    }
}

extern "C" __declspec(dllexport) const RpcnProtoApi* __cdecl
rpcn_proto_get_api(uint32_t version) noexcept
{
    static const RpcnProtoApi api = {RPCN_PROTO_ABI, sizeof(RpcnProtoApi), decode_endpoint};
    return version == RPCN_PROTO_ABI ? &api : nullptr;
}
