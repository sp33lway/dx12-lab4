cmake_minimum_required(VERSION 3.20)
project(dx12-lab4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "DirectX 12 builds only on Windows")
endif()

file(GLOB COMMON_SOURCES CONFIGURE_DEPENDS
    src/Common/*.cpp
    src/Common/*.h)

add_executable(${PROJECT_NAME} WIN32
    src/BoxApp.cpp
    ${COMMON_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE src src/Common)
target_compile_definitions(${PROJECT_NAME} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(${PROJECT_NAME} PRIVATE d3d12 dxgi d3dcompiler dxguid)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W3 /MP /utf-8)
endif()

# Shaders are compiled at runtime from "Shaders/...", so copy them next to the exe
# and run the program from there.
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/Shaders $<TARGET_FILE_DIR:${PROJECT_NAME}>/Shaders)

set_target_properties(${PROJECT_NAME} PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY $<TARGET_FILE_DIR:${PROJECT_NAME}>)
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${PROJECT_NAME})
