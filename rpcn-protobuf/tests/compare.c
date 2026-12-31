// Compile the actual private decoder and PS3 writer without adding game exports.
#include "game_p2p.c"
#include "abi.h"
#include "fixtures.h"
#include <assert.h>

void compare_attributes(RoundTrip round_trip);

static void check_endpoint(const uint8_t* bytes, uint32_t size, uint16_t expected)
{
    const RpcnProtoApi* api = rpcn_proto_load();
    PeerInfo old = {0}, current = {0};
    RpcnProtoEndpoint ep = {{9,8,7,6}, 123};
    RpcnProtoEndpoint before = ep;
    assert(api && api == rpcn_proto_load());
    assert(read_endpoint(&old, (PbView){bytes, size}) == !!expected);
    assert(api->decode_endpoint(bytes, size, &ep) == !!expected);
    if (!expected) {
        assert(!memcmp(&before, &ep, sizeof(ep)));
        return;
    }
    memcpy(&current.ip, ep.ip, 4);
    current.port = ep.port;
    assert(ep.port == expected && !memcmp(ep.ip, addr_ok + 2, 4));
    for (unsigned len = 24; len <= 28; len += 4) {
        uint8_t a[40] = {0}, b[40] = {0};
        PPU_STW(a, 4, len);
        PPU_STW(b, 4, len);
        assert(!net_info(a, sizeof(a), 4, &old));
        assert(!net_info(b, sizeof(b), 4, &current));
        assert(!memcmp(a, b, sizeof(a)));
        assert(!memcmp(b + 8, ep.ip, 4) && !memcmp(b + 12, ep.ip, 4));
        if (len == 28) assert(b[28] == (expected >> 8) && b[29] == (expected & 255));
    }
}

static DWORD WINAPI worker(void* param)
{
    WaitForSingleObject((HANDLE)param, INFINITE);
    for (int i = 0; i < 1000; ++i)
        check_endpoint(addr_ok, sizeof(addr_ok), 3658);
    return 0;
}

int wmain(int argc, wchar_t** argv)
{
    assert(argc == 2);
    HANDLE start = CreateEventW(NULL, TRUE, FALSE, NULL), threads[8];
    assert(start);
    for (int i = 0; i < 8; ++i) {
        threads[i] = CreateThread(NULL, 0, worker, start, 0, NULL);
        assert(threads[i]);
    }
    assert(SetEvent(start));
    assert(WaitForMultipleObjects(8, threads, TRUE, 30000) == WAIT_OBJECT_0);
    for (int i = 0; i < 8; ++i) CloseHandle(threads[i]);
    CloseHandle(start);
    // Reverse the field order and cover every representable guest port.
    for (uint32_t port = 0; port <= UINT16_MAX; ++port) {
        uint8_t wire[16];
        PbWriter w = {wire, 0, sizeof(wire)};
        pb_wrapped(&w, 2, port);
        pb_bytes(&w, 1, addr_ok + 2, 4);
        assert(!w.error);
        check_endpoint(wire, (uint32_t)w.size, (uint16_t)port);
    }
    check_endpoint(addr_max, sizeof(addr_max), 65535);
    check_endpoint(addr_zero, sizeof(addr_zero), 0);
    check_endpoint(addr_missing, sizeof(addr_missing), 0);
    check_endpoint(addr_large, sizeof(addr_large), 0);
    for (unsigned i = 0; i < sizeof(addr_ok); ++i) check_endpoint(addr_ok, i, 0);
    const uint8_t overflow[] = {10,4,127,0,0,1,18,6,8,0x81,0x80,0x80,0x80,0x10};
    check_endpoint(overflow, sizeof(overflow), 0);
    const uint8_t bad_ip[] = {10,3,127,0,1,18,3,8,0xca,0x1c};
    check_endpoint(bad_ip, sizeof(bad_ip), 0);
    uint8_t extra[sizeof(addr_ok) + 2] = {0};
    memcpy(extra, addr_ok, sizeof(addr_ok));
    extra[sizeof(addr_ok)] = 0x78;
    check_endpoint(extra, sizeof(extra), 3658);
    extra[sizeof(addr_ok)] = 18; // Empty final port wrapper.
    check_endpoint(extra, sizeof(extra), 0);
    extra[sizeof(addr_ok)] = 0x78;
    extra[2] = 0;
    check_endpoint(extra, sizeof(extra), 0);
    extra[2] = 224;
    check_endpoint(extra, sizeof(extra), 0);
    uint8_t oversized[65537] = {0};
    // A valid unknown bytes field fills the rest without malformed padding.
    PbWriter large = {oversized, 0, sizeof(oversized)};
    pb_raw(&large, addr_ok, sizeof(addr_ok));
    pb_varint(&large, 122);
    pb_varint(&large, sizeof(oversized) - 15);
    assert(large.size == 15);
    PeerInfo old = {0};
    assert(read_endpoint(&old, (PbView){oversized, sizeof(oversized)}));
    RpcnProtoEndpoint out;
    assert(!rpcn_proto_load()->decode_endpoint(oversized, sizeof(oversized), &out));
    puts("PASS endpoint, guest net info, concurrent initialization and 8000 decodes");

    for (int i = 0; i < 3; ++i) {
        HMODULE dll = LoadLibraryExW(argv[1], NULL, LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
        assert(dll);
        RoundTrip fn = (RoundTrip)GetProcAddress(dll, "round_trip");
        assert(fn);
        compare_attributes(fn);
        assert(FreeLibrary(dll));
    }
    puts("PASS binary attributes, presence, bounds and 3 oracle load/unload cycles");
    return 0;
}
