cmake_minimum_required(VERSION 3.20)
project(ChessAssistCore CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_library(chesscore STATIC
  Sources/CChessCore/position.cpp
  Sources/CChessCore/game.cpp
  Sources/CChessCore/chess_core.cpp
  Sources/CChessCore/maia.cpp
  Sources/CChessCore/human_engine.cpp
  Sources/CChessCore/openings.cpp
  Sources/CChessCore/uci.cpp
  Sources/CChessCore/review.cpp
  Sources/CChessCore/vision.cpp
  Sources/CChessCore/live.cpp
  Sources/CChessCore/json.cpp
  Sources/CChessCore/chess_ai.cpp)
target_include_directories(chesscore PUBLIC
  Sources/CChessCore
  Sources/CChessCore/include)
find_package(ZLIB REQUIRED)
target_link_libraries(chesscore PUBLIC ZLIB::ZLIB)
if(MSVC)
  target_compile_options(chesscore PRIVATE /W4)
else()
  target_compile_options(chesscore PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_executable(chesscore_tests Tests/CppTests/core_tests.cpp)
target_link_libraries(chesscore_tests PRIVATE chesscore)
add_test(NAME core_quick COMMAND chesscore_tests --quick)
add_test(NAME core_full COMMAND chesscore_tests)
add_executable(maia_policy_dump Tests/Tools/maia_policy_dump.cpp)
target_link_libraries(maia_policy_dump PRIVATE chesscore)
add_executable(maia_tests Tests/CppTests/maia_tests.cpp)
target_include_directories(maia_tests PRIVATE Tests/CppTests)
target_link_libraries(maia_tests PRIVATE chesscore)
add_executable(analysis_tests Tests/CppTests/analysis_tests.cpp)
target_include_directories(analysis_tests PRIVATE Tests/CppTests)
target_link_libraries(analysis_tests PRIVATE chesscore)
add_executable(vision_tests Tests/CppTests/vision_tests.cpp)
target_include_directories(vision_tests PRIVATE Tests/CppTests)
target_link_libraries(vision_tests PRIVATE chesscore)
add_executable(recognize_cli Tests/Tools/recognize_cli.cpp)
target_link_libraries(recognize_cli PRIVATE chesscore)
