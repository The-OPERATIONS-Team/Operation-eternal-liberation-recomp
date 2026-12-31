#ifndef ACI_RPCN_PROTO_H
#define ACI_RPCN_PROTO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RPCN_PROTO_ABI 3u
/* RPCN body capacities include status (replies only) and length prefix. */
enum { RPCN_SIGNAL_REPLY_MAX = 256, RPCN_NOTIFICATION_MAX = 65536 };
#define RPCN_PROTO_ENTRY "rpcn_proto_get_api"

/* Caller owns both buffers. Return 1 on success, leave output unchanged on
   failure. Address bytes are in network order and port is in host order. */
typedef struct {
    uint8_t ip[4];
    uint16_t port;
} RpcnProtoEndpoint;

enum { RPCN_PROTO_ITEMS = 64, RPCN_PROTO_BIN_MAX = 1024,
       RPCN_SEARCH_REQUEST_MAX = 32768 - 16, RPCN_SEARCH_REPLY_MAX = 131072 - 5 };

typedef struct {
    const uint8_t* data;
    uint32_t size;
} RpcnProtoBytes;

typedef struct {
    uint32_t value;
    uint16_t id;
    uint8_t op;
} RpcnProtoIntAttr;

typedef struct {
    RpcnProtoBytes bytes;
    uint16_t id;
    uint8_t op;
} RpcnProtoBinAttr;

typedef struct {
    uint64_t lobby;
    int32_t option;
    uint32_t world, start, max_results, flag_filter, flags;
    uint32_t int_count, bin_count, id_count;
    RpcnProtoIntAttr ints[RPCN_PROTO_ITEMS];
    RpcnProtoBinAttr bins[RPCN_PROTO_ITEMS];
    uint16_t ids[RPCN_PROTO_ITEMS];
} RpcnProtoSearch;

typedef struct {
    RpcnProtoBytes label;
    uint32_t slots, members;
    uint8_t id, password;
} RpcnProtoGroup;

typedef struct {
    uint64_t lobby, room, password_mask;
    uint32_t world, flags;
    uint16_t server, public_slots, private_slots, open_public, max_slots, open_private, members;
    RpcnProtoBytes npid, name, avatar;
    uint32_t group_count, int_count, searchable_count, bin_count;
    RpcnProtoGroup groups[RPCN_PROTO_ITEMS];
    RpcnProtoIntAttr ints[RPCN_PROTO_ITEMS];
    RpcnProtoBinAttr searchable[RPCN_PROTO_ITEMS], bins[RPCN_PROTO_ITEMS];
} RpcnProtoRoom;

/* Called once synchronously after validation. Views expire on return.
   The sink copies the fields it needs and returns 1 on success. */
typedef int32_t (__cdecl *RpcnProtoRoomSink)(void*, uint32_t start, uint32_t total,
                                           const RpcnProtoRoom*, uint32_t count);

typedef struct {
    uint32_t abi_version;
    uint32_t struct_size;
    /* Unframed SignalingAddr (reply 27) and MatchingSignalingInfo (notification 12). */
    int32_t (__cdecl *decode_endpoint)(const uint8_t*, uint32_t, RpcnProtoEndpoint*);
    int32_t (__cdecl *decode_helper)(const uint8_t*, uint32_t, RpcnProtoEndpoint*);
    /* Command 17, without Communication ID, status or length prefix.
       Encode returns the byte count (including zero) or -1 on failure. */
    int32_t (__cdecl *encode_search)(const RpcnProtoSearch*, uint8_t*, uint32_t);
    int32_t (__cdecl *decode_search)(const uint8_t*, uint32_t, RpcnProtoRoomSink, void*);
} RpcnProtoApi;

typedef const RpcnProtoApi* (__cdecl *RpcnProtoGetApi)(uint32_t abi_version);

/* Resolve once per process. NULL selects the existing C codecs. */
const RpcnProtoApi* rpcn_proto_load(void);

#ifdef __cplusplus
}
#endif
#endif
