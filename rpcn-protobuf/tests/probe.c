#include "rpcn_proto.h"
#include "fixtures.h"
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
    if (!api->decode_helper(helper_ok, sizeof(helper_ok), &out) ||
        out.port != 3658 || memcmp(out.ip, wire + 2, 4)) return 9;
    if (api->decode_helper(NULL, 1, &out) ||
        api->decode_helper(helper_ok, sizeof(helper_ok), NULL) ||
        api->decode_helper(helper_ok, sizeof(helper_ok)-1, &out) ||
        memcmp(&before, &out, sizeof(out))) return 10;
    RpcnProtoSearch search = {0};
    uint8_t buf[8];
    search.world = 1;
    if (api->encode_search(&search, buf, sizeof(buf)) != 2 || buf[0] != 16 || buf[1] != 1)
        return 11;
    if (api->decode_search(search_response, sizeof(search_response), NULL, NULL)) return 12;
    RpcnProtoEnter enter = {0};
    enter.room = 1;
    if (api->encode_enter(RPCN_PROTO_JOIN, &enter, buf, sizeof(buf)) != 4 ||
        buf[0] != 8 || buf[1] != 1 || buf[2] != 50 || buf[3] != 0) return 13;
    if (api->encode_enter(999, &enter, buf, sizeof(buf)) != -1) return 14;
    RpcnProtoRoomRequest member = {0};
    member.room = 1;
    if (api->encode_room(RPCN_PROTO_GET_MEMBER, &member, buf, sizeof(buf)) != 4 ||
        buf[0] != 8 || buf[1] != 1 || buf[2] != 18 || buf[3] != 0) return 15;
    if (api->decode_notice(2, 1, notice_destroy, sizeof(notice_destroy), NULL, NULL)) return 16;
    return 0;
}
