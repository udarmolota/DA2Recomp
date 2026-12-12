# xexdump: decrypts and decompresses default.xex into ../../dump/<variant>/ (image.bin, info.txt)
# for the finder scripts. Built against this checkout's XenonRecomp submodule (patched or not:
# only XenonUtils is used), with the same toolchain as XenonRecomp (cmake/clang-cl-xwin.cmake).
cmake_minimum_required(VERSION 3.20)
project(da2_xexdump)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

set(XENONRECOMP_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../XenonRecomp" CACHE PATH "XenonRecomp sources")
add_subdirectory(${XENONRECOMP_SOURCE} xenonrecomp)

add_executable(xexdump main.cpp)
target_compile_definitions(xexdump PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_features(xexdump PRIVATE cxx_std_20)
target_link_libraries(xexdump PRIVATE XenonUtils)
