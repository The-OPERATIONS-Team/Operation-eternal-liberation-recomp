#ifndef ACI_RPCN_PROTO_H
#define ACI_RPCN_PROTO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RPCN_PROTO_ABI 1u
#define RPCN_PROTO_ENTRY "rpcn_proto_get_api"

/* Caller owns both buffers. Return 1 on success, leave output unchanged on
   failure. Address bytes are in network order and port is in host order. */
typedef struct {
    uint8_t ip[4];
    uint16_t port;
} RpcnProtoEndpoint;

typedef struct {
    uint32_t abi_version;
    uint32_t struct_size;
    int32_t (__cdecl *decode_endpoint)(const uint8_t*, uint32_t, RpcnProtoEndpoint*);
} RpcnProtoApi;

typedef const RpcnProtoApi* (__cdecl *RpcnProtoGetApi)(uint32_t abi_version);

/* Resolve once per process. NULL selects the existing C codecs. */
const RpcnProtoApi* rpcn_proto_load(void);

#ifdef __cplusplus
}
#endif
#endif
