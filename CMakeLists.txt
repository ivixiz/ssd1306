cmake_minimum_required(VERSION 3.20)
project(ssd1306_control LANGUAGES CXX)

add_library(ssd1306 INTERFACE)
add_library(ssd1306::ssd1306 ALIAS ssd1306)

target_include_directories(ssd1306 INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/cpp/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(ssd1306 INTERFACE cxx_std_20)
