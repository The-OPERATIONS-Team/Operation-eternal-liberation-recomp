// Exercise the existing Matching2 array builder and encoder directly.
#define rpcn_room_notification test_room_notification
#include "game_matching.c"
#undef rpcn_room_notification
#include "abi.h"
#include "matching_reference.h"
#include "fixtures.h"
#include <assert.h>

static void check_fields(PbView msg, int from_guest)
{
    PbField fields[3];
    PbView items[4];
    assert(pb_record(msg, fields, 3));
    assert(fields[1].id == 1 && pb_unwrap(fields[1]) == 0);
    assert(collect(msg, 2, items, 4) == 4);
    const unsigned ids[] = {42, 0, 0, 42}, lengths[] = {3, 0, 1, 2};
    const uint8_t payloads[][3] = {{65,0,255}, {0}, {0}, {1,2}};
    for (int i = 0; i < 4; ++i) {
        assert(pb_record(items[i], fields, 3));
        // The guest has a numeric ID only. Its writer always supplies a wrapper.
        assert(fields[1].id == (from_guest || i != 1));
        assert(pb_unwrap(fields[1]) == ids[i]);
        assert(fields[2].bytes.size == lengths[i]);
        if (lengths[i]) assert(!memcmp(fields[2].bytes.data, payloads[i], lengths[i]));
    }
}

void compare_attributes(RoundTrip fn)
{
    uint8_t out[256], legacy[256];
    memset(out, 0xaa, sizeof(out));
    assert(fn(user_info, 0, NULL, 0) == 0);
    int32_t n = fn(user_info, sizeof(user_info), NULL, 0);
    assert(n > 0 && n < sizeof(out));
    for (int32_t i = 0; i < n; ++i)
        assert(fn(user_info, sizeof(user_info), out, i) == n);
    for (unsigned i = 0; i < sizeof(out); ++i) assert(out[i] == 0xaa);
    assert(fn(user_info, sizeof(user_info), out, n) == n && out[n] == 0xaa);
    PbView original = {user_info, sizeof(user_info)}, decoded = {out, n};
    check_fields(original, 0);
    check_fields(decoded, 0);

    uint8_t a[256] = {0}, b[256] = {0};
    EventData first = {.bytes=a, .size=12}, second = {.bytes=b, .size=12};
    assert(attrs(&first, 4, original, 2, BINARY));
    assert(attrs(&second, 4, decoded, 2, BINARY));
    assert(first.size == second.size && first.count == second.count);
    assert(!memcmp(first.pointers, second.pointers, sizeof(first.pointers)));
    assert(!memcmp(a, b, first.size));
    assert(PPU_LW(a, 4) == 12 && PPU_LW(a, 8) == 4 && PPU_LH(a, 12) == 42);
    PbWriter w = {legacy, 0, sizeof(legacy)};
    pb_wrapped(&w, 1, 0);
    write_attrs(&w, 2, (Guest){a, first.size}, 4, 1, 0);
    assert(!w.error);
    check_fields((PbView){legacy, w.size}, 1);
    n = fn(legacy, w.size, out, sizeof(out));
    assert(n > 0 && n <= sizeof(out));
    check_fields((PbView){out, n}, 1);

    uint8_t big[PACKET_CAP + 1] = {0}, inner[1040], bytes[1025] = {0};
    assert(fn(user_info, sizeof(user_info)-1, out, sizeof(out)) == -1);
    assert(fn(big, sizeof(big), out, sizeof(out)) == -1);
    w = (PbWriter){big, 0, sizeof(big)};
    pb_wrapped(&w, 1, 65536);
    assert(fn(big, w.size, NULL, 0) == -1);
    w.size = 0;
    for (int i = 0; i < MAX_ITEMS; ++i) pb_bytes(&w, 2, NULL, 0);
    assert(fn(big, w.size, NULL, 0) > 0);
    pb_bytes(&w, 2, NULL, 0);
    assert(fn(big, w.size, NULL, 0) == -1);
    for (unsigned len = 1024; len <= 1025; ++len) {
        PbWriter item = {inner, 0, sizeof(inner)};
        pb_bytes(&item, 2, bytes, len);
        w.size = 0;
        pb_message(&w, 2, &item);
        assert(!w.error && (fn(big, w.size, NULL, 0) > 0) == (len == 1024));
    }
}

