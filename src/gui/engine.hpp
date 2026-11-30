#pragma once
// Silnik wersji okienkowej: rozpoznawanie w osobnym wątku, żeby okno nie
// zamarzało (wczytanie modelu trwa ok. 1 s, dekodowanie idzie ciągle).
// Okno co klatkę czyta stan pod muteksem.
//
// Zagadnienia C++: std::jthread i std::stop_token (przycisk „Stop”),
// doskonałe przekazywanie funkcji (read()), std::expected, std::variant.

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "audio.hpp"
#include "overlay.hpp"
#include "subtitles.hpp"
#include "timecode.hpp"

namespace livesubs::gui {

struct EngineConfig {
    InputSpec input = LoopbackInput{};
    std::filesystem::path model_dir;
    int threads = 2;
    float pause = 0.6f;
    bool overlay = false;
    bool refine = true;   // drugie przejście (Parakeet), jeśli jest model
    bool gpu = false;     // drugie przejście na karcie graficznej (DirectML)
    Overlay::Options overlay_options;
};

enum class EngineState { idle, loading, running, finishing, finished, failed };

/** Zakończone zdanie. */
struct Line {
    std::vector<Word> words;
    std::string text;  // z wielkimi literami, do wyświetlenia
};

/** Wszystko, co okno pokazuje; chronione muteksem silnika. */
struct EngineView {
    EngineState state = EngineState::idle;
    std::string message;              // błąd albo opis stanu
    std::string source_name;
    std::vector<Line> lines;
    std::string partial;
    Timecode audio;                   // ile dźwięku rozpoznano
    Seconds lag{0};                   // opóźnienie rozpoznawania (na żywo)
    std::optional<Seconds> duration;  // długość pliku (pasek postępu)
    std::uint64_t dropped = 0;        // próbki zgubione (rozpoznawanie nie nadążało)
    std::size_t version = 0;          // rośnie przy każdej zmianie tekstu (przewijanie)
};

class Engine {
public:
    Engine() = default;
    ~Engine() { stop(); }
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    /** Rozpoczyna sesję w tle (poprzednia musi być zakończona). */
    void start(EngineConfig config);
    /** Prosi o zakończenie i od razu wraca (okno nie czeka). */
    void request_stop();
    /** Prosi o zakończenie i czeka, aż ostatnie zdanie zostanie domknięte. */
    void stop();
    [[nodiscard]] bool busy() const;

    /** Dostęp do stanu pod blokadą: read([](const EngineView& v) { ... }). */
    template <typename F>
    decltype(auto) read(F&& f) const {
        std::scoped_lock lock{mutex_};
        return std::forward<F>(f)(view_);
    }

    /** Usuwa tekst poprzednich sesji. */
    void clear();
    /** Bloki napisów z całego tekstu (do zapisu pliku). */
    [[nodiscard]] std::vector<Cue> cues(const CueLimits& limits = {}) const;

private:
    void work(std::stop_token stop, EngineConfig config);
    template <typename F> void update(F&& f) {
        std::scoped_lock lock{mutex_};
        std::forward<F>(f)(view_);
    }
    friend struct ViewSink;

    mutable std::mutex mutex_;
    EngineView view_;
    std::jthread worker_;
};

}  // namespace livesubs::gui
