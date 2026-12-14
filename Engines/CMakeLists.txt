# Builds Stockfish 18, Stockfish 19 and Rodent IV as one static library that runs
# them in-process (see bridge/). Run scripts/fetch_engines.py first.
#
#   cmake -S Engines -B build -DCA_VENDOR_DIR=<vendor> -DCA_ENGINE_ARCH=x86-64-avx2
#   iOS:  see Scripts/build_engines_ios.sh (CA_ENGINE_ARCH=arm64)
cmake_minimum_required(VERSION 3.20)
project(ChessEngines CXX)

set(CA_VENDOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor" CACHE PATH "Patched engine sources")
set(CA_ENGINE_ARCH "generic64" CACHE STRING "x86-64-avx2 | x86-64-sse41 | arm64 | arm64-dotprod | generic64")
option(CA_BUILD_ENGINE_TESTS "Build engine_tests" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Flags matching Stockfish's Makefile for each architecture.
set(SF_ARCH_DEFS IS_64BIT)
set(SF_ARCH_FLAGS "")
set(RODENT_ARCH_DEFS "")
if(CA_ENGINE_ARCH STREQUAL "x86-64-avx2")
  list(APPEND SF_ARCH_DEFS USE_POPCNT USE_AVX2 USE_SSE41 USE_SSSE3 USE_SSE2)
  set(SF_ARCH_FLAGS -mavx2 -mbmi -msse4.1 -mssse3 -msse2 -mpopcnt)
elseif(CA_ENGINE_ARCH STREQUAL "x86-64-sse41")
  list(APPEND SF_ARCH_DEFS USE_POPCNT USE_SSE41 USE_SSSE3 USE_SSE2)
  set(SF_ARCH_FLAGS -msse4.1 -mssse3 -msse2 -mpopcnt)
elseif(CA_ENGINE_ARCH STREQUAL "arm64")
  list(APPEND SF_ARCH_DEFS USE_POPCNT USE_NEON=8)
  set(RODENT_ARCH_DEFS NO_MM_POPCNT)
elseif(CA_ENGINE_ARCH STREQUAL "arm64-dotprod")
  list(APPEND SF_ARCH_DEFS USE_POPCNT USE_NEON=8 USE_NEON_DOTPROD)
  set(SF_ARCH_FLAGS -march=armv8.2-a+dotprod)
  set(RODENT_ARCH_DEFS NO_MM_POPCNT)
elseif(CA_ENGINE_ARCH STREQUAL "generic64")
  set(RODENT_ARCH_DEFS NO_MM_POPCNT)
else()
  message(FATAL_ERROR "Unknown CA_ENGINE_ARCH ${CA_ENGINE_ARCH}")
endif()

find_package(Threads REQUIRED)
set(BRIDGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/bridge")

function(add_stockfish version)
  set(src "${CA_VENDOR_DIR}/sf${version}/src")
  if(NOT EXISTS "${src}/uci.cpp")
    message(FATAL_ERROR "Missing ${src}. Run Engines/scripts/fetch_engines.py ${CA_VENDOR_DIR}")
  endif()
  file(GLOB sf_sources "${src}/*.cpp" "${src}/nnue/*.cpp" "${src}/nnue/features/*.cpp" "${src}/syzygy/*.cpp")
  set(target sf${version})
  add_library(${target} OBJECT ${sf_sources} "${BRIDGE_DIR}/sf_bridge.cpp")
  set_target_properties(${target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
  target_include_directories(${target} PRIVATE "${src}" "${BRIDGE_DIR}")
  target_compile_definitions(${target} PRIVATE
    Stockfish=Stockfish${version}
    SF_BRIDGE
    SF_BRIDGE_PREFIX=sf${version}_
    SF_MAIN=stockfish${version}_main
    NNUE_EMBEDDING_OFF
    NDEBUG
    ${SF_ARCH_DEFS})
  target_compile_options(${target} PRIVATE -include "${BRIDGE_DIR}/sf_bridge_io.h" -w ${SF_ARCH_FLAGS})
  set_source_files_properties("${src}/main.cpp" TARGET_DIRECTORY ${target}
    PROPERTIES COMPILE_DEFINITIONS "main=stockfish${version}_main")
endfunction()

add_stockfish(18)
add_stockfish(19)

set(RODENT_SRC "${CA_VENDOR_DIR}/rodent/sources/src")
file(GLOB rodent_sources "${RODENT_SRC}/*.cpp")
add_library(rodent OBJECT ${rodent_sources})
set_target_properties(rodent PROPERTIES CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(rodent PRIVATE "${RODENT_SRC}")
target_compile_definitions(rodent PRIVATE RODENT_BRIDGE NDEBUG ${RODENT_ARCH_DEFS})
target_compile_options(rodent PRIVATE -include "${BRIDGE_DIR}/rodent_bridge_io.h" -w)
if(CA_ENGINE_ARCH MATCHES "^x86-64")
  target_compile_options(rodent PRIVATE -mpopcnt -mssse3)
endif()
set_source_files_properties("${RODENT_SRC}/main.cpp" TARGET_DIRECTORY rodent
  PROPERTIES COMPILE_DEFINITIONS "main=rodent_main")

add_library(chessengines STATIC
  $<TARGET_OBJECTS:sf18>
  $<TARGET_OBJECTS:sf19>
  $<TARGET_OBJECTS:rodent>
  "${BRIDGE_DIR}/rodent_bridge.cpp"
  "${BRIDGE_DIR}/engine_registry.cpp")
set_target_properties(chessengines PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_compile_definitions(chessengines PRIVATE CA_HAVE_SF18 CA_HAVE_SF19 CA_HAVE_RODENT)
target_include_directories(chessengines PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" PRIVATE "${BRIDGE_DIR}")
target_link_libraries(chessengines PUBLIC Threads::Threads)

if(CA_BUILD_ENGINE_TESTS AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(engine_tests tests/engine_tests.cpp)
  set_target_properties(engine_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  target_link_libraries(engine_tests PRIVATE chessengines)
endif()