static void compare_search_request(const RpcnProtoApi* api)
{
    uint8_t mem[512] = {0}, a[512], b[512];
    Guest g = {mem, sizeof(mem)};
    const uint32_t p = 16;
    PPU_STW(mem, p, UINT32_MAX);
    PPU_STW(mem, p+4, 99);
    context.sole_world = 7;
    PPU_STW(mem, p+16, 2);
    PPU_STW(mem, p+20, 20);
    PPU_STW(mem, p+24, 0x80000001);
    PPU_STW(mem, p+28, 1);
    PPU_STW(mem, p+32, 128);
    PPU_STW(mem, p+36, 1);
    PPU_STW(mem, p+40, 160);
    PPU_STW(mem, p+44, 1);
    PPU_STW(mem, p+48, 200);
    PPU_STW(mem, p+52, 2);
    mem[128] = 1;
    PPU_STH(mem, 132, 76);
    PPU_STW(mem, 136, 42);
    PPU_STH(mem, 164, 84);
    PPU_STW(mem, 168, 240);
    PPU_STW(mem, 172, 3);
    mem[240] = 1;
    mem[242] = 255;
    PPU_STH(mem, 200, 84);
    PPU_STH(mem, 202, 76);
    for (unsigned lobby = 0; lobby <= 1; ++lobby) {
        PPU_STD(mem, p+8, lobby ? UINT64_C(0x10000000a) : 0);
        PbWriter old = {a, 0, sizeof(a)};
        PacketBuffer current = {b, 0, sizeof(b)};
        write_request(&old, SEARCH_ROOM, g, p);
        assert(!old.error && encode_search_request(api, &current, g, p));
        assert(current.size == old.size && !memcmp(a, b, old.size));
        if (!lobby) assert(old.size == sizeof(search_request) && !memcmp(a, search_request, old.size));
        memset(b, 0x55, sizeof(b));
        current.capacity = old.size - 1;
        assert(!encode_search_request(api, &current, g, p));
        for (unsigned i = 0; i < sizeof(b); ++i) assert(b[i] == 0x55);
    }
    context.sole_world = 0;
    PacketBuffer w = {b, 0, sizeof(b)};
    PPU_STW(mem, 168, 511);
    assert(!encode_search_request(api, &w, g, p));
    PPU_STW(mem, 172, 0);
    assert(encode_search_request(api, &w, g, p));
    PPU_STW(mem, p+52, 65);
    assert(!encode_search_request(api, &w, g, p));
}

static void compare_search_reply(const uint8_t* wire, size_t n)
{
    uint8_t frame[512] = {0};
    assert(n <= sizeof(frame)-5);
    write_le(frame+1, n, 4);
    memcpy(frame+5, wire, n);
    Request req = {.command=SEARCH_ROOM};
    EventData old = {.bytes=calloc(1, REPLY_CAP)};
    assert(old.bytes && list_reply(&old, SEARCH_ROOM, (PbView){wire,n}));
    assert(!decode_reply(&req, frame, n+5));
    memset(frame, 0xff, sizeof(frame));
    assert(old.size == req.data.size && old.count == req.data.count);
    assert(!memcmp(old.bytes, req.data.bytes, old.size));
    assert(!memcmp(old.pointers, req.data.pointers, old.count * sizeof(uint32_t)));
    if (n) {
        assert(PPU_LW(req.data.bytes, 8) == 2 && PPU_LW(req.data.bytes, 12) == 16);
        assert(PPU_LW(req.data.bytes, 16) == 104);
        assert(PPU_LD(req.data.bytes, 104+24) == 123);
    }
    free(old.bytes);
    free(req.data.bytes);
}

static int32_t __cdecl reject_sink(void* opaque, uint32_t start, uint32_t total,
                                  const RpcnProtoRoom* rooms, uint32_t count)
{
    ++*(unsigned*)opaque;
    return 0;
}

