#pragma once
// Rozpoznawanie mowy: obudowa C API biblioteki sherpa-onnx. Model strumieniowy
// (Recognizer) daje tekst na żywo i koniec zdania; drugie przejście (Refiner)
// rozpoznaje zakończone zdanie jeszcze raz, w całości, dokładniejszym modelem
// nie-strumieniowym Parakeet (mniej błędów, interpunkcja, wielkie litery).
// load_models wczytuje oba dla wersji konsolowej i okienkowej.
//
// Zagadnienia C++: RAII dla uchwytów z C (unique_ptr z deleterem podanym
// jako parametr szablonu `auto`), metaprogramowanie i cechy typów
// (std::invoke_result_t, std::remove_pointer_t), doskonałe przekazywanie,
// std::expected, std::variant (zdarzenia rozpoznawania).

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <sherpa-onnx/c-api/c-api.h>

#include "subtitles.hpp"
#include "timecode.hpp"

namespace livesubs {

// ── uchwyty z C ─────────────────────────────────────────────────────────────

/** Deleter wołający funkcję zwalniającą z biblioteki C. */
template <auto Destroy>
struct CDeleter {
    template <typename T>
    void operator()(T* p) const noexcept {
        if (p) Destroy(p);
    }
};

template <typename T, auto Destroy>
using CHandle = std::unique_ptr<T, CDeleter<Destroy>>;

/**
 * Wywołuje funkcję tworzącą z C i od razu oddaje wynik pod opiekę RAII.
 * Typ uchwytu wynika z typu zwracanego przez Create (cechy typów).
 */
template <auto Create, auto Destroy, typename... Args>
    requires std::is_invocable_v<decltype(Create), Args...> &&
             std::is_pointer_v<std::invoke_result_t<decltype(Create), Args...>>
[[nodiscard]] auto make_handle(Args&&... args) {
    using Raw = std::remove_pointer_t<std::invoke_result_t<decltype(Create), Args...>>;
    return CHandle<Raw, Destroy>{Create(std::forward<Args>(args)...)};
}

namespace detail {
// Funkcje z DLL nie mają adresu znanego w czasie kompilacji (MSVC: dllimport),
// więc parametrem szablonu są te zwykłe funkcje inline.
inline void destroy_recognizer(const SherpaOnnxOnlineRecognizer* p) { SherpaOnnxDestroyOnlineRecognizer(p); }
inline void destroy_stream(const SherpaOnnxOnlineStream* p) { SherpaOnnxDestroyOnlineStream(p); }
}  // namespace detail

// ── model ───────────────────────────────────────────────────────────────────

/** Pliki modelu transducer (enkoder, dekoder, łącznik, słownik tokenów). */
struct ModelFiles {
    std::filesystem::path encoder, decoder, joiner, tokens;
    std::string name;

    /** Szuka plików w katalogu modelu (preferuje wersje int8). */
    static std::expected<ModelFiles, std::string> find(const std::filesystem::path& dir);
};

struct RecognizerOptions {
    ModelFiles model;
    int threads = 2;
    /** Cisza (s), po której wypowiedź się kończy. */
    float pause = 0.6f;
    /** Najdłuższa wypowiedź (s), potem jest cięta. */
    float max_utterance = 20.0f;
    /**
     * O ile model wydaje słowo później, niż ono się zaczęło (patrz
     * default_onset). Odejmowane od czasu słów, żeby napisy nie spóźniały się.
     */
    Millis onset{0};
};

/** Nazwa katalogu domyślnego modelu (FastConformer 480 ms, int8). */
inline constexpr std::string_view kDefaultModel = "sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8";
/**
 * Ten sam model z wyprzedzeniem 80 ms: słowo pojawia się ok. 0,24 s wcześniej
 * (mediana 0,66 zamiast 0,90 s od początku słowa), na rozmowie (AMI) myli się
 * rzadziej (WER 35,0 zamiast 39,6 %), na czytanym tekście częściej (5,6 zamiast
 * 4,8 %), liczy ok. 2,7× dłużej (wciąż ok. 9× szybciej niż czas rzeczywisty).
 */
inline constexpr std::string_view kFastModel = "sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-80ms-int8";

/**
 * Katalog modelu, gdy nie podano go wprost: zmienna LIVESUBS_MODEL, potem
 * models/<kDefaultModel> w bieżącym katalogu, obok programu i dwa poziomy
 * wyżej (program w build/release). Gdy nigdzie go nie ma: models/<kDefaultModel>.
 */
[[nodiscard]] std::filesystem::path default_model_dir();

/**
 * Opóźnienie wydania słowa zmierzone dla modeli strumieniowych w pracy
 * dyplomowej (mediana na mowie syntetycznej): FastConformer 0,41 s (wersja
 * 80 ms: 0,375 s), Zipformer 0,35 s.
 */
[[nodiscard]] Millis default_onset(std::string_view model_name);

// ── zdarzenia ───────────────────────────────────────────────────────────────

/** Tekst bieżącej, niezakończonej wypowiedzi (zmienia się z każdym kawałkiem dźwięku). */
struct PartialText {
    std::string text;
    std::vector<Word> words;  // słowa z czasem (jeśli są), dla łączenia z drugim przejściem
};

/** Zakończona wypowiedź: słowa z czasem. */
struct FinalUtterance {
    std::vector<Word> words;
    [[nodiscard]] std::string text() const;
};

using RecognitionEvent = std::variant<PartialText, FinalUtterance>;

/** Liczba z wyniku JSON biblioteki ("start_time": 1.23), bez parsera JSON. */
[[nodiscard]] std::optional<double> json_number(std::string_view json, std::string_view key);

class Recognizer {
public:
    static std::expected<Recognizer, std::string> create(const RecognizerOptions& options);

