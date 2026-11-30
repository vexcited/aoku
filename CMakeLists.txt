cmake_minimum_required(VERSION 3.29)

if(APPLE AND NOT CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
  find_program(CMAKE_C_COMPILER clang
    PATHS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin NO_DEFAULT_PATH)
  set(CMAKE_OBJC_COMPILER ${CMAKE_C_COMPILER} CACHE FILEPATH "objc compiler")
endif()

# realm is c++ and the only code here that is. the libc++ of a newer llvm
# refuses it, so it is built by the system's compiler whatever the path has.
if(APPLE AND NOT CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
  set(CMAKE_CXX_COMPILER /usr/bin/c++ CACHE FILEPATH "c++ compiler")
endif()

# the archives hold llvm bitcode when optimizing across files, which only the
# tools of the same llvm read.
if(CMAKE_C_COMPILER MATCHES "/llvm/bin/clang$")
  get_filename_component(AOKU_LLVM_BIN ${CMAKE_C_COMPILER} DIRECTORY)
  set(CMAKE_AR ${AOKU_LLVM_BIN}/llvm-ar CACHE FILEPATH "archiver")
  set(CMAKE_RANLIB ${AOKU_LLVM_BIN}/llvm-ranlib CACHE FILEPATH "ranlib")
endif()

project(aoku VERSION 0.0.0 LANGUAGES C CXX)

set(AOKU_C2Y -std=gnu2y -fdefer-ts)
include(CheckCCompilerFlag)
check_c_compiler_flag(-fdefer-ts AOKU_HAS_DEFER)
if(NOT AOKU_HAS_DEFER)
  message(FATAL_ERROR
    "aoku is C2y with the defer TS, set CC to clang 22 or later")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "build type" FORCE)
endif()

# the cpu the binary is tuned for. `native` uses every feature of the machine
# that builds it, a name like apple-m1 or x86-64-v3 makes one to hand out.
set(AOKU_CPU native CACHE STRING "cpu to build for")
option(AOKU_LTO "optimize across files and libraries" ON)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
  set(AOKU_TUNE -mcpu=${AOKU_CPU})
else()
  set(AOKU_TUNE -march=${AOKU_CPU})
endif()

add_compile_options(${AOKU_TUNE})
include(FetchContent)

# the database of lazer is realm's. it is read and written with realm's own
# core, at the version lazer ships, so both can have it open at once. it is
# left out of the optimizing across files, which would redo it at every link.
set(REALM_BUILD_LIB_ONLY ON CACHE BOOL "" FORCE)
set(REALM_NO_TESTS ON CACHE BOOL "" FORCE)
set(REALM_ENABLE_GEOSPATIAL OFF CACHE BOOL "" FORCE)
set(REALM_VERSION 20.1.2 CACHE STRING "" FORCE)
# found in the sdk, whose headers would then come before those of libc++.
set(CMAKE_DISABLE_FIND_PACKAGE_Backtrace ON)
# realm would have all that links it linked by lld, which does not know how
# clang calls objective-c now.
set(HAVE_LINKER_lld OFF CACHE INTERNAL "")
set(HAVE_LINKER_gold OFF CACHE INTERNAL "")
# realm asks libc++ for no header it did not name, and misses some of its own.
add_compile_options(
  $<$<COMPILE_LANGUAGE:CXX>:-U_LIBCPP_REMOVE_TRANSITIVE_INCLUDES>)
FetchContent_Declare(realm-core
  GIT_REPOSITORY https://github.com/realm/realm-core.git GIT_TAG v20.1.2
  GIT_SHALLOW ON GIT_SUBMODULES "" EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(realm-core)

if(AOKU_LTO)
  add_compile_options(-flto=thin)
  add_link_options(-flto=thin)
endif()

# the ciko libraries, from checkouts next to this one when there are.
foreach(lib cilo cima civue ciren cirface)
  string(TOUPPER ${lib} LIB)
  get_filename_component(local
    ${CMAKE_CURRENT_SOURCE_DIR}/../ciko-${lib} ABSOLUTE)
  if(NOT FETCHCONTENT_SOURCE_DIR_${LIB} AND EXISTS ${local}/CMakeLists.txt)
    set(FETCHCONTENT_SOURCE_DIR_${LIB} ${local})
  endif()
  FetchContent_Declare(${lib}
    GIT_REPOSITORY https://code.vexcited.com/ciko/${lib}.git GIT_TAG main)
endforeach()
set(CIVUE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(cilo cima civue ciren cirface)

get_filename_component(local
  ${CMAKE_CURRENT_SOURCE_DIR}/../quarrel-rpc ABSOLUTE)
if(NOT FETCHCONTENT_SOURCE_DIR_QUARREL-RPC AND EXISTS ${local}/CMakeLists.txt)
  set(FETCHCONTENT_SOURCE_DIR_QUARREL-RPC ${local})
endif()
FetchContent_Declare(quarrel-rpc
  GIT_REPOSITORY https://code.vexcited.com/quarrel/rpc.git
  GIT_TAG main)
FetchContent_MakeAvailable(quarrel-rpc)

set(AOKU_WARNINGS -Wall -Wextra -Wpedantic -Wno-gnu-zero-variadic-macro-arguments)

# the rules: reading beatmaps and judging a play. no window, no sound.
add_library(aoku_core STATIC
  src/core/decode.c src/core/prepare.c src/core/play.c src/core/mods.c
  src/core/difficulty.c src/core/performance.c src/core/convert.c)
target_include_directories(aoku_core PUBLIC include)
target_link_libraries(aoku_core PUBLIC cilo::cilo m)
target_compile_options(aoku_core PRIVATE ${AOKU_C2Y} ${AOKU_WARNINGS})
target_compile_options(aoku_core PUBLIC ${AOKU_C2Y})

# what osu!lazer keeps of a player: where it is and the beatmaps in it.
add_library(aoku_library STATIC
  src/library/storage.c src/library/library.c src/library/replay.c)
target_include_directories(aoku_library PUBLIC src)
target_link_libraries(aoku_library PRIVATE RealmFFIStatic)

# what links realm is still linked as c, by the compiler that made the rest:
# the system's c++ cannot read what a newer llvm leaves for the link.
function(aoku_links_realm target)
  set_target_properties(${target} PROPERTIES LINKER_LANGUAGE C)
endfunction()
target_compile_options(aoku_library PRIVATE ${AOKU_C2Y} ${AOKU_WARNINGS})
target_compile_options(aoku_library PUBLIC ${AOKU_C2Y})

add_executable(aoku-map tools/map.c)
target_link_libraries(aoku-map PRIVATE aoku_core)
target_compile_options(aoku-map PRIVATE ${AOKU_WARNINGS})

add_executable(aoku-library tools/library.c)
target_link_libraries(aoku-library PRIVATE aoku_library)
aoku_links_realm(aoku-library)
target_compile_options(aoku-library PRIVATE ${AOKU_WARNINGS})

enable_testing()
foreach(name decode play mods difficulty modded performance)
  add_executable(test_${name} tests/${name}.c)
  target_link_libraries(test_${name} PRIVATE aoku_core)
  target_compile_options(test_${name} PRIVATE ${AOKU_WARNINGS})
  target_compile_definitions(test_${name} PRIVATE
    AOKU_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME ${name} COMMAND test_${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endforeach()

add_executable(test_replay tests/replay.c)
target_link_libraries(test_replay PRIVATE aoku_library)
target_compile_options(test_replay PRIVATE ${AOKU_WARNINGS})
aoku_links_realm(test_replay)
add_test(NAME replay COMMAND test_replay)
set_tests_properties(replay PROPERTIES TIMEOUT 60)

add_executable(test_export tests/export.c)
target_link_libraries(test_export PRIVATE aoku_library)
target_compile_options(test_export PRIVATE ${AOKU_WARNINGS})
aoku_links_realm(test_export)
add_test(NAME export COMMAND test_export)
set_tests_properties(export PROPERTIES TIMEOUT 60)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/game/main.c)
  add_subdirectory(src/game)
endif()
