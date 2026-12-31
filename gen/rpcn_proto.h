#ifndef ACI_RPCN_PROTO_H
#define ACI_RPCN_PROTO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RPCN_PROTO_ABI 2u
/* RPCN body capacities include status (replies only) and length prefix. */
enum { RPCN_SIGNAL_REPLY_MAX = 256, RPCN_NOTIFICATION_MAX = 65536 };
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
    /* Unframed SignalingAddr (reply 27) and MatchingSignalingInfo (notification 12). */
    int32_t (__cdecl *decode_endpoint)(const uint8_t*, uint32_t, RpcnProtoEndpoint*);
    int32_t (__cdecl *decode_helper)(const uint8_t*, uint32_t, RpcnProtoEndpoint*);
} RpcnProtoApi;

typedef const RpcnProtoApi* (__cdecl *RpcnProtoGetApi)(uint32_t abi_version);

/* Resolve once per process. NULL selects the existing C codecs. */
const RpcnProtoApi* rpcn_proto_load(void);

#ifdef __cplusplus
}
#endif
#endif
