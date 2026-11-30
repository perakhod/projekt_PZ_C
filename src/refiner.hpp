#pragma once
// Drugie przejście rozpoznawania: zakończone zdanie rozpoznawane jeszcze raz,
// w całości, dokładniejszym modelem nie-strumieniowym NVIDIA Parakeet TDT 0.6B
// v2 (CC BY 4.0). Model strumieniowy zostaje do tekstu na żywo i do wykrycia
// końca zdania; Parakeet słyszy całe zdanie naraz, więc myli się 2–3 razy
// rzadziej i wstawia interpunkcję oraz wielkie litery.
//
// Pomiar w pracy dyplomowej (WER, 300 wypowiedzi na zbiór):
//   LibriSpeech test-clean 4,8 -> 1,6 %, test-other 8,1 -> 3,0 %,
//   VoxPopuli 15,9 -> 10,1 %, AMI (zebrania) 39,6 -> 13,9 %,
//   Earnings-22 29,4 -> 10,1 %, People's Speech 34,0 -> 18,1 %.

#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <sherpa-onnx/c-api/c-api.h>

#include "recognizer.hpp"
#include "subtitles.hpp"

namespace livesubs {

/** Katalog modelu drugiego przejścia (obok modelu strumieniowego w models/). */
inline constexpr std::string_view kRefinerModel = "sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8";
/** Ten sam model w fp16: na karcie graficznej (DirectML) szybszy niż int8. */
inline constexpr std::string_view kRefinerModelGpu = "sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-fp16";
/** Parakeet podaje czas tokenu 0,03 s po początku słowa (pomiar w pracy dyplomowej). */
inline constexpr Millis kRefinerOnset{30};

/**
 * Czy obok programu jest sherpa-onnx z DirectML (karta graficzna w Windows):
 * plik DirectML.dll obok pliku wykonywalnego.
 */
[[nodiscard]] bool directml_available();

/** Katalog modelu drugiego przejścia w `models`: dla karty graficznej wersja fp16, jeśli jest. */
[[nodiscard]] std::filesystem::path refiner_dir(const std::filesystem::path& models, bool gpu);

namespace detail {
inline void destroy_offline(const SherpaOnnxOfflineRecognizer* p) { SherpaOnnxDestroyOfflineRecognizer(p); }
}  // namespace detail

class Refiner {
public:
    /** `provider`: "cpu" albo "directml" (karta graficzna). */
    static std::expected<Refiner, std::string> create(const ModelFiles& files, int threads,
                                                      const std::string& provider = "cpu");

    /**
     * Słowa z jednego fragmentu dźwięku (float, 16 kHz) z interpunkcją i
     * wielkimi literami; czas słowa = offset + czas tokenu.
     */
    [[nodiscard]] std::vector<Word> decode(std::span<const float> samples, Millis offset) const;

private:
    using Handle = CHandle<const SherpaOnnxOfflineRecognizer, &detail::destroy_offline>;
    explicit Refiner(Handle h) : rec_{std::move(h)} {}
    Handle rec_;
};

}  // namespace livesubs
