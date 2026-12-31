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
CHECK_LAYOUT(sizeof(RpcnProtoApi) == 24, "x64 table size");
CHECK_LAYOUT(offsetof(RpcnProtoApi, abi_version) == 0, "version offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, struct_size) == 4, "size offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_endpoint) == 8, "decoder offset");
CHECK_LAYOUT(offsetof(RpcnProtoApi, decode_helper) == 16, "helper offset");
#undef CHECK_LAYOUT

/* Test-only round trip of known SetUserInfo fields. -1 invalid, otherwise
   required size. If capacity is insufficient, no bytes are written. */
typedef int32_t (__cdecl *RoundTrip)(const uint8_t*, uint32_t, uint8_t*, uint32_t);
#endif
