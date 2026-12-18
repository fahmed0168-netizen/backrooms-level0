cmake_minimum_required(VERSION 3.16)
project(BackroomsLevel0 CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(BACKROOMS_HEADLESS "Build the offscreen verification harness instead of the windowed game" OFF)

set(THIRD ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Core/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Renderer/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Graphics/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/World/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Physics/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Player/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/UI/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Audio/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Game/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp
)

if(BACKROOMS_HEADLESS)
    list(REMOVE_ITEM SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/Core/GLFWPlatform.cpp)
else()
    list(REMOVE_ITEM SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/Core/HeadlessPlatform.cpp)
endif()

# Font is embedded at build time so the exe never depends on a loose asset file.
set(FONT_SRC ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Lato-Regular.ttf)
set(FONT_CPP ${CMAKE_CURRENT_BINARY_DIR}/EmbeddedFont.cpp)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_custom_command(
        OUTPUT ${FONT_CPP}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed.py ${FONT_SRC} ${FONT_CPP} kEmbeddedFont
        DEPENDS ${FONT_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed.py
        COMMENT "Embedding UI font")
    list(APPEND SOURCES ${FONT_CPP})
else()
    message(FATAL_ERROR "Python3 is needed once at build time to embed the UI font")
endif()

add_executable(Backrooms ${SOURCES})

target_include_directories(Backrooms PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${THIRD}
    ${THIRD}/glm
    ${THIRD}/stb)

if(NOT WIN32)
    target_link_libraries(Backrooms PRIVATE dl)
endif()

target_compile_definitions(Backrooms PRIVATE BACKROOMS_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")

if(WIN32)
    target_include_directories(Backrooms PRIVATE ${THIRD}/glfw_include)
    target_link_directories(Backrooms PRIVATE ${THIRD}/glfw_include)
    target_link_libraries(Backrooms PRIVATE glfw3 opengl32 gdi32 user32 shell32 winmm)
    target_link_options(Backrooms PRIVATE -mwindows -static-libgcc -static-libstdc++)
    set_target_properties(Backrooms PROPERTIES OUTPUT_NAME "BACKROOMS")
else()
    target_link_libraries(Backrooms PRIVATE dl pthread)
    set_target_properties(Backrooms PROPERTIES OUTPUT_NAME "backrooms")
endif()
