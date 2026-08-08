cmake_minimum_required(VERSION 3.21)
project(appinstall VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Gui)

add_executable(appinstall
    src/main.cpp
)

target_link_libraries(appinstall PRIVATE Qt6::Widgets Qt6::Gui)

target_compile_options(appinstall PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS appinstall RUNTIME DESTINATION bin)
