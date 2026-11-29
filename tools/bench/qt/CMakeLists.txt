# SPDX-License-Identifier: MIT
# Standalone build of both Qt Quick reference apps. Not part of the Tessera build.
#   cmake -S tools/bench/qt -B build/bench-qt -DCMAKE_PREFIX_PATH=C:/Qt-spike/6.8.3/msvc2022_64
cmake_minimum_required(VERSION 3.21)
project(tessera_bench_qt LANGUAGES CXX)

add_subdirectory(hello)
add_subdirectory(list1000)
