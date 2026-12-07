# Catch2 (BSL-1.0) ze źródeł: z vcpkg wymagałby pobierania MSYS2
include(FetchContent)
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.8.1
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)

add_executable(livesubs_tests
    test_auto_gain.cpp
    test_captions.cpp
    test_cli.cpp
    test_handle.cpp
    test_integration.cpp
    test_pipeline.cpp
    test_sample_queue.cpp
    test_subtitles.cpp
    test_text.cpp
    test_timecode.cpp
    test_two_pass.cpp
)
if(WIN32)
    # nazwy testów z polskimi znakami przekazywane przez ctest w argv
    target_sources(livesubs_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/utf8.manifest)
endif()
target_link_libraries(livesubs_tests PRIVATE livesubs_core livesubs_warnings Catch2::Catch2WithMain)
# katalog modelu dla testu integracyjnego (pomijany, gdy modelu nie ma)
target_compile_definitions(livesubs_tests PRIVATE
    LIVESUBS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
livesubs_copy_runtime(livesubs_tests)

# Nazwy testów tylko ASCII: ctest poznaje je z wyjścia programu testów i dekoduje
# je stroną kodową konsoli; polskie litery w konsoli z CP 866/1250 zmieniały się
# w krzaki i żaden test nie pasował do własnej nazwy (polski opis: komentarz nad testem).
catch_discover_tests(livesubs_tests DISCOVERY_MODE PRE_TEST)