void compare_search(void)
{
    const RpcnProtoApi* api = rpcn_proto_load();
    assert(api);
    compare_search_request(api);
    compare_search_reply(search_response, sizeof(search_response));
    compare_search_reply(search_response, 0);
    unsigned calls = 0;
    // Wrapped server ID 2^32+1 must not silently truncate to 1.
    const uint8_t overflow[] = {26,10,10,6,8,0x81,0x80,0x80,0x80,0x10,48,1};
    assert(!api->decode_search(overflow, sizeof(overflow), reject_sink, &calls));
    assert(!api->decode_search(search_response, sizeof(search_response)-1, reject_sink, &calls));
    uint8_t room_list[65*4];
    for (int i = 0; i < 65; ++i) memcpy(room_list + i*4, (uint8_t[]){26,2,48,1}, 4);
    assert(!api->decode_search(room_list, sizeof(room_list), reject_sink, &calls));
    assert(!calls);
    assert(!api->decode_search(room_list, sizeof(room_list)-4, reject_sink, &calls));
    assert(calls == 1);
    puts("PASS search filters, scope, limits, room list, guest bytes and relocations");
}

static void compare_enter_request(unsigned cmd)
{
    uint8_t mem[1024] = {0}, a[512], b[512];
    const int create = cmd == CREATE_ROOM;
    const uint32_t p = 16, pair = p + (create ? 92 : 16);
    Guest g = {mem, sizeof(mem)};
    context.sole_world = 7;
    context.signal_callback = 1;
    PPU_STW(mem, pair, 160);
    PPU_STW(mem, pair + 4, 1);
    PPU_STH(mem, 160, 0x59);
    PPU_STW(mem, 164, 180);
    PPU_STW(mem, 168, 3);
    mem[180] = 11;
    mem[182] = 22;
    if (create) {
        PPU_STW(mem, p, 99);
        PPU_STW(mem, p + 16, 4);
    } else {
        PPU_STD(mem, p, UINT64_C(0x100000002));
        PPU_STW(mem, p + 40, 3);
        mem[p + 24] = 1;
        mem[p + 26] = 3;
    }
    for (int full = 0; full < 2; ++full) {
        if (full) {
            memcpy(mem + 220, "a\0b_____group123", 16);
            PPU_STW(mem, p + (create ? 56 : 8), 220);
            PPU_STW(mem, p + (create ? 88 : 12), 228);
            mem[p + (create ? 100 : 44)] = 2;
            if (create) {
                PPU_STD(mem, p + 8, UINT64_C(0x100000003));
                PPU_STW(mem, p + 20, 0x80000001);
                for (uint32_t j = 24; j <= 48; j += 8) {
                    PPU_STW(mem, p + j, j == 32 ? 240 : 160);
                    PPU_STW(mem, p + j + 4, 1);
                }
                PPU_STH(mem, 240, 76);
                PPU_STW(mem, 244, 42);
                PPU_STW(mem, p + 60, 256);
                PPU_STW(mem, p + 64, 1);
                PPU_STW(mem, 256, 4);
                mem[260] = mem[269] = 1;
                memcpy(mem + 261, "group123", 8);
                PPU_STW(mem, p + 68, 280);
                PPU_STD(mem, 280, UINT64_C(0x8000000000000001));
                PPU_STW(mem, p + 72, 300);
                PPU_STW(mem, p + 76, 1);
                PPU_STW(mem, p + 80, 340);
                PPU_STW(mem, p + 84, 1);
                memcpy(mem + 300, "Allow", 5);
                memcpy(mem + 340, "Block", 5);
                PPU_STW(mem, p + 104, 400);
                mem[400] = 2;
                mem[401] = 1;
                PPU_STH(mem, 402, 17);
            }
        }
        PbWriter old = {a, 0, sizeof(a)};
        PacketBuffer current = {b, 0, sizeof(b)};
        write_request(&old, cmd, g, p);
        assert(!old.error && encode_enter_request(rpcn_proto_load(), cmd, &current, g, p));
        assert(current.size == old.size && !memcmp(a, b, old.size));
        if (!full) {
            assert(old.size == (create ? sizeof(create_request) : sizeof(join_request)));
            assert(!memcmp(a, create ? create_request : join_request, old.size));
        }
        current.capacity = old.size - 1;
        assert(!encode_enter_request(rpcn_proto_load(), cmd, &current, g, p));
    }
    PacketBuffer w = {b, 0, sizeof(b)};
    PPU_STW(mem, create ? p + 104 : p + 40, create ? 1020 : 17);
    assert(!encode_enter_request(rpcn_proto_load(), cmd, &w, g, p));
    context.sole_world = context.signal_callback = 0;
}

