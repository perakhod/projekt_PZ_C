# Gotowa paczka do pobrania (bez Visual Studio): program, biblioteki DLL,
# biblioteka uruchomieniowa C++ (VC++), skrypt pobierania modeli, licencje.
#
#   cmake -DVARIANT=release -DREDIST=<VCToolsRedistDir> -P cmake/package.cmake
#   (zwykle przez package.bat, który znajduje Visual Studio)
#
# Wynik: dist/LiveSubs-<wersja>-win-x64.zip
#
# Potrzebne biblioteki DLL ustala CMake z tabel importów programów
# (file(GET_RUNTIME_DEPENDENCIES), narzędzie dumpbin), więc do paczki trafia
# dokładnie to, czego programy używają (onnxruntime_providers_shared.dll ONNX
# Runtime wczytuje sam, więc jest dodawana jawnie).

cmake_minimum_required(VERSION 3.25)
if(NOT DEFINED VARIANT)
    set(VARIANT release)
endif()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# Modele w osobnym zip (VARIANT=models): wydania sherpa-onnx są w
# .tar.bz2, a tar wbudowany w Windows nie rozpakowuje bzip2 (bez zewnętrznego
# programu bzip2) – zip rozpakowuje. Nazwy bez wersji: pobierz_modele.bat bierze
# je z releases/latest. Licencja modeli (CC BY 4.0) pozwala je rozpowszechniać
# z podaniem autorów (plik LICENCJE_MODELI.txt w paczce).
if(VARIANT MATCHES "^models")
    set(NAME LiveSubs-models)
    set(DIRS sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8
             sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8)
    set(STAGE "${ROOT}/dist/stage-${NAME}")
    file(REMOVE_RECURSE "${STAGE}" "${ROOT}/dist/${NAME}.zip")
    foreach(d IN LISTS DIRS)
        if(NOT EXISTS "${ROOT}/models/${d}/tokens.txt")
            message(FATAL_ERROR "brak modelu models/${d} (cmake/download_model.cmake)")
        endif()
        file(COPY "${ROOT}/models/${d}" DESTINATION "${STAGE}/models")
    endforeach()
    file(COPY "${ROOT}/packaging/LICENCJE_MODELI.txt" DESTINATION "${STAGE}/models")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${ROOT}/dist/${NAME}.zip" --format=zip models
                    WORKING_DIRECTORY "${STAGE}" RESULT_VARIABLE rc)
    file(REMOVE_RECURSE "${STAGE}")
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "nie udało się utworzyć ${NAME}.zip")
    endif()
    file(SIZE "${ROOT}/dist/${NAME}.zip" size)
    math(EXPR mb "${size} / 1048576")
    message(STATUS "Gotowe: dist/${NAME}.zip (${mb} MB)")
    return()
endif()
set(BIN "${ROOT}/build/${VARIANT}")
if(NOT EXISTS "${BIN}/livesubs-gui.exe" OR NOT EXISTS "${BIN}/livesubs.exe")
    message(FATAL_ERROR "Brak programów w ${BIN}: najpierw build.bat")
endif()

file(READ "${ROOT}/CMakeLists.txt" lists)
string(REGEX MATCH "VERSION ([0-9]+\\.[0-9]+\\.[0-9]+)" _ "${lists}")
set(VER "${CMAKE_MATCH_1}")
set(NAME "LiveSubs-${VER}-win-x64")
# składane w folderze tymczasowym: program uruchomiony z rozpakowanej paczki w dist\ nie blokuje
set(STAGE "${ROOT}/dist/stage-${NAME}")
set(OUT "${STAGE}/${NAME}")
file(REMOVE_RECURSE "${STAGE}" "${ROOT}/dist/${NAME}.zip")
file(MAKE_DIRECTORY "${OUT}/licencje")

# programy i biblioteki, których używają (bez bibliotek systemu Windows)
set(EXES "${BIN}/livesubs.exe" "${BIN}/livesubs-gui.exe")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${EXES}
    DIRECTORIES "${BIN}"
    RESOLVED_DEPENDENCIES_VAR deps
    UNRESOLVED_DEPENDENCIES_VAR missing
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    POST_EXCLUDE_REGEXES "[Ss]ystem32" "[Ww]in[Ss]x[Ss]")
set(copied "")
foreach(f IN LISTS EXES deps)
    file(COPY "${f}" DESTINATION "${OUT}")
    get_filename_component(n "${f}" NAME)
    list(APPEND copied "${n}")
endforeach()
# wczytywane w trakcie działania, nie z tabeli importów
foreach(extra onnxruntime_providers_shared.dll)
    if(EXISTS "${BIN}/${extra}" AND NOT extra IN_LIST copied)
        file(COPY "${BIN}/${extra}" DESTINATION "${OUT}")
        list(APPEND copied "${extra}")
    endif()
endforeach()

# biblioteka uruchomieniowa C++ obok programu (komputer bez Visual C++ Redistributable)
if(DEFINED REDIST AND EXISTS "${REDIST}")
    file(GLOB crt "${REDIST}/x64/Microsoft.VC*.CRT/*.dll")
    foreach(f IN LISTS crt)
        file(COPY "${f}" DESTINATION "${OUT}")
    endforeach()
    list(LENGTH crt ncrt)
    message(STATUS "VC++ runtime: ${ncrt} plików")
else()
    message(WARNING "Bez REDIST: paczka wymaga zainstalowanego Visual C++ Redistributable")
endif()

# dokumentacja, licencje, pobieranie modeli
file(COPY "${ROOT}/packaging/pobierz_modele.bat" DESTINATION "${OUT}")
file(COPY "${ROOT}/README.md" DESTINATION "${OUT}")
file(GLOB lic "${ROOT}/packaging/licenses/*.txt")
file(COPY ${lic} DESTINATION "${OUT}/licencje")
if(EXISTS "${ROOT}/LICENSE")
    file(COPY "${ROOT}/LICENSE" DESTINATION "${OUT}")
endif()
set(VERSION "${VER}")
configure_file("${ROOT}/packaging/CZYTAJ.txt.in" "${OUT}/CZYTAJ.txt" @ONLY)

execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${ROOT}/dist/${NAME}.zip" --format=zip "${NAME}"
                WORKING_DIRECTORY "${STAGE}" RESULT_VARIABLE rc)
file(REMOVE_RECURSE "${STAGE}")
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "nie udało się utworzyć ${NAME}.zip")
endif()
file(SIZE "${ROOT}/dist/${NAME}.zip" size)
math(EXPR mb "${size} / 1048576")
message(STATUS "Gotowe: dist/${NAME}.zip (${mb} MB): ${copied}")
