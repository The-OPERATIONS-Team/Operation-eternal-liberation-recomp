# RPCN 34 Protobuf DLL

ACI-CN-Recomp requires this Windows x64 module for online play. The game loads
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
The old Matching2 and signaling references are compiled only into compare.exe.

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
cmake -S rpcn-protobuf -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DRPCN_PROTO_TESTS=ON
cmake --build $b --parallel 12
ctest --test-dir $b --output-on-failure
cmake --install $b --prefix Build/Release
~~~

The x86 rejection test uses Windows SysWOW64/version.dll. CTest copies test
binaries into per-case directories. Installation copies the DLL and licenses
only. Keep generated sources, import libraries and mock DLLs in the build tree.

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
Review the schema and generated code licensing before external distribution.
When updating the schema, record the new source commit, blob and RPCN version,
review the field changes and repeat the [migration tests](../Docs/RPCN_34_Protobuf_Migration.md).

## Differential probe

Use the Ninja build above and pass the absolute path of the same x64 Clang
driver used by the game. The extra CTest case is optional so MSVC-only
builders can still run the eight loader tests.

~~~powershell
$clang = (Get-Command clang.exe).Source
cmake -S rpcn-protobuf -B $b -DRPCN_PROTO_TESTS=ON "-DRPCN_TEST_CLANG=$clang"
cmake --build $b --parallel 12
ctest --test-dir $b --output-on-failure
~~~

Check that guest-compare is listed. It compiles the private P2P, Matching2 and TUS
routines directly in three C test translation units. The test loads the normal
DLL for endpoint decoding and a separate proto-oracle.dll for SetUserInfo.
The latter rebuilds known fields to exercise presence, ordering, embedded
zeros, size queries and bounded serialization. Neither the oracle nor its
export is installed. Stage 04 also checks framed replies and notifications, error paths,
and SIGN v3 command 7 on a loopback UDP socket. Stage 05A adds request and response
fixtures, checking guest room bytes and relocation offsets against the
legacy C codec. The differential probe never starts an RPCN session.

The checked-in header is generated from the same schema using prost 0.14.4.
Rust is only needed to refresh fixtures. Run from the repository root.

~~~powershell
$fixtures = "rpcn-protobuf/tests/prost/Cargo.toml"
cargo run --locked --quiet --manifest-path $fixtures --target-dir Build/Temp/prost03 |
  Set-Content -Encoding ascii Build/Temp/fixtures.h
git diff --no-index --ignore-cr-at-eol rpcn-protobuf/tests/fixtures.h Build/Temp/fixtures.h
~~~

Review differences before replacing the reference samples.


## Create and join tests

Stage 05B compares commands 14 and 15 with prost fixtures and the original C
codec, including member snapshots, host and local pointers, group labels,
attributes and peer endpoints. Field 2 carries signaling options on create
and peer addresses on join. Only join may initiate peer connections from
that field. The C path publishes the cache after guest allocation succeeds.

Use the disposable server and probe described in the migration document.
Pass password as the final argument to tests/test-p2p.py to reserve the
three remaining slots in a four-player room and join with a synthetic password.


## Room data and leave tests

Stage 05C checks the five request types against prost fixtures, including
packed room IDs, an explicit zero password slot mask, and mask omission.
The guest probe compares external and internal snapshots with the original
event bytes and relocation lists. Reading an internal snapshot does not
publish a new P2P session.

Before inviting the second client, the disposable host writes and reads
binary attributes 0x55 and 0x57 and verifies the server's 0x1106 change
notification. Both clients check the 64-bit room ID on leave.


## Members and room notifications

Stage 05D tests commands 22–24 and 62. The disposable host updates its
member attribute from 110 to 111 before the guest enters. The probe checks
the update callback, internal and external member reads, and the guest's
cached copy. SetUserInfo uses synthetic bytes in the disposable session.

The differential probe injects framed prost samples for all five room
notifications into the game dispatcher. It checks event bytes, relocation
offsets, membership and room state. A destruction event is tested this way
because the local server transfers ownership while other members remain.

## Stage 07 integration tests

The Clang test build above also creates p2p-probe.exe and tus-probe.exe.
Use a disposable RPCN 34 directory with registration enabled on 127.0.0.1
port 43133. Run sequentially. These tests create temporary accounts on the
test server and restart the server. TUS writes synthetic data and verifies
persistence in a fresh process. Set RPCN_TEST_DLL to override the default
DLL beside the probe.

~~~powershell
$lab = 'Build/Temp/rpcn34-lab'
python tests/test-rpcn-handshake.py $lab "$b/p2p-probe.exe"
python tests/test-p2p.py $lab "$b/p2p-probe.exe"
python tests/test-p2p.py $lab "$b/p2p-probe.exe" default-mesh
python tests/test-p2p.py $lab "$b/p2p-probe.exe" password
python tests/test-p2p.py $lab "$b/tus-probe.exe" tus
~~~
