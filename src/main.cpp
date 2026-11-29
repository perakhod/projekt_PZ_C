// LiveSubs: napisy na żywo do angielskiej mowy z dźwięku komputera,
// mikrofonu albo pliku. Rozpoznawanie lokalne (sherpa-onnx).
//
//   wątek audio (miniaudio) ──► SampleQueue ──► pętla rozpoznawania ──► terminal, plik napisów
//
// Zagadnienia C++ w tym pliku: koncepty (SampleSource, EventSink), szablony
// o zmiennej liczbie argumentów i wyrażenia złożenia (rozsyłanie zdarzeń do
// wielu odbiorców), std::variant + std::visit, std::expected, std::chrono.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "audio.hpp"
#include "cli.hpp"
#include "log.hpp"
#include "overlay.hpp"
#include "recognizer.hpp"
#include "subtitles.hpp"
#include "terminal.hpp"
#include "text.hpp"
#include "version.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace livesubs {
namespace {

using Clock = std::chrono::steady_clock;

std::atomic<bool> g_stop{false};

extern "C" void on_interrupt(int) { g_stop.store(true); }

/** Odbiorca zdarzeń rozpoznawania. */
template <typename S>
concept EventSink = requires(S s, const PartialText& p, const FinalUtterance& f) {
    s.handle(p);
    s.handle(f);
};

/** Terminal: tekst w trakcie i gotowe zdania. */
struct TerminalSink {
    Terminal& terminal;
    void handle(const PartialText& p) { terminal.partial(p.text); }
    void handle(const FinalUtterance& f) {
        terminal.final_line(f.words.front().start, text::sentence_case(f.text()));
    }
};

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

/** Brak odbiorcy (np. bez pliku): zdarzenia ignorowane. */
struct NullSink {
    void handle(const PartialText&) {}
    void handle(const FinalUtterance&) {}
};

static_assert(EventSink<TerminalSink> && EventSink<FileSink> && EventSink<OverlaySink> && EventSink<NullSink>);

/** Każde zdarzenie trafia do wszystkich odbiorców (wyrażenie złożenia po przecinku). */
template <EventSink... Sinks>
void dispatch(const std::vector<RecognitionEvent>& events, Sinks&... sinks) {
    for (const auto& event : events) {
        std::visit([&](const auto& e) { (sinks.handle(e), ...); }, event);
    }
}

struct RunStats {
    Seconds audio{0};
    Seconds wall{0};
    Seconds max_lag{0};  // ile rozpoznawanie było najbardziej w tyle za dźwiękiem (na żywo)
    std::size_t utterances = 0;
};

/** Pętla: próbki ze źródła -> rozpoznawanie -> odbiorcy, aż do końca danych lub Ctrl+C. */
template <SampleSource Source, EventSink... Sinks>
RunStats run(Source& source, Recognizer& recognizer, bool live, std::optional<std::chrono::seconds> stop_after,
             Sinks&... sinks) {
    std::vector<float> buffer(kSampleRate / 10);  // 0,1 s jak w rozszerzeniu z pracy dyplomowej
    RunStats stats;
    const auto started = Clock::now();
    auto count = [&](const std::vector<RecognitionEvent>& ev) {
        for (const auto& e : ev) stats.utterances += std::holds_alternative<FinalUtterance>(e) ? 1 : 0;
    };
    const auto deadline = stop_after ? started + *stop_after : Clock::time_point::max();
    while (!g_stop.load() && !source.finished() && Clock::now() < deadline) {
        const auto n = source.read(buffer);
        if (n == 0) continue;
        recognizer.accept(std::span{buffer}.first(n));
        const auto events = recognizer.poll();
        count(events);
        dispatch(events, sinks...);
        if (live) {
            const Seconds lag = Clock::now() - started - Seconds{recognizer.audio_time().seconds()};
            stats.max_lag = std::max(stats.max_lag, lag);
        }
    }
    const auto tail = recognizer.finish();
    count(tail);
    dispatch(tail, sinks...);
    stats.audio = Seconds{recognizer.audio_time().seconds()};
    stats.wall = Clock::now() - started;
    return stats;
}

std::filesystem::path executable_dir(const char* argv0) {
#if defined(_WIN32)
    wchar_t buf[MAX_PATH];
    if (const auto n = GetModuleFileNameW(nullptr, buf, MAX_PATH); n > 0 && n < MAX_PATH) {
        return std::filesystem::path{buf}.parent_path();
    }
#endif
    return std::filesystem::absolute(argv0).parent_path();
}

/** Katalog modelu: --model, zmienna LIVESUBS_MODEL, models/<domyślny> w bieżącym katalogu lub obok programu. */
std::filesystem::path resolve_model(const Options& o, const char* argv0) {
    if (o.model_dir) return *o.model_dir;
    if (const char* env = std::getenv("LIVESUBS_MODEL"); env && *env) return env;
    constexpr std::string_view kDefault = "sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8";
    for (const auto& base : {std::filesystem::current_path(), executable_dir(argv0), executable_dir(argv0) / ".." / "..",
                             executable_dir(argv0) / ".."}) {
        const auto candidate = base / "models" / kDefault;
        if (std::filesystem::exists(candidate / "tokens.txt")) return candidate;
    }
    return std::filesystem::path{"models"} / kDefault;
}

int list_all_devices() {
    for (const auto [kind, title] : {std::pair{DeviceKind::playback, "Wyjścia (dla --source loopback):"},
                                     std::pair{DeviceKind::capture, "Wejścia (dla --source mic):"}}) {
        const auto devices = list_devices(kind);
        if (!devices) {
            log::error(devices.error());
            return 1;
        }
        std::cout << title << '\n';
        for (const auto& d : *devices) std::cout << std::format("  {:2}  {}{}\n", d.index, d.name, d.is_default ? "  (domyślne)" : "");
    }
    return 0;
}

int run_program(const Options& o, const char* argv0) {
    if (o.verbose) log::threshold() = log::Level::debug;

    // model
    const auto model_dir = resolve_model(o, argv0);
    auto files = ModelFiles::find(model_dir);
    if (!files) {
        log::error(files.error());
        return 2;
    }
    const auto onset = o.onset_ms ? Millis{*o.onset_ms} : default_onset(files->name);
    const auto load_start = Clock::now();
    auto recognizer = Recognizer::create({*files, o.threads, static_cast<float>(o.pause), 20.0f, onset});
    if (!recognizer) {
        log::error(recognizer.error());
        return 2;
    }
    log::info("Model: ", files->name, " (wczytany w ",
              std::chrono::duration_cast<Millis>(Clock::now() - load_start).count(), " ms, ",
              o.threads, " wątki, przesunięcie słów ", onset.count(), " ms)");

    // plik napisów
    std::optional<SubtitleFile> file;
    if (o.output) {
        const auto format = o.format ? format_from_name(*o.format) : format_from_path(*o.output);
        if (!format) {
            log::error(format.error());
            return 3;
        }
        auto opened = SubtitleFile::open(*o.output, *format);
        if (!opened) {
            log::error(opened.error());
            return 3;
        }
        file.emplace(std::move(*opened));
        log::info("Napisy zapisywane do: ", file->path().string());
    }

    Terminal terminal{{o.color, o.timestamps, o.partial}};
    std::optional<Overlay> overlay;
    if (o.overlay) {
        auto opened = Overlay::open({o.font_px, o.overlay_lines, std::chrono::milliseconds{4000}});
        if (!opened) {
            log::error(opened.error());
            return 5;
        }
        overlay.emplace(std::move(*opened));
        log::info("Napisy na ekranie (u dołu ekranu z filmem); okno konsoli można zminimalizować");
    }

    std::signal(SIGINT, on_interrupt);

    // źródło dźwięku: wariant -> konkretny typ -> ta sama pętla run(); odbiorcy:
    // ekran albo konsola, do tego plik albo nic (cztery zestawy, jeden szablon)
    auto go = [&](auto& source, bool live) {
        log::info("Źródło: ", source.name(), live ? ". Zakończenie: Ctrl+C" : "");
        auto with_file = [&](auto& screen) {
            if (file) {
                FileSink to_file{*file, o.limits};
                return run(source, *recognizer, live, o.stop_after, screen, to_file);
            }
            NullSink none;
            return run(source, *recognizer, live, o.stop_after, screen, none);
        };
        if (overlay) {
            OverlaySink to_overlay{*overlay};
            return with_file(to_overlay);
        }
        TerminalSink to_terminal{terminal};
        return with_file(to_terminal);
    };

    std::expected<RunStats, std::string> stats = std::visit(
        overloaded{
            [&](const FileInput& f) -> std::expected<RunStats, std::string> {
                auto source = FileSource::open(f);
                if (!source) return std::unexpected(source.error());
                return go(*source, f.realtime);
            },
            [&](const auto& device) -> std::expected<RunStats, std::string> {
                auto source = LiveSource::open(InputSpec{device});
                if (!source) return std::unexpected(source.error());
                auto s = go(*source, true);
                log::debug("cisza dopełniona: ", static_cast<double>(source->filled()) / kSampleRate, " s w ",
                           source->fills(), " przerwach");
                if (const auto lost = source->dropped(); lost > 0) {
                    log::warn("zgubiono ", lost, " próbek (", static_cast<double>(lost) / kSampleRate,
                              " s): rozpoznawanie nie nadążało; spróbuj --threads 4");
                }
                return s;
            },
        },
        o.input);
    terminal.clear_partial();
    if (!stats) {
        log::error(stats.error());
        return 4;
    }

    const auto rtf = stats->audio.count() > 0 ? stats->wall.count() / stats->audio.count() : 0.0;
    log::info(std::format("Koniec: {:.1f} s dźwięku, {}, czas pracy {:.1f} s", stats->audio.count(),
                          text::plural(static_cast<long long>(stats->utterances), "zdanie", "zdania", "zdań"),
                          stats->wall.count()),
              std::holds_alternative<FileInput>(o.input) && !std::get<FileInput>(o.input).realtime
                  ? std::format(" (RTF {:.3f}, {:.0f}× szybciej niż czas rzeczywisty)", rtf, rtf > 0 ? 1 / rtf : 0.0)
                  : std::format(" (największe opóźnienie rozpoznawania {:.2f} s)", stats->max_lag.count()));
    if (file) {
        log::info("Zapisano ", text::plural(static_cast<long long>(file->count()), "blok", "bloki", "bloków"),
                  " napisów: ", file->path().string());
    }
    return 0;
}

}  // namespace
}  // namespace livesubs

int main(int argc, char** argv) {
    using namespace livesubs;
    setup_console();
    const std::vector<std::string> args(argv + 1, argv + argc);
    const auto cmd = parse_command_line(args);
    if (!cmd) {
        log::error(cmd.error());
        return 64;  // EX_USAGE
    }
    switch (cmd->action) {
        case Action::help: std::cout << help_text(); return 0;
        case Action::version: std::cout << kProjectName << ' ' << kVersion << '\n'; return 0;
        case Action::list_devices: return list_all_devices();
        case Action::run: break;
    }
    try {
        return run_program(cmd->options, argv[0]);
    } catch (const std::exception& e) {
        log::error("nieoczekiwany wyjątek: ", e.what());
        return 70;  // EX_SOFTWARE
    }
}
