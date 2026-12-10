cmake_minimum_required(VERSION 3.20)
project(RecoilPull LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static runtime so the exe needs no Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(RecoilPull WIN32 src/main.cpp src/logic.h)
target_compile_definitions(RecoilPull PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(RecoilPull PRIVATE /W4 /utf-8)
target_link_libraries(RecoilPull PRIVATE user32 gdi32 winmm comctl32 dwmapi)