static int32_t __cdecl verify_peers(void* opaque, const RpcnProtoInternalRoom* room)
{
    const unsigned cmd = *(unsigned*)opaque;
    assert(room->owner == 17);
    assert(room->peer_count == (cmd == JOIN_ROOM));
    if (room->peer_count) {
        assert(room->peers[0].id == 17 && room->peers[0].endpoint.port == 3658);
        assert(!memcmp(room->peers[0].endpoint.ip, (uint8_t[]){127,0,0,2}, 4));
    }
    return 1;
}

static void compare_enter_reply(unsigned cmd, const uint8_t* wire, uint32_t n)
{
    const RpcnProtoApi* api = rpcn_proto_load();
    assert(api->decode_enter(cmd, wire, n, verify_peers, &cmd));
    uint8_t frame[1024] = {0};
    assert(n <= sizeof(frame)-5);
    write_le(frame+1, n, 4);
    memcpy(frame+5, wire, n);
    memcpy(context.npid, cmd == CREATE_ROOM ? "Owner" : "Guest", 6);
    EventData old = {.bytes=calloc(1, REPLY_CAP)};
    PbField f[2];
    assert(old.bytes && pb_record((PbView){wire,n}, f, 2));
    allocate(&old, 4, 4);
    uint32_t at = allocate(&old, 72, 8);
    point(&old, 0, at);
    assert(internal_room(&old, at, f[1].bytes));
    Request req = {.command=cmd};
    assert(!decode_reply(&req, frame, n+5));
    memset(frame, 0xff, sizeof(frame));
    assert(old.size == req.data.size && old.count == req.data.count);
    assert(!memcmp(old.bytes, req.data.bytes, old.size));
    assert(!memcmp(old.pointers, req.data.pointers, old.count * sizeof(uint32_t)));
    uint32_t me = PPU_LW(req.data.bytes, at+44), owner = PPU_LW(req.data.bytes, at+48);
    assert(me && owner && (me == owner) == (cmd == CREATE_ROOM));
    assert(PPU_LH(req.data.bytes, owner+56) == 17);
    assert(PPU_LH(req.data.bytes, me+56) == (cmd == CREATE_ROOM ? 17 : 33));
    free(old.bytes);
    free(req.data.bytes);
    const LocalMember* m = cached_member(17);
    assert(m && m->length == 3 && m->payload[0] == 11 && m->payload[2] == 22);
    EventData failed = {.bytes=calloc(1, REPLY_CAP)};
    assert(failed.bytes);
    assert(!api->decode_enter(cmd, wire, n-1, enter_results, &failed));
    assert(!failed.size);
    // An overflowing 32-bit member ID would become a different 16-bit peer.
    const uint8_t bad_id[] = {10, 8, 32, 1, 58, 4, 24, 0x80, 0x80, 4};
    assert(!api->decode_enter(cmd, bad_id, sizeof(bad_id), verify_peers, &cmd));
    failed.size = REPLY_CAP - 4;
    assert(!api->decode_enter(cmd, wire, n, enter_results, &failed));
    assert(failed.error);
    free(failed.bytes);
    assert(cached_member(17) == m && m->length == 3);
}

void compare_enter(void)
{
    compare_enter_request(CREATE_ROOM);
    compare_enter_request(JOIN_ROOM);
    compare_enter_reply(CREATE_ROOM, create_response, sizeof(create_response));
    compare_enter_reply(JOIN_ROOM, join_response, sizeof(join_response));
    puts("PASS create/join, host and guest pointers, cache, attributes and peer addresses");
}

