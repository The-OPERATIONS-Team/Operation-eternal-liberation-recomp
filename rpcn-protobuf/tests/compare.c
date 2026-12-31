// Compile the actual private decoder and PS3 writer without adding game exports.
#include "game_p2p.c"
#include "abi.h"
typedef struct { const uint8_t* data; size_t size; } ByteView;
#include "wire_reference.h"
static int legacy_endpoint(PeerInfo* info, PbView msg)
{
    PbField f[3];
    if (!pb_record(msg, f, 3) || f[1].bytes.size != 4) return 0;
    const uint8_t* ip = f[1].bytes.data;
    uint64_t port = pb_unwrap(f[2]);
    if (!ip[0] || ip[0] >= 224 || !port || port > UINT16_MAX) return 0;
    memcpy(&info->ip, ip, 4);
    info->port = (uint16_t)port;
    return 1;
}
#include "fixtures.h"
#include <assert.h>

void compare_attributes(RoundTrip round_trip);
void compare_search(void);
void compare_enter(void);
void compare_room_data(void);
void compare_members(void);
void compare_tus(void);

static void check_endpoint(const uint8_t* bytes, uint32_t size, uint16_t expected)
{
    const RpcnProtoApi* api = rpcn_proto_load();
    PeerInfo old = {0}, current = {0};
    RpcnProtoEndpoint ep = {{9,8,7,6}, 123};
    RpcnProtoEndpoint before = ep;
    assert(api && api == rpcn_proto_load());
    assert(legacy_endpoint(&old, (PbView){bytes, size}) == !!expected);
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

static void check_frames(void)
{
    const RpcnProtoApi* api = rpcn_proto_load();
    RpcnProtoEndpoint ep = {{1,2,3,4}, 123};
    RpcnProtoEndpoint before = ep;
    for (unsigned i = 0; i < sizeof(helper_ok); ++i) {
        assert(!api->decode_helper(helper_ok, i, &ep));
        assert(!memcmp(&ep, &before, sizeof(ep)));
    }
    assert(api->decode_helper(helper_ok, sizeof(helper_ok), &ep));
    assert(ep.port == 3658 && !memcmp(ep.ip, addr_ok + 2, 4));
    const uint8_t overflow[] = {18,14,10,4,127,0,0,1,18,6,8,0x81,0x80,0x80,0x80,0x10};
    assert(!api->decode_helper(overflow, sizeof(overflow), &ep));

    for (int helper = 0; helper <= 1; ++helper) {
        const uint32_t prefix = helper ? 4 : 5;
        const uint32_t cap = helper ? RPCN_NOTIFICATION_MAX : RPCN_SIGNAL_REPLY_MAX;
        uint8_t frame[RPCN_NOTIFICATION_MAX + 1] = {0};
        const uint32_t n = helper ? sizeof(helper_ok) : sizeof(addr_ok);
        memcpy(frame + prefix - 4, &n, 4);
        memcpy(frame + prefix, helper ? helper_ok : addr_ok, n);
        PeerInfo info = {.status=2, .port=33};
        for (uint32_t i = 0; i < prefix+n; ++i)
            assert(!read_endpoint(&info, frame, i, helper));
        assert(info.port == 33 && !info.ip);
        assert(read_endpoint(&info, frame, prefix+n, helper));
        assert(info.port == 3658 && info.status == 2 && !memcmp(&info.ip, addr_ok + 2, 4));
        if (!helper) {
            frame[0] = 1;
            assert(!read_endpoint(&info, frame, prefix+n, 0));
            frame[0] = 0;
        }
        for (uint32_t total = cap; total <= cap+1; ++total) {
            const uint32_t body = total - prefix;
            memcpy(frame + prefix - 4, &body, 4);
            PbWriter w = {frame, prefix+n, sizeof(frame)};
            pb_varint(&w, 122); // unknown length-delimited field
            pb_varint(&w, total - w.size - (helper ? 3 : 2));
            assert(w.size == prefix+n+(helper ? 4 : 3));
            assert(read_endpoint(&info, frame, total, helper) == (total == cap));
        }
    }

    // A duplicate address would pass the C fallback. The DLL must reject
    // the ambiguity without falling back or changing the destination.
    uint8_t dup[4 + 2*sizeof(helper_ok)] = {2*sizeof(helper_ok)};
    memcpy(dup + 4, helper_ok, sizeof(helper_ok));
    memcpy(dup + 4 + sizeof(helper_ok), helper_ok, sizeof(helper_ok));
    PeerInfo info = {.port=33};
    assert(!read_endpoint(&info, dup, sizeof(dup), 1) && info.port == 33);
}

static void check_helper_udp(void)
{
    WSADATA wsa;
    assert(!WSAStartup(MAKEWORD(2,2), &wsa));
    SOCKET receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    assert(receiver != INVALID_SOCKET && udp != INVALID_SOCKET);
    struct sockaddr_in dst = endpoint(htonl(INADDR_LOOPBACK), 0);
    int len = sizeof(dst);
    assert(!bind(receiver, (struct sockaddr*)&dst, len));
    assert(!getsockname(receiver, (struct sockaddr*)&dst, &len));
    DWORD timeout = 1000;
    assert(!setsockopt(receiver, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout)));
    uint16_t port = ntohs(dst.sin_port);
    uint8_t raw[32], frame[64] = {0};
    PbWriter addr = {raw, 0, sizeof(raw)}, w = {frame, 4, sizeof(frame)};
    pb_bytes(&addr, 1, &dst.sin_addr.s_addr, 4);
    pb_wrapped(&addr, 2, port);
    pb_bytes(&w, 1, "TestPeer", 8);
    pb_message(&w, 2, &addr);
    assert(!w.error);
    frame[0] = (uint8_t)(w.size - 4);
    signaling_helper(frame, w.size);
    uint8_t packet[128];
    assert(recv(receiver, (char*)packet, sizeof(packet), 0) == 75);
    assert(!memcmp(packet + 3, "SIGN", 4) && packet[7] == 3 && packet[27] == 7);
    assert(!memcmp(packet + 31, &dst.sin_addr.s_addr, 4));
    assert(!memcmp(packet + 35, &port, 2));
    closesocket(receiver);
    closesocket(udp);
    udp = INVALID_SOCKET;
    WSACleanup();
    puts("PASS framed lookup and helper, SIGN v3 UDP command 7");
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
    check_frames();
    compare_search();
    compare_enter();
    compare_room_data();
    compare_members();
    compare_tus();
    check_helper_udp();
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
    assert(legacy_endpoint(&old, (PbView){oversized, sizeof(oversized)}));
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
