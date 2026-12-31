#include "rpcn_proto.h"
#include "np2_structs.pb.h"
#include <cstring>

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
        if (!first || first >= 224 || !port || port > UINT16_MAX) return 0;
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
