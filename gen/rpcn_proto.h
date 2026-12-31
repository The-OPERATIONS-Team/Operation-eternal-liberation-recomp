#ifndef ACI_RPCN_PROTO_H
#define ACI_RPCN_PROTO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RPCN_PROTO_ABI 7u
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
       RPCN_MATCH_REQUEST_MAX = 32768 - 16, RPCN_MATCH_REPLY_MAX = 131072 - 5 };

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

enum { RPCN_PROTO_CREATE = 14, RPCN_PROTO_JOIN = 15 };

typedef struct {
    uint32_t count;
    RpcnProtoBinAttr items[RPCN_PROTO_ITEMS];
} RpcnProtoBins;

typedef struct {
    uint64_t room, lobby, password_mask;
    RpcnProtoBytes password, label, presence;
    uint32_t world, max_slots, flags;
    uint16_t hub;
    uint8_t team, has_signal, topology, signal_flags;
    RpcnProtoBins member, internal, searchable, external;
    uint32_t int_count, group_count, allowed_count, blocked_count;
    RpcnProtoIntAttr ints[RPCN_PROTO_ITEMS];
    RpcnProtoGroup groups[RPCN_PROTO_ITEMS];
    RpcnProtoBytes allowed[RPCN_PROTO_ITEMS], blocked[RPCN_PROTO_ITEMS];
} RpcnProtoEnter;

typedef struct {
    RpcnProtoBytes bytes;
    uint64_t updated;
    uint16_t id, author;
} RpcnProtoInternalAttr;

typedef struct {
    RpcnProtoBytes npid, name, avatar;
    RpcnProtoGroup group;
    uint64_t joined;
    uint32_t flags, attr_count;
    uint16_t id;
    uint8_t team, nat, has_group, role;
    RpcnProtoInternalAttr attrs[RPCN_PROTO_ITEMS];
} RpcnProtoMember;

typedef struct {
    RpcnProtoEndpoint endpoint;
    uint16_t id;
} RpcnProtoPeer;

typedef struct {
    uint64_t room, lobby, password_mask;
    uint32_t world, max_slots, flags;
    uint16_t server, owner;
    uint32_t member_count, group_count, attr_count, peer_count;
    const RpcnProtoMember* members;
    RpcnProtoGroup groups[RPCN_PROTO_ITEMS];
    RpcnProtoInternalAttr attrs[RPCN_PROTO_ITEMS];
    RpcnProtoPeer peers[RPCN_PROTO_ITEMS];
} RpcnProtoInternalRoom;

/* Room, members and byte ranges remain valid only during the sink call. */
typedef int32_t (__cdecl *RpcnProtoEnterSink)(void*, const RpcnProtoInternalRoom*);

enum { RPCN_PROTO_LEAVE = 16, RPCN_PROTO_EXTERNAL_LIST = 18,
       RPCN_PROTO_SET_EXTERNAL = 19, RPCN_PROTO_GET_INTERNAL = 20, RPCN_PROTO_SET_INTERNAL = 21,
       RPCN_PROTO_GET_MEMBER = 22, RPCN_PROTO_SET_MEMBER = 23, RPCN_PROTO_SET_USER = 24,
       RPCN_PROTO_EXTERNAL_MEMBERS = 62 };

typedef struct {
    uint64_t room, password_mask;
    RpcnProtoBytes presence;
    uint32_t flag_filter, flags;
    uint32_t room_count, id_count, int_count, group_count;
    uint8_t has_mask, team;
    uint16_t member_id, server;
    uint64_t rooms[RPCN_PROTO_ITEMS];
    uint16_t ids[RPCN_PROTO_ITEMS];
    RpcnProtoIntAttr ints[RPCN_PROTO_ITEMS];
    RpcnProtoGroup groups[RPCN_PROTO_ITEMS];
    RpcnProtoBins bins, searchable;
} RpcnProtoRoomRequest;

/* All notification and member views expire when their sink returns. */
typedef struct {
    const RpcnProtoMember* member;
    const RpcnProtoInternalRoom* snapshot;
    RpcnProtoBytes presence;
    RpcnProtoEndpoint endpoint;
    uint8_t cause;
    int32_t error;
} RpcnProtoNotice;
typedef int32_t (__cdecl *RpcnProtoNoticeSink)(void*, const RpcnProtoNotice*);
typedef int32_t (__cdecl *RpcnProtoMemberSink)(void*, const RpcnProtoMember*, uint32_t);

enum { RPCN_TUS_SET_VARS = 38, RPCN_TUS_GET_VARS = 39, RPCN_TUS_ADD = 42,
       RPCN_TUS_SET_DATA = 45, RPCN_TUS_GET_DATA = 46, RPCN_TUS_SLOTS = 64,
       RPCN_TUS_DATA_MAX = 1024 * 1024, RPCN_TUS_INFO_MAX = 384 };

typedef struct {
    RpcnProtoBytes user, author, data, info;
    uint64_t date;
    uint32_t has_date, count;
    uint32_t slots[RPCN_TUS_SLOTS];
    int64_t values[RPCN_TUS_SLOTS];
} RpcnProtoTusRequest;

typedef struct {
    RpcnProtoBytes owner, author, info, data;
    uint64_t timestamp;
    int64_t value, old_value;
    uint32_t present;
} RpcnProtoTusResult;

/* Synchronous only. Copy all bytes needed by later chunk reads in the sink. */
typedef int32_t (__cdecl *RpcnProtoTusSink)(void*, const RpcnProtoTusResult*, uint32_t);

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
    /* Commands 14 and 15 use the same framing and return conventions as 17. */
    int32_t (__cdecl *encode_enter)(uint32_t, const RpcnProtoEnter*, uint8_t*, uint32_t);
    int32_t (__cdecl *decode_enter)(uint32_t, const uint8_t*, uint32_t, RpcnProtoEnterSink, void*);
    /* Command 16 and commands 18-24. Status-only replies
       and the little-endian leave result stay in C. */
    int32_t (__cdecl *encode_room)(uint32_t, const RpcnProtoRoomRequest*, uint8_t*, uint32_t);
    int32_t (__cdecl *decode_external)(const uint8_t*, uint32_t, RpcnProtoRoomSink, void*);
    int32_t (__cdecl *decode_internal)(const uint8_t*, uint32_t, RpcnProtoEnterSink, void*);
    int32_t (__cdecl *decode_members)(uint32_t, const uint8_t*, uint32_t, RpcnProtoMemberSink, void*);
    int32_t (__cdecl *decode_notice)(uint32_t, uint64_t, const uint8_t*, uint32_t, RpcnProtoNoticeSink, void*);
    int32_t (__cdecl *encode_tus)(uint32_t, const RpcnProtoTusRequest*, uint8_t*, uint32_t);
    int32_t (__cdecl *decode_tus)(uint32_t, const uint8_t*, uint32_t, uint32_t, RpcnProtoTusSink, void*);
} RpcnProtoApi;

typedef const RpcnProtoApi* (__cdecl *RpcnProtoGetApi)(uint32_t abi_version);

/* Resolve once per process. NULL prevents RPCN startup. Offline play requires no DLL. */
const RpcnProtoApi* rpcn_proto_load(void);

#ifdef __cplusplus
}
#endif
#endif
