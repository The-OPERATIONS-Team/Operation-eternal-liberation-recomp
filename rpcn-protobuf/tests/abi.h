#ifndef RPCN_TEST_ABI_H
#define RPCN_TEST_ABI_H
#include "rpcn_proto.h"
#include <stddef.h>

#ifdef __cplusplus
#define CHECK_LAYOUT static_assert
#else
#ifdef NDEBUG
#error Differential probes require active assertions
#endif
#define CHECK_LAYOUT _Static_assert
#endif
CHECK_LAYOUT(sizeof(RpcnProtoEndpoint) == 6, "endpoint size");
CHECK_LAYOUT(offsetof(RpcnProtoEndpoint, ip) == 0, "ip offset");
CHECK_LAYOUT(offsetof(RpcnProtoEndpoint, port) == 4, "port offset");
CHECK_LAYOUT(sizeof(RpcnProtoApi) == 112, "x64 table size");
CHECK_LAYOUT(offsetof(RpcnProtoApi, abi_version) == 0, "version offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, struct_size) == 4, "size offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_endpoint) == 8, "decoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_helper) == 16, "helper offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, encode_search) == 24, "search encoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_search) == 32, "search decoder offset");
CHECK_LAYOUT(sizeof(RpcnProtoSearch) == 2224, "search request size");
CHECK_LAYOUT(offsetof(RpcnProtoRoom, groups) == 112, "room groups offset");
CHECK_LAYOUT(sizeof(RpcnProtoRoom) == 5744, "external room size");
CHECK_LAYOUT(offsetof(RpcnProtoApi, encode_enter) == 40, "enter encoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_enter) == 48, "enter decoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoEnter, member) == 96, "member attributes offset");
CHECK_LAYOUT(offsetof(RpcnProtoInternalRoom, members) == 56, "member list offset");
CHECK_LAYOUT(sizeof(RpcnProtoMember) == 2152, "member size");
CHECK_LAYOUT(offsetof(RpcnProtoApi, encode_room) == 56, "room encoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_external) == 64, "external decoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_internal) == 72, "internal decoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoRoomRequest, rooms) == 64, "room IDs offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_members) == 80, "member decoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_notice) == 88, "notification decoder offset");
CHECK_LAYOUT(sizeof(RpcnProtoNotice) == 48, "notification size");
CHECK_LAYOUT(offsetof(RpcnProtoApi, encode_tus) == 96, "TUS encoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_tus) == 104, "TUS decoder offset");
CHECK_LAYOUT(sizeof(RpcnProtoTusRequest) == 848, "TUS request size");
CHECK_LAYOUT(sizeof(RpcnProtoTusResult) == 96, "TUS result size");
#undef CHECK_LAYOUT

/* Test-only round trip of known SetUserInfo fields. -1 invalid, otherwise
   required size. If capacity is insufficient, no bytes are written. */
typedef int32_t (__cdecl *RoundTrip)(const uint8_t*, uint32_t, uint8_t*, uint32_t);
#endif
