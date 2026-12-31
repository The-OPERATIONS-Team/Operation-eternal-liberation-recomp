# RPCN 34 Protobuf DLL

The game requires this Windows x64 module for online play. The game loads
ABI 7 before the RPCN worker starts. The DLL handles command 27 replies,
notification 12, the Protobuf messages for Matching2 commands 14–24,
the command 62 reply, room notifications 0–4 and TUS commands 38, 39, 42, 45 and 46. C handles framing,
fixed-format fields, the leave result, status-only replies and transaction storage.
Deploy game.exe and rpcn-protobuf.dll together. No configuration changes
are needed.

With an RPCN host configured, a missing or incompatible DLL automatically
selects offline mode for the session. The loader logs the reason once.
No RPCN worker starts and the configured HTTP server and cloud saves stay
inactive. The game keeps config.ini unchanged. Restore the DLL and restart
to use RPCN. Network and authentication errors still follow normal handling.
The game has no fallback Protobuf codec.

Matching request buffers belong to the caller. Each result sink runs
synchronously and must copy all required room data before returning. The
game owns the big-endian event storage and guest pointer relocation table.

## Build

Run from the repository root in an x64 MSVC developer shell with CMake 3.28+,
Ninja and protoc 35.0 on PATH. Only this subproject needs the Protobuf tools.
The first configure downloads SHA-256 pinned Protobuf v35.0 and Abseil
20250512.1 archives. For offline builds set FETCHCONTENT_SOURCE_DIR_PROTOBUF
and FETCHCONTENT_SOURCE_DIR_ABSL as CMake cache entries pointing to the
matching extracted sources.

~~~powershell
$b = "Build/Temp/rpcn-protobuf/build"
cmake -S rpcn-protobuf -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
cmake --build $b --parallel 12
cmake --install $b --prefix Build/Release
~~~

Installation copies the DLL and licenses only.

The shared header is [gen/rpcn_proto.h](../gen/rpcn_proto.h). The only export
is rpcn_proto_get_api. The caller owns input and output and the DLL owns the
immutable API table for the process lifetime. Restart after replacing the DLL.
Passing an unsupported ABI returns NULL. RPCN wire versions are independent of
the ABI version.

## Schema provenance

[Original schema](https://github.com/windofxy/ACI-CN-RPCN/blob/5a99b9e8070da61df2a4361b4fdf2f2f9c4ab28f/src/server/stream_extractor/np2_structs.proto)
from ACI-CN-RPCN commit 5a99b9e8070da61df2a4361b4fdf2f2f9c4ab28f.
Git blob fcb5c7304ea9693e5d911daf14cf0e8f3af81d06 is unchanged.
The server repository's AGPL-3.0 license is preserved in [proto/LICENSE](proto/LICENSE).
When updating the schema, record the new source commit, blob and RPCN version,
and review the field changes.
