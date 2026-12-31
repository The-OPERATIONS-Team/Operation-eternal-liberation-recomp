#include "rpcn_proto.h"
#include <windows.h>
#include <string.h>

int main(int argc, char** argv)
{
    if (argc != 2) return 1;
    const RpcnProtoApi* api = rpcn_proto_load();
    if (rpcn_proto_load() != api) return 2;
    HMODULE module = GetModuleHandleW(L"rpcn-protobuf.dll");
    if (strcmp(argv[1], "valid")) return api || module ? 3 : 0;
    if (!module || !api) return 4;
    RpcnProtoGetApi get = (RpcnProtoGetApi)GetProcAddress(module, RPCN_PROTO_ENTRY);
    if (!get || get(RPCN_PROTO_ABI + 1)) return 5;
    const uint8_t wire[] = {10,4,127,0,0,1,18,3,8,0xca,0x1c};
    RpcnProtoEndpoint out = {0};
    if (!api->decode_endpoint(wire, sizeof(wire), &out) ||
        out.port != 3658 || memcmp(out.ip, wire + 2, 4)) return 6;
    RpcnProtoEndpoint before = out;
    for (uint32_t n = 0; n < sizeof(wire); ++n)
        if (api->decode_endpoint(wire, n, &out) || memcmp(&out, &before, sizeof(out))) return 7;
    if (api->decode_endpoint(NULL, 1, &out) ||
        api->decode_endpoint(wire, sizeof(wire), NULL)) return 8;
    return 0;
}
