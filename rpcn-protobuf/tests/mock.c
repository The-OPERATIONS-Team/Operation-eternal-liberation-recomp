#include "rpcn_proto.h"
#include <stddef.h>

#ifdef NO_ENTRY
__declspec(dllexport) void unrelated(void) {}
#else
static int32_t __cdecl dummy(const uint8_t* data, uint32_t n, RpcnProtoEndpoint* out)
{
    return 0;
}

__declspec(dllexport) const RpcnProtoApi* __cdecl rpcn_proto_get_api(uint32_t version)
{
#ifdef WRONG_ABI
    static const RpcnProtoApi api = {1, sizeof(api), dummy, dummy};
#elif defined(NO_SEARCH)
    static const RpcnProtoApi api = {RPCN_PROTO_ABI, sizeof(api), dummy, dummy, NULL, NULL};
#elif defined(SHORT_TABLE)
    static const RpcnProtoApi api = {RPCN_PROTO_ABI, 8, dummy, dummy};
#else
    static const RpcnProtoApi api = {RPCN_PROTO_ABI, sizeof(api), dummy, NULL};
#endif
    return &api;
}
#endif
