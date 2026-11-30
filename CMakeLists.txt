cmake_minimum_required(VERSION 3.25)

project(LiveSubs
    VERSION 0.1.0
    DESCRIPTION "Napisy na żywo z dźwięku odtwarzanego na komputerze (rozpoznawanie mowy offline)"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LIVESUBS_BUILD_TESTS "Buduj testy jednostkowe (Catch2)" ON)

# ── zależności ──────────────────────────────────────────────────────────────
# sherpa-onnx (rozpoznawanie mowy) i miniaudio (dźwięk): cmake/Dependencies.cmake
# Boost i Catch2: menedżer pakietów vcpkg (vcpkg.json)
include(cmake/Dependencies.cmake)
find_package(boost_program_options CONFIG REQUIRED)
find_package(boost_lockfree CONFIG REQUIRED)

# ── wspólne ustawienia kompilatora ──────────────────────────────────────────
add_library(livesubs_warnings INTERFACE)
if(MSVC)
    target_compile_options(livesubs_warnings INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
    target_compile_definitions(livesubs_warnings INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(livesubs_warnings INTERFACE -Wall -Wextra -Wpedantic -Wconversion)
endif()

# ── biblioteka z logiką programu (używana też przez testy) ─────────────────
configure_file(src/version.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.hpp @ONLY)

add_library(livesubs_core STATIC
    src/audio.cpp
    src/captions.cpp
    src/cli.cpp
    src/miniaudio_impl.cpp
    src/recognizer.cpp
    src/refiner.cpp
    src/subtitles.cpp
    src/terminal.cpp
    src/text.cpp
    src/timecode.cpp
)
if(WIN32)
    target_sources(livesubs_core PRIVATE src/overlay_win32.cpp)
    target_link_libraries(livesubs_core PRIVATE d2d1 dwrite)
else()
    target_sources(livesubs_core PRIVATE src/overlay_none.cpp)
endif()
target_include_directories(livesubs_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(livesubs_core
    PUBLIC  Boost::program_options Boost::lockfree sherpa_onnx::c_api
    PRIVATE miniaudio livesubs_warnings)

# ── program ─────────────────────────────────────────────────────────────────
add_executable(livesubs src/main.cpp)
if(WIN32)
    target_sources(livesubs PRIVATE src/utf8.manifest)
endif()
target_link_libraries(livesubs PRIVATE livesubs_core livesubs_warnings)
livesubs_copy_runtime(livesubs)

# ── wersja okienkowa (Windows): Dear ImGui + Direct3D 11 ────────────────────
if(WIN32)
    # Dear ImGui (MIT), https://github.com/ocornut/imgui
    FetchContent_Declare(imgui
        URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9b.tar.gz
        URL_HASH SHA256=21d8a0a565e85dce943e375db00812c2f3f0ab21f3f0f7964e364a63422d7f99
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(imgui)
    add_library(imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
        ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
    target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_link_libraries(imgui PUBLIC d3d11 dxgi d3dcompiler)

    add_executable(livesubs-gui WIN32
        src/gui/app.cpp
        src/gui/dialogs.cpp
        src/gui/engine.cpp
        src/gui/gui_main.cpp
        src/utf8.manifest)
    target_link_libraries(livesubs-gui PRIVATE livesubs_core imgui livesubs_warnings ole32 shell32)
    target_compile_definitions(livesubs-gui PRIVATE UNICODE _UNICODE)  # wersje „W” makr Windows (IDC_ARROW…)
    livesubs_copy_runtime(livesubs-gui)
    install(TARGETS livesubs-gui RUNTIME DESTINATION bin)
endif()

install(TARGETS livesubs RUNTIME DESTINATION bin)
install(FILES ${SHERPA_ONNX_RUNTIME_DLLS} DESTINATION bin)

# ── testy ───────────────────────────────────────────────────────────────────
if(LIVESUBS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