static void room_request_case(unsigned cmd, const uint8_t* fixture, size_t n)
{
    uint8_t mem[512] = {0}, buf[512], legacy[512];
    Guest guest = {mem, sizeof(mem)};
    uint32_t p = 16;
    PPU_STD(mem,p,UINT64_C(0x100000002));
    PPU_STH(mem,128,87);
    PPU_STH(mem,130,88);
    mem[256] = 1;
    mem[258] = 255;
    for (unsigned i=0; i<3; ++i) {
        PPU_STH(mem,160+12*i, i == 2 ? 87 : 84+i);
        PPU_STW(mem,164+12*i,256);
        PPU_STW(mem,168+12*i,3);
    }
    switch (cmd) {
    case LEAVE_ROOM:
        mem[p+8] = 1;
        mem[p+10] = 3;
        PPU_STW(mem,p+24,3);
        break;
    case EXTERNAL_LIST:
        PPU_STD(mem,96,UINT64_C(0x100000002));
        PPU_STD(mem,104,3);
        PPU_STW(mem,p,96);
        PPU_STW(mem,p+4,2);
        // fall through
    case GET_INTERNAL:
        PPU_STW(mem,p+8,128);
        PPU_STW(mem,p+12,2);
        break;
    case SET_EXTERNAL:
        PPU_STH(mem,144,76);
        PPU_STW(mem,148,42);
        PPU_STW(mem,p+8,144);
        PPU_STW(mem,p+12,1);
        PPU_STW(mem,p+16,160);
        PPU_STW(mem,p+20,1);
        PPU_STW(mem,p+24,172);
        PPU_STW(mem,p+28,1);
        break;
    case SET_INTERNAL:
        PPU_STW(mem,p+8,0x80000001);
        PPU_STW(mem,p+12,1);
        PPU_STW(mem,p+16,184);
        PPU_STW(mem,p+20,1);
        PPU_STW(mem,p+24,208);
        PPU_STW(mem,p+28,1);
        mem[208] = mem[209] = 1;
        PPU_STW(mem,p+32,224);
        PPU_STW(mem,p+36,240);
        PPU_STW(mem,p+40,1);
        PPU_STH(mem,240,17);
        break;
    }
    PacketBuffer w = {buf,0,sizeof(buf)};
    PbWriter old = {legacy,0,sizeof(legacy)};
    assert(encode_room_request(rpcn_proto_load(),cmd,&w,guest,p));
    assert(w.size == n && !memcmp(buf,fixture,n));
    write_request(&old,cmd,guest,p);
    assert(!old.error);
    if (cmd != EXTERNAL_LIST && cmd != SET_INTERNAL) {
        assert(old.size == n && !memcmp(legacy,fixture,n));
    } else {
        // Legacy emits individual varints. Protobuf packs repeated uint64.
        PbView v = {legacy,old.size};
        unsigned seen = 0;
        while (v.size) {
            PbField field;
            assert(pb_field(&v,&field));
            if (field.id != (cmd == EXTERNAL_LIST ? 1 : 6)) continue;
            assert(field.wire == 0);
            if (cmd == EXTERNAL_LIST) assert(field.number == (seen ? 3 : UINT64_C(0x100000002)));
            else assert(field.number == 0);
            ++seen;
        }
        assert(seen == (cmd == EXTERNAL_LIST ? 2 : 1));
    }
    w.capacity = n-1;
    assert(!encode_room_request(rpcn_proto_load(),cmd,&w,guest,p));
    w.capacity = sizeof(buf);
    if (cmd == SET_INTERNAL) {
        PPU_STW(mem,p+32,0);
        assert(encode_room_request(rpcn_proto_load(),cmd,&w,guest,p) && w.size == n-3);
        PPU_STW(mem,p+32,510);
    } else if (cmd == LEAVE_ROOM) PPU_STW(mem,p+24,17);
    else PPU_STW(mem,p+12,65);
    assert(!encode_room_request(rpcn_proto_load(),cmd,&w,guest,p));
}