    /** Próbki float, mono, 16 kHz. */
    void accept(std::span<const float> samples);

    /** Dekoduje, co gotowe; zwraca zmiany tekstu i zakończone wypowiedzi. */
    [[nodiscard]] std::vector<RecognitionEvent> poll();

    /**
     * Koniec dźwięku: 0,8 s ciszy (model z wyprzedzeniem wydaje ostatnie
     * słowa dopiero po usłyszeniu dźwięku za nimi; bez tego gubił je i WER
     * rósł z 5,4 do 10,9 % w pracy dyplomowej), potem domknięcie strumienia.
     */
    [[nodiscard]] std::vector<RecognitionEvent> finish();

    /** Ile dźwięku przyjęto. */
    [[nodiscard]] Timecode audio_time() const;

private:
    using RecognizerHandle = CHandle<const SherpaOnnxOnlineRecognizer, &detail::destroy_recognizer>;
    using StreamHandle = CHandle<const SherpaOnnxOnlineStream, &detail::destroy_stream>;

    Recognizer(RecognizerHandle rec, StreamHandle stream, Millis onset, Millis max_utterance);
    void collect(std::vector<RecognitionEvent>& out, bool final);

    RecognizerHandle rec_;
    StreamHandle stream_;
    Millis onset_;
    Millis max_utterance_;
    std::uint64_t samples_ = 0;
    std::string last_partial_;
    std::size_t emitted_ = 0;      // tokeny bieżącego odcinka już wydane jako wypowiedzi
    std::size_t last_count_ = 0;   // liczba tokenów przy poprzednim sprawdzeniu
    Timecode last_change_;         // kiedy przybył ostatni token
};

// ── drugie przejście ─────────────────────────────────────────────────────────

/** Katalog modelu drugiego przejścia (obok modelu strumieniowego w models/). */
inline constexpr std::string_view kRefinerModel = "sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8";
/** Parakeet podaje czas tokenu 0,03 s po początku słowa (pomiar w pracy dyplomowej). */
inline constexpr Millis kRefinerOnset{30};

namespace detail {
inline void destroy_offline(const SherpaOnnxOfflineRecognizer* p) { SherpaOnnxDestroyOfflineRecognizer(p); }
}  // namespace detail

class Refiner {
public:
    static std::expected<Refiner, std::string> create(const ModelFiles& files, int threads);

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

// ── oba modele ───────────────────────────────────────────────────────────────

struct ModelOptions {
    std::filesystem::path model_dir;                   // model strumieniowy
    std::optional<std::filesystem::path> refine_dir;   // brak = models/<kRefinerModel> obok niego
    bool refine = true;                                // drugie przejście, jeśli jest model
    int threads = 2;
    float pause = 0.6f;
    std::optional<Millis> onset;                       // brak = zmierzone dla modelu
};

/** Wczytane modele: strumieniowy i (jeśli jest) drugie przejście. */
struct Models {
    Recognizer first;
    std::optional<Refiner> second;
    std::string first_name, second_name;
    Millis onset{0};
    std::string note;  // dlaczego bez drugiego przejścia (brak modelu); pusty = wszystko jest
};

[[nodiscard]] std::expected<Models, std::string> load_models(const ModelOptions& options);

}  // namespace livesubs
