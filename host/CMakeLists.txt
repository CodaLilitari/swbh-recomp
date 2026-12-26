cmake_minimum_required(VERSION 3.20)
project(swbh_host C ASM_MASM)

# Build (from a VS x64 prompt), with the lift output outside any checkout:
#   cmake -S host -B <builddir> -DPCRECOMP=<pcrecomp checkout> -DGEN_DIR=<lift_game --out>/gen
#   cmake --build <builddir> -j2

set(PCRECOMP "${CMAKE_CURRENT_SOURCE_DIR}/../../pcrecomp" CACHE PATH "pcrecomp checkout (x64-incremental)")
set(GEN_DIR "" CACHE PATH "directory generate64 wrote (recomp_funcs_*.c)")
if(NOT GEN_DIR)
  message(FATAL_ERROR "set -DGEN_DIR=<lift output>/gen (see tools/lift_game.py)")
endif()
set(RT "${PCRECOMP}/runtime/recomp64_cpu")

include("${PCRECOMP}/cmake/pcrecomp_gen.cmake")

add_executable(swbh-host host.c bridge.asm "${RT}/eh64.c")
target_include_directories(swbh-host PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${GEN_DIR}" "${RT}")
target_compile_definitions(swbh-host PRIVATE ES3_GUEST_TLS_VECTOR)   # guest TLS, cpu64.h
target_compile_features(swbh-host PRIVATE c_std_17)

# A standalone translation must not fall back to the Steam installation.
# Bind the executable at configure time, with no change to the retail API.
option(SWBH_STANDALONE "Require a completed standalone translation" OFF)
get_filename_component(LIFT_ROOT "${GEN_DIR}/.." ABSOLUTE)
set(RECEIPT "${LIFT_ROOT}/lift-receipt.json")
if(EXISTS "${RECEIPT}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${RECEIPT}")
  file(READ "${RECEIPT}" RECEIPT_JSON)
  string(JSON IS_STANDALONE GET "${RECEIPT_JSON}" standalone)
endif()
if(SWBH_STANDALONE AND NOT IS_STANDALONE)
  message(FATAL_ERROR "A completed lift_game.py --standalone translation is required")
endif()
if(IS_STANDALONE)
  string(JSON INPUT_HASH GET "${RECEIPT_JSON}" exe_sha256)
  string(LENGTH "${INPUT_HASH}" HASH_LENGTH)
  if(NOT HASH_LENGTH EQUAL 64 OR NOT INPUT_HASH MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Invalid source digest in standalone receipt")
  endif()
  target_compile_definitions(swbh-host PRIVATE SWBH_STANDALONE_SHA256="${INPUT_HASH}")
  target_link_libraries(swbh-host PRIVATE bcrypt)
endif()
# The guest image must be reservable at 0x140000000: keep the host out of it,
# and give dispatch recursion a deep host stack.
target_link_options(swbh-host PRIVATE /BASE:0x180000000 /DYNAMICBASE:NO /STACK:67108864)
pcrecomp_gen_sources(swbh-host DIR "${GEN_DIR}"
                     OPTIONS "/FI${CMAKE_CURRENT_SOURCE_DIR}/host_todo.h")

# Synthetic bridge regression: six Win64 arguments, a write through a
# pointer to a caller stack local, and the fake-return pop. Not part of the
# default host build because it needs bridge.asm without the generated code.
add_executable(check_bridge EXCLUDE_FROM_ALL check_bridge.c bridge.asm)
target_compile_features(check_bridge PRIVATE c_std_17)
enable_testing()
add_test(NAME bridge COMMAND check_bridge)