static void room_reply_case(unsigned cmd, const uint8_t* wire, size_t n)
{
    uint8_t frame[1024] = {0};
    assert(n <= sizeof(frame)-5);
    write_le(frame+1,n,4);
    memcpy(frame+5,wire,n);
    EventData old = {.bytes=calloc(1,REPLY_CAP)};
    assert(old.bytes);
    if (cmd == GET_INTERNAL) {
        allocate(&old,4,4);
        uint32_t at = allocate(&old,72,8);
        point(&old,0,at);
        assert(internal_room(&old,at,(PbView){wire,n}));
    } else assert(list_reply(&old,cmd,(PbView){wire,n}));
    Request req = {.command=cmd};
    members_cache[0].id = 1234;
    assert(!decode_reply(&req,frame,n+5));
    assert(members_cache[0].id == 1234);
    memset(frame,0,sizeof(frame));
    assert(old.size == req.data.size && old.count == req.data.count);
    assert(!memcmp(old.bytes, req.data.bytes, old.size));
    assert(!memcmp(old.pointers, req.data.pointers, old.count*sizeof(uint32_t)));
    free(old.bytes);
    free(req.data.bytes);
}

void compare_room_data(void)
{
    room_request_case(LEAVE_ROOM,leave_request,sizeof(leave_request));
    room_request_case(EXTERNAL_LIST,external_request,sizeof(external_request));
    room_request_case(GET_INTERNAL,internal_request,sizeof(internal_request));
    room_request_case(SET_EXTERNAL,set_external_request,sizeof(set_external_request));
    room_request_case(SET_INTERNAL,set_internal_request,sizeof(set_internal_request));
    room_reply_case(EXTERNAL_LIST,external_response,sizeof(external_response));
    room_reply_case(EXTERNAL_LIST,external_response,0);
    room_reply_case(GET_INTERNAL,internal_response,sizeof(internal_response));
    uint8_t result[9] = {0,1,2,3,4,5,6,7,8};
    Request req = {.command=LEAVE_ROOM};
    assert(!decode_reply(&req,result,9) && PPU_LD(req.data.bytes,0)==UINT64_C(0x0807060504030201));
    free(req.data.bytes);
    req = (Request){.command=LEAVE_ROOM};
    assert(decode_reply(&req,result,8)==SERVER_FAILURE);
    free(req.data.bytes);
    req = (Request){.command=SET_INTERNAL};
    assert(!decode_reply(&req,result,1) && decode_reply(&req,result,2)==SERVER_FAILURE);
    puts("PASS leave, room data requests, masks, snapshots and status-only replies");
}

static void member_request_case(unsigned cmd, const uint8_t* fixture, size_t n)
{
    uint8_t mem[256] = {0}, a[128], b[128];
    Guest guest = {mem,sizeof(mem)};
    const uint32_t p = 16;
    if (cmd == SET_USER) PPU_STH(mem,p,3);
    else PPU_STD(mem,p,UINT64_C(0x100000002));
    if (cmd == GET_MEMBER) PPU_STH(mem,p+8,17);
    uint32_t pair = p + (cmd == SET_USER ? 4 : cmd == GET_MEMBER ? 16 : 24);
    PPU_STW(mem,pair,128);
    PPU_STW(mem,pair+4,1);
    PPU_STH(mem,128,cmd == SET_USER ? 0x5f : 0x59);
    PPU_STW(mem,132,160);
    PPU_STW(mem,136,3);
    mem[160]=1;
    mem[162]=3;
    PbWriter old = {a,0,sizeof(a)};
    PacketBuffer current = {b,0,sizeof(b)};
    write_request(&old,cmd,guest,p);
    assert(!old.error && encode_room_request(rpcn_proto_load(),cmd,&current,guest,p));
    assert(old.size == n && current.size == n && !memcmp(a,b,n) && !memcmp(b,fixture,n));
    PPU_STW(mem,pair+4,65);
    assert(!encode_room_request(rpcn_proto_load(),cmd,&current,guest,p));
}

static void member_reply_case(unsigned cmd, const uint8_t* wire, size_t n)
{
    EventData old = {.bytes=calloc(1,REPLY_CAP)};
    assert(old.bytes);
    if (cmd == GET_MEMBER) {
        allocate(&old,4,4);
        uint32_t at = allocate(&old,80,8);
        point(&old,0,at);
        assert(member(&old,at,(PbView){wire,n},1));
    } else assert(list_reply(&old,cmd,(PbView){wire,n}));
    Request req = {.command=cmd};
    uint8_t frame[1024] = {0};
    assert(n <= sizeof(frame)-5);
    write_le(frame+1,n,4);
    memcpy(frame+5,wire,n);
    assert(!decode_reply(&req,frame,n+5));
    assert(old.size == req.data.size && old.count == req.data.count);
    assert(!memcmp(old.bytes,req.data.bytes,old.size));
    assert(!memcmp(old.pointers,req.data.pointers,old.count*sizeof(uint32_t)));
    free(old.bytes);
    free(req.data.bytes);
}

