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
