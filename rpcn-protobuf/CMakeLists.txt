cmake_minimum_required(VERSION 3.28)
project(aci_rpcn_protobuf LANGUAGES C CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "The RPCN DLL targets Windows x64")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
find_program(RPCN_PROTOC protoc REQUIRED)
execute_process(COMMAND "${RPCN_PROTOC}" --version OUTPUT_VARIABLE version
  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(NOT version STREQUAL "libprotoc 35.0")
  message(FATAL_ERROR "Expected libprotoc 35.0, found ${version}")
endif()

include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
set(ABSL_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "" FORCE)
foreach(opt INSTALL BUILD_TESTS BUILD_PROTOC_BINARIES BUILD_LIBUPB BUILD_SHARED_LIBS WITH_ZLIB)
  set(protobuf_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(protobuf_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
FetchContent_Declare(absl EXCLUDE_FROM_ALL
  URL https://codeload.github.com/abseil/abseil-cpp/tar.gz/refs/tags/20250512.1
  URL_HASH SHA256=9b7a064305e9fd94d124ffa6cc358592eb42b5da588fb4e07d09254aa40086db)
FetchContent_Declare(protobuf EXCLUDE_FROM_ALL
  URL https://codeload.github.com/protocolbuffers/protobuf/zip/refs/tags/v35.0
  URL_HASH SHA256=62fd7713d186c7ed9a94e8db8c7f3ad1573aab2e166ed90fc145804d18dfb5bd)
FetchContent_MakeAvailable(absl protobuf)

set(schema "${CMAKE_CURRENT_SOURCE_DIR}/proto/np2_structs.proto")
add_custom_command(OUTPUT np2_structs.pb.cc np2_structs.pb.h
  COMMAND "${RPCN_PROTOC}" "--proto_path=${CMAKE_CURRENT_SOURCE_DIR}/proto"
    "--cpp_out=${CMAKE_CURRENT_BINARY_DIR}" "${schema}"
  DEPENDS "${schema}" "${RPCN_PROTOC}" VERBATIM)
add_library(rpcn-schema STATIC np2_structs.pb.cc np2_structs.pb.h)
target_include_directories(rpcn-schema PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(rpcn-schema PUBLIC protobuf::libprotobuf-lite utf8_validity)
add_library(rpcn-protobuf SHARED src/exports.cpp src/search.cpp src/enter.cpp src/tus.cpp)
# Keep ABI and generated-header dependencies even when Ninja cannot parse
# the localized /showIncludes prefix of the installed MSVC language pack.
set(abi_header "${CMAKE_CURRENT_SOURCE_DIR}/../gen/rpcn_proto.h")
set_property(SOURCE src/exports.cpp src/search.cpp src/enter.cpp src/tus.cpp APPEND PROPERTY OBJECT_DEPENDS
  "${abi_header}" "${CMAKE_CURRENT_SOURCE_DIR}/src/matching_wire.h" "${CMAKE_CURRENT_BINARY_DIR}/np2_structs.pb.h")
target_include_directories(rpcn-protobuf PRIVATE ../gen)
target_link_libraries(rpcn-protobuf PRIVATE rpcn-schema)
install(TARGETS rpcn-protobuf RUNTIME DESTINATION .)

install(FILES proto/LICENSE DESTINATION licenses/rpcn-protobuf/schema)
install(FILES "${protobuf_SOURCE_DIR}/LICENSE" DESTINATION licenses/rpcn-protobuf/protobuf)
install(FILES "${protobuf_SOURCE_DIR}/third_party/utf8_range/LICENSE" DESTINATION licenses/rpcn-protobuf/utf8_range)
install(FILES "${absl_SOURCE_DIR}/LICENSE" DESTINATION licenses/rpcn-protobuf/abseil)

option(RPCN_PROTO_TESTS "Build standalone C loader tests" OFF)
if(RPCN_PROTO_TESTS)
  enable_testing()
  add_library(proto-oracle SHARED tests/oracle.cpp)
  target_include_directories(proto-oracle PRIVATE ../gen)
  target_link_libraries(proto-oracle PRIVATE rpcn-schema)
  set_property(SOURCE tests/oracle.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${abi_header}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/abi.h" "${CMAKE_CURRENT_BINARY_DIR}/np2_structs.pb.h")
  set_property(SOURCE tests/probe.c tests/mock.c ../gen/rpcn_proto.c
    APPEND PROPERTY OBJECT_DEPENDS "${abi_header}")
  set_property(SOURCE tests/probe.c APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures.h")
  add_executable(proto-probe tests/probe.c ../gen/rpcn_proto.c)
  target_include_directories(proto-probe PRIVATE ../gen)
  function(loader_test scenario dll expected)
    add_test(NAME "${scenario}" COMMAND "${CMAKE_COMMAND}"
      "-Dprobe=$<TARGET_FILE:proto-probe>" "-Dscenario=${scenario}"
      "-Ddll=${dll}" "-Dexpected=${expected}" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.cmake")
  endfunction()
  loader_test(valid "$<TARGET_FILE:rpcn-protobuf>" "ABI 7 loaded")
  loader_test(missing "" "Win32 126")
  loader_test(x86 "$ENV{SystemRoot}/SysWOW64/version.dll" "Win32 193")
  foreach(mock NO_ENTRY WRONG_ABI SHORT_TABLE NO_DECODER NO_SEARCH)
    add_library(${mock} SHARED tests/mock.c)
    target_include_directories(${mock} PRIVATE ../gen)
    target_compile_definitions(${mock} PRIVATE ${mock})
  endforeach()
  loader_test(no-entry "$<TARGET_FILE:NO_ENTRY>" "missing export")
  loader_test(wrong-abi "$<TARGET_FILE:WRONG_ABI>" "ABI mismatch")
  loader_test(short-table "$<TARGET_FILE:SHORT_TABLE>" "short API table")
  loader_test(no-search "$<TARGET_FILE:NO_SEARCH>" "missing search codec")
  loader_test(no-decoder "$<TARGET_FILE:NO_DECODER>" "missing decoder")
  # Private game routines require the same Clang intrinsics as game.exe.
  set(RPCN_TEST_CLANG "" CACHE FILEPATH "Optional Clang driver for the guest differential probe")
  if(RPCN_TEST_CLANG)
    set(gen "${CMAKE_CURRENT_SOURCE_DIR}/../gen")
    set(probe "${CMAKE_CURRENT_BINARY_DIR}/compare.exe")
    set(common
      ${gen}/config.c ${gen}/settings.c ${gen}/rpcn_password.c ${gen}/rpcn.c ${gen}/rpcn_proto.c)
    set(sources tests/compare.c tests/attributes.c tests/tus.c ${common})
    file(GLOB headers CONFIGURE_DEPENDS "${gen}/*.h")
    add_custom_command(OUTPUT "${probe}"
      COMMAND "${RPCN_TEST_CLANG}" -std=c11 -march=x86-64-v3 -O1 -D_CRT_SECURE_NO_WARNINGS
        "-I${gen}" ${sources} -o "${probe}" -lws2_32 -lsecur32 -lcrypt32 -lbcrypt
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      DEPENDS ${sources} ${headers} tests/abi.h tests/fixtures.h tests/matching_reference.h tests/wire_reference.h
        ${gen}/game_p2p.c ${gen}/game_matching.c ${gen}/game_tus.c VERBATIM)
    foreach(kind p2p tus)
      set(integration "${CMAKE_CURRENT_BINARY_DIR}/${kind}-probe.exe")
      set(inputs ../tests/${kind}-probe.c ${common} ${gen}/game_p2p.c ${gen}/game_matching.c ${gen}/game_tus.c)
      add_custom_command(OUTPUT "${integration}"
        COMMAND "${RPCN_TEST_CLANG}" -std=c11 -march=x86-64-v3 -O1 -D_CRT_SECURE_NO_WARNINGS
          "-I${gen}" ${inputs} -o "${integration}" -lws2_32 -lsecur32 -lcrypt32 -lbcrypt
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        DEPENDS ${inputs} ${headers} VERBATIM)
      add_custom_target(${kind}-probe ALL DEPENDS "${integration}")
    endforeach()
    add_custom_target(guest-compare ALL DEPENDS "${probe}")
    add_test(NAME guest-compare COMMAND "${probe}" "$<TARGET_FILE:proto-oracle>")
  endif()
endif()