// Feed one framed notification through the real dispatcher and event arena.
static unsigned pending_type;
static uint64_t pending_room;
static PbView pending;
int test_room_notification(unsigned* type, void* bytes, size_t capacity, size_t* size)
{
    if (!pending.data) return 0;
    *type = pending_type;
    unsigned prefix = pending_type ? 8 : 0;
    *size = prefix + 4 + pending.size;
    assert(*size <= capacity);
    if (prefix) write_le(bytes,pending_room,8);
    write_le((uint8_t*)bytes+prefix,pending.size,4);
    memcpy((uint8_t*)bytes+prefix+4,pending.data,pending.size);
    pending.data = NULL;
    return 1;
}

static void notice_case(unsigned type, unsigned code, const uint8_t* wire, size_t n)
{
    EventData old = {.bytes=calloc(1,REPLY_CAP)};
    PbView addr = {0};
    assert(old.bytes && legacy_notice(&old,type,(PbView){wire,n},&addr));
    MatchingEvent e = {0};
    pending_type = type;
    pending_room = context.room;
    pending = (PbView){wire,n};
    assert(room_notification(&e) && e.room == pending_room && e.event == code && e.key);
    Request* req = NULL;
    for (unsigned i=0; i<MAX_REQUESTS; ++i)
        if (requests[i].used && requests[i].event.key == e.key) req = &requests[i];
    assert(req && old.size == e.size && old.count == req->data.count);
    assert(!memcmp(old.bytes,req->data.bytes,old.size));
    assert(!memcmp(old.pointers,req->data.pointers,old.count*sizeof(uint32_t)));
    if (type == 2) {
        assert(!context.room && req->data.bytes[0]==3 && PPU_LW(req->data.bytes,4)==(uint32_t)-12);
    } else if (type == 1) assert(!cached_member(17));
    else assert(cached_member(17) && cached_member(17)->length == 3);
    clear_request(req);
    free(old.bytes);
}

void compare_members(void)
{
    member_request_case(GET_MEMBER,get_member_request,sizeof(get_member_request));
    member_request_case(SET_MEMBER,set_member_request,sizeof(set_member_request));
    member_request_case(SET_USER,set_user_request,sizeof(set_user_request));
    member_reply_case(GET_MEMBER,member_response,sizeof(member_response));
    member_reply_case(EXTERNAL_MEMBERS,external_members_response,sizeof(external_members_response));
    member_reply_case(EXTERNAL_MEMBERS,external_members_response,0);
    context.room_callback = 1;
    context.room = 123;
    solo_sortie = 1;
    MatchingEvent e = {0};
    pending_type = 0;
    pending = (PbView){notice_join,sizeof(notice_join)};
    assert(!room_notification(&e) && solo_sortie);
    pending_type = 2;
    pending_room = 124;
    pending = (PbView){notice_destroy,sizeof(notice_destroy)};
    assert(!room_notification(&e) && context.room == 123 && solo_sortie);
    pending_room = 123;
    const uint8_t invalid[] = {26,2,16,17};
    pending = (PbView){invalid,sizeof(invalid)};
    assert(!room_notification(&e) && context.room == 123 && solo_sortie);
    context.room = UINT64_C(0x100000002);
    notice_case(0,0x1101,notice_join,sizeof(notice_join));
    assert(!solo_sortie);
    notice_case(3,0x1106,notice_room,sizeof(notice_room));
    notice_case(4,0x1107,notice_member,sizeof(notice_member));
    notice_case(1,0x1102,notice_leave,sizeof(notice_leave));
    notice_case(2,0x1104,notice_destroy,sizeof(notice_destroy));
    puts("PASS member queries, user attributes, five callbacks and stale notification rejection");
}
