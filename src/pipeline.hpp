#pragma once
// Pętla programu wspólna dla wersji konsolowej i okienkowej:
//
//   źródło próbek ──► rozpoznawanie ──► odbiorcy zdarzeń (terminal, okno, plik, napisy na ekranie)
//
// Zagadnienia C++: koncepty (SampleSource, SpeechRecognizer, EventSink,
// ProgressSink; std::predicate), szablony o zmiennej liczbie argumentów i
// wyrażenia złożenia (rozsyłanie zdarzeń), `if constexpr` z konceptem
// (odbiorca może, ale nie musi przyjmować postępu), doskonałe przekazywanie
// (warunek zatrzymania), std::variant + std::visit, std::chrono.

#include <algorithm>
#include <chrono>
#include <concepts>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "audio.hpp"
#include "overlay.hpp"
#include "recognizer.hpp"
#include "subtitles.hpp"

namespace livesubs {

/** Rozpoznawanie mowy: Recognizer albo (w testach) jego atrapa. */
template <typename R>
concept SpeechRecognizer = requires(R r, const R cr, std::span<const float> samples) {
    r.accept(samples);
    { r.poll() } -> std::same_as<std::vector<RecognitionEvent>>;
    { r.finish() } -> std::same_as<std::vector<RecognitionEvent>>;
    { cr.audio_time() } -> std::same_as<Timecode>;
};

static_assert(SpeechRecognizer<Recognizer>);

/** Odbiorca zdarzeń rozpoznawania. */
template <typename S>
concept EventSink = requires(S s, const PartialText& p, const FinalUtterance& f) {
    s.handle(p);
    s.handle(f);
};

/** Stan pracy przekazywany co kawałek dźwięku. */
struct Progress {
    Timecode audio;  // ile dźwięku rozpoznano
    Seconds lag{0};  // o ile rozpoznawanie jest za zegarem (na żywo)
};

/** Odbiorca, który chce też wiedzieć o postępie (np. pasek stanu okna). */
template <typename S>
concept ProgressSink = requires(S s, const Progress& p) { s.progress(p); };

/** Plik napisów: zdanie dzielone na bloki mieszczące się w limitach. */
struct FileSink {
    SubtitleFile& file;
    CueLimits limits;
    void handle(const PartialText&) {}
    void handle(const FinalUtterance& f) {
        for (const auto& cue : make_cues(f.words, limits)) file.write(cue);
    }
};

/** Napisy na ekranie. */
struct OverlaySink {
    Overlay& overlay;
    void handle(const PartialText& p) { overlay.show_partial(p.text); }
    void handle(const FinalUtterance& f) { overlay.show_final(f.text()); }
};

/** Brak odbiorcy: zdarzenia ignorowane. */
struct NullSink {
    void handle(const PartialText&) {}
    void handle(const FinalUtterance&) {}
};

static_assert(EventSink<FileSink> && EventSink<OverlaySink> && EventSink<NullSink>);

/** Każde zdarzenie trafia do wszystkich odbiorców (wyrażenie złożenia po przecinku). */
template <EventSink... Sinks>
void dispatch(const std::vector<RecognitionEvent>& events, Sinks&... sinks) {
    for (const auto& event : events) {
        std::visit([&](const auto& e) { (sinks.handle(e), ...); }, event);
    }
}

/** Postęp tylko do odbiorców, którzy go przyjmują; pozostali są pomijani w czasie kompilacji. */
template <typename... Sinks>
void report(const Progress& p, Sinks&... sinks) {
    auto one = [&](auto& sink) {
        if constexpr (ProgressSink<std::remove_cvref_t<decltype(sink)>>) sink.progress(p);
    };
    (one(sinks), ...);
}

struct RunOptions {
    bool live = true;                                   // dźwięk na żywo (liczone opóźnienie)
    std::optional<std::chrono::seconds> stop_after;     // zakończ po tym czasie
};

struct RunStats {
    Seconds audio{0};
    Seconds wall{0};
    Seconds max_lag{0};  // ile rozpoznawanie było najbardziej w tyle za dźwiękiem (na żywo)
    std::size_t utterances = 0;
};

/**
 * Próbki ze źródła -> rozpoznawanie -> odbiorcy, aż do końca danych, upływu
 * stop_after albo aż should_stop() zwróci true (Ctrl+C, przycisk „Stop”).
 * Na końcu rozpoznawanie jest domykane, więc ostatnie zdanie nie ginie.
 */
template <SampleSource Source, SpeechRecognizer Rec, std::predicate StopFn, EventSink... Sinks>
RunStats run(Source& source, Rec& recognizer, const RunOptions& options, StopFn&& should_stop, Sinks&... sinks) {
    using Clock = std::chrono::steady_clock;
    std::vector<float> buffer(kSampleRate / 10);  // 0,1 s jak w rozszerzeniu z pracy dyplomowej
    RunStats stats;
    const auto started = Clock::now();
    const auto deadline = options.stop_after ? started + *options.stop_after : Clock::time_point::max();
    auto deliver = [&](const std::vector<RecognitionEvent>& events) {
        stats.utterances += static_cast<std::size_t>(
            std::ranges::count_if(events, [](const auto& e) { return std::holds_alternative<FinalUtterance>(e); }));
        dispatch(events, sinks...);
    };
    auto stop = std::forward<StopFn>(should_stop);
    while (!stop() && !source.finished() && Clock::now() < deadline) {
        const auto n = source.read(buffer);
        if (n == 0) continue;
        recognizer.accept(std::span{buffer}.first(n));
        deliver(recognizer.poll());
        Progress p{recognizer.audio_time()};
        if (options.live) {
            p.lag = std::max(Seconds{0}, Seconds{Clock::now() - started} - Seconds{p.audio.seconds()});
            stats.max_lag = std::max(stats.max_lag, p.lag);
        }
        report(p, sinks...);
    }
    deliver(recognizer.finish());
    report(Progress{recognizer.audio_time()}, sinks...);
    stats.audio = Seconds{recognizer.audio_time().seconds()};
    stats.wall = Clock::now() - started;
    return stats;
}

}  // namespace livesubs
