# Zależności spoza vcpkg, pobierane przy konfiguracji (sprawdzane sumą SHA-256).
#
#   sherpa-onnx 2.0.3   rozpoznawanie mowy (C API), Apache-2.0, z ONNX Runtime (MIT)
#                       https://github.com/k2-fsa/sherpa-onnx
#   miniaudio 0.11.26   przechwytywanie dźwięku (WASAPI loopback, mikrofon),
#                       dekodowanie plików WAV/MP3/FLAC; public domain / MIT-0
#                       https://github.com/mackron/miniaudio
#
# Zamiast pobierania można wskazać własną instalację sherpa-onnx:
#   -DSHERPA_ONNX_ROOT=C:/sciezka/sherpa-onnx   (katalogi include/ i lib/)

include(FetchContent)

set(SHERPA_ONNX_VERSION 2.0.3)
set(SHERPA_ONNX_ROOT "" CACHE PATH "Gotowa instalacja sherpa-onnx (include/, lib/); pusta = pobierz")

if(NOT SHERPA_ONNX_ROOT)
    if(NOT WIN32)
        message(FATAL_ERROR
            "Automatyczne pobieranie sherpa-onnx jest przygotowane dla Windows x64. "
            "Na innym systemie podaj -DSHERPA_ONNX_ROOT=<katalog z include/ i lib/>.")
    endif()
    FetchContent_Declare(sherpa_onnx_prebuilt
        URL https://github.com/k2-fsa/sherpa-onnx/releases/download/v${SHERPA_ONNX_VERSION}/sherpa-onnx-v${SHERPA_ONNX_VERSION}-win-x64-shared-MD-Release-no-tts.tar.bz2
        URL_HASH SHA256=88adaac47d3b3fe5b341634fd17f8287340d1b99e23ba1b5a57ffc0a2a38d0bc
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    # archiwum bez CMakeLists.txt: MakeAvailable tylko je rozpakowuje
    FetchContent_MakeAvailable(sherpa_onnx_prebuilt)
    set(SHERPA_ONNX_ROOT ${sherpa_onnx_prebuilt_SOURCE_DIR})
endif()

add_library(sherpa_onnx::c_api SHARED IMPORTED GLOBAL)
if(WIN32)
    set_target_properties(sherpa_onnx::c_api PROPERTIES
        IMPORTED_LOCATION ${SHERPA_ONNX_ROOT}/lib/sherpa-onnx-c-api.dll
        IMPORTED_IMPLIB   ${SHERPA_ONNX_ROOT}/lib/sherpa-onnx-c-api.lib)
    file(GLOB SHERPA_ONNX_RUNTIME_DLLS ${SHERPA_ONNX_ROOT}/lib/*.dll)
else()
    find_library(SHERPA_ONNX_C_API_LIB sherpa-onnx-c-api PATHS ${SHERPA_ONNX_ROOT}/lib REQUIRED NO_DEFAULT_PATH)
    set_target_properties(sherpa_onnx::c_api PROPERTIES IMPORTED_LOCATION ${SHERPA_ONNX_C_API_LIB})
    set(SHERPA_ONNX_RUNTIME_DLLS "")
endif()
set_target_properties(sherpa_onnx::c_api PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES ${SHERPA_ONNX_ROOT}/include)

# miniaudio: jeden plik nagłówkowy; implementacja kompilowana raz w src/miniaudio_impl.cpp
FetchContent_Declare(miniaudio_header
    URL https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/miniaudio.h
    URL_HASH SHA256=6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(miniaudio_header)
add_library(miniaudio INTERFACE)
# jako SYSTEM: ostrzeżenia z cudzego nagłówka nie zasłaniają własnych
target_include_directories(miniaudio SYSTEM INTERFACE ${miniaudio_header_SOURCE_DIR})

# Biblioteki DLL obok pliku wykonywalnego (Windows nie ma RPATH).
function(livesubs_copy_runtime target)
    if(WIN32 AND SHERPA_ONNX_RUNTIME_DLLS)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SHERPA_ONNX_RUNTIME_DLLS} $<TARGET_FILE_DIR:${target}>
            COMMAND_EXPAND_LISTS)
    endif()
endfunction()
