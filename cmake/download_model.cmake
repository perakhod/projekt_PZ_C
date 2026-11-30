# Pobiera model rozpoznawania mowy do katalogu models/.
#
#   cmake -P cmake/download_model.cmake                    # FastConformer 480 ms (domyślny)
#   cmake -DMODEL=fast -P cmake/download_model.cmake       # FastConformer 80 ms (szybszy)
#   cmake -DMODEL=zipformer -P cmake/download_model.cmake  # Zipformer (mniejszy)
#   cmake -DMODEL=parakeet -P cmake/download_model.cmake   # drugie przejście (dokładniejsze zdania, ~490 MB)
#   cmake -DMODEL=parakeet-gpu -P cmake/download_model.cmake  # drugie przejście na karcie graficznej (~1,1 GB)
#
# Modele w formacie ONNX z wydań sherpa-onnx:
#   fastconformer  NVIDIA FastConformer streaming, 480 ms, int8  - CC BY 4.0
#   fast           ten sam model z wyprzedzeniem 80 ms: słowa ok. 0,24 s wcześniej - CC BY 4.0
#   zipformer      k2 Zipformer streaming en 2023-06-26          - Apache 2.0
#   parakeet       Parakeet Ultra (Moondream; dotrenowany NVIDIA Parakeet TDT 0.6B v3), int8,
#                  nie-strumieniowy, drugie przejście - CC BY 4.0
#   parakeet-v2    NVIDIA Parakeet TDT 0.6B v2, int8 (poprzedni model drugiego przejścia) - CC BY 4.0
#   parakeet-gpu   NVIDIA Parakeet TDT 0.6B v2, fp16 (drugie przejście na karcie graficznej) - CC BY 4.0

if(NOT DEFINED MODEL)
    set(MODEL fastconformer)
endif()

if(MODEL STREQUAL "fastconformer")
    set(NAME sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8)
elseif(MODEL STREQUAL "fast")
    set(NAME sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-80ms-int8)
elseif(MODEL STREQUAL "parakeet")
    set(NAME sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8)
elseif(MODEL STREQUAL "parakeet-v2")
    set(NAME sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8)
elseif(MODEL STREQUAL "parakeet-gpu")
    set(NAME sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-fp16)
elseif(MODEL STREQUAL "zipformer")
    set(NAME sherpa-onnx-streaming-zipformer-en-2023-06-26)
else()
    message(FATAL_ERROR "Nieznany model '${MODEL}' (fastconformer | fast | parakeet | parakeet-v2 | parakeet-gpu | zipformer)")
endif()

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(DEST "${ROOT}/models")
if(EXISTS "${DEST}/${NAME}/tokens.txt")
    message(STATUS "Model już jest: ${DEST}/${NAME}")
    return()
endif()

file(MAKE_DIRECTORY "${DEST}")
set(ARCHIVE "${DEST}/${NAME}.tar.bz2")
set(URL "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/${NAME}.tar.bz2")
message(STATUS "Pobieranie ${URL}")
file(DOWNLOAD "${URL}" "${ARCHIVE}" SHOW_PROGRESS STATUS st)
list(GET st 0 code)
if(NOT code EQUAL 0)
    list(GET st 1 msg)
    file(REMOVE "${ARCHIVE}")
    message(FATAL_ERROR "Pobieranie nie powiodło się: ${msg}")
endif()
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${DEST}")
file(REMOVE "${ARCHIVE}")
message(STATUS "Gotowe: ${DEST}/${NAME}")
