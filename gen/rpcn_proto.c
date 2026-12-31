#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "rpcn_proto.h"

static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
static const RpcnProtoApi* api;

static BOOL CALLBACK load_module(PINIT_ONCE init, PVOID param, PVOID* context)
{
    (void)init;
    (void)param;
    (void)context;
    static WCHAR path[32768];
    DWORD n = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    WCHAR* name = n && n < ARRAYSIZE(path) ? wcsrchr(path, L'\\') : NULL;
    if (!name || wcscpy_s(name + 1, ARRAYSIZE(path) - (name + 1 - path),
                          L"rpcn-protobuf.dll")) {
        fprintf(stderr, "[RPCN] Invalid DLL path, using offline mode.\n");
        return TRUE;
    }
    HMODULE mod = LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                                           LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) {
        DWORD error = GetLastError();
        fprintf(stderr, "[RPCN] rpcn-protobuf.dll unavailable (Win32 %lu), using offline mode.\n", error);
        return TRUE;
    }
    RpcnProtoGetApi get_api = (RpcnProtoGetApi)GetProcAddress(mod, RPCN_PROTO_ENTRY);
    const RpcnProtoApi* table = get_api ? get_api(RPCN_PROTO_ABI) : NULL;
    const char* reason = NULL;
    if (!get_api) reason = "missing export";
    else if (!table || table->abi_version != RPCN_PROTO_ABI) reason = "ABI mismatch";
    else if (table->struct_size < sizeof(*table)) reason = "short API table";
    else if (!table->decode_endpoint || !table->decode_helper) reason = "missing decoder";
    else if (!table->encode_search || !table->decode_search) reason = "missing search codec";
    else if (!table->encode_enter || !table->decode_enter) reason = "missing create/join codec";
    else if (!table->encode_room || !table->decode_external || !table->decode_internal)
        reason = "missing room data codec";
    else if (!table->decode_members || !table->decode_notice) reason = "missing member or notification codec";
    else if (!table->encode_tus || !table->decode_tus) reason = "missing TUS codec";
    if (reason) {
        fprintf(stderr, "[RPCN] rpcn-protobuf.dll rejected (%s), using offline mode.\n", reason);
        FreeLibrary(mod);
    } else {
        /* Retain the module for the lifetime of all RPCN workers and callbacks. */
        api = table;
        fprintf(stderr, "[RPCN] Protobuf DLL ABI %u loaded. Signaling, Matching2 and TUS via Protobuf.\n", RPCN_PROTO_ABI);
    }
    return TRUE;
}

const RpcnProtoApi* rpcn_proto_load(void)
{
    InitOnceExecuteOnce(&once, load_module, NULL, NULL);
    return api;
}
