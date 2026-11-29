# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.21)
project(tessera_bench_qt_list1000 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Quick)
qt_standard_project_setup()

qt_add_executable(qt_list1000 main.cpp)
qt_add_resources(qt_list1000 "qml" PREFIX "/" FILES Main.qml)
target_include_directories(qt_list1000 PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common)
target_link_libraries(qt_list1000 PRIVATE Qt6::Quick)
