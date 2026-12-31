// Exercise the existing Matching2 array builder and encoder directly.
#include "game_matching.c"
#include "abi.h"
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
        PbWriter old = {a, 0, sizeof(a)}, current = {b, 0, sizeof(b)};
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
    PbWriter w = {b, 0, sizeof(b)};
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
