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
