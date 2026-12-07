// LiveSubs: napisy na żywo do angielskiej mowy z dźwięku komputera,
// mikrofonu albo pliku. Rozpoznawanie lokalne (sherpa-onnx).
//
//   wątek audio (miniaudio) ──► SampleQueue ──► pętla rozpoznawania ──► terminal, plik napisów
//
// Pętla rozpoznawania i odbiorcy wspólni z wersją okienkową: pipeline.hpp.
// Zagadnienia C++ w tym pliku: std::variant + std::visit (rodzaj wejścia),
// std::expected, zagnieżdżone lambdy generyczne (cztery zestawy odbiorców z
// jednego szablonu run()), std::chrono.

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
#include "pipeline.hpp"
#include "recognizer.hpp"
#include "refiner.hpp"
#include "two_pass.hpp"
#include "subtitles.hpp"
#include "terminal.hpp"
#include "text.hpp"
#include "version.hpp"

namespace livesubs {
namespace {

using Clock = std::chrono::steady_clock;

std::atomic<bool> g_stop{false};

extern "C" void on_interrupt(int) { g_stop.store(true); }

/** Terminal: tekst w trakcie i gotowe zdania. */
struct TerminalSink {
    Terminal& terminal;
    void handle(const PartialText& p) { terminal.partial(p.text); }
    void handle(const FinalUtterance& f) {
        terminal.final_line(f.words.front().start, text::sentence_case(f.text()));
    }
};

static_assert(EventSink<TerminalSink>);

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

int run_program(const Options& o) {
    if (o.verbose) log::threshold() = log::Level::debug;

    // model
    // --fast: ten sam katalog models/, model z wyprzedzeniem 80 ms
    const auto model_dir = o.model_dir ? *o.model_dir
                         : o.fast       ? default_model_dir().parent_path() / kFastModel
                                        : default_model_dir();
    auto files = ModelFiles::find(model_dir);
    if (!files) {
        log::error(files.error());
        return 2;
    }
    const auto onset = o.onset_ms ? Millis{*o.onset_ms} : default_onset(files->name);
    const auto load_start = Clock::now();
    // model strumieniowy zawsze na procesorze: jest mały (RTF 0,04), a strumieniowy
    // FastConformer na DirectML nie wydaje słów; karta graficzna liczy drugie przejście
    if (o.gpu && !directml_available()) {
        log::warn("--gpu: ten sherpa-onnx nie ma DirectML (brak DirectML.dll obok programu), liczy procesor; "
                  "zob. README, „Karta graficzna”");
    }
    const std::string provider = o.gpu && directml_available() ? "directml" : "cpu";
    auto recognizer = Recognizer::create({*files, o.threads, static_cast<float>(o.pause), 20.0f, onset});
    if (!recognizer) {
        log::error(recognizer.error());
        return 2;
    }
    log::info("Model: ", files->name, " (wczytany w ",
              std::chrono::duration_cast<Millis>(Clock::now() - load_start).count(), " ms, ",
              o.threads, " wątki, przesunięcie słów ", onset.count(), " ms)");

    // drugie przejście: dokładniejsze zdania, jeśli jest model Parakeet
    std::optional<Refiner> refiner;
    if (o.refine) {
        const auto dir = o.refine_model.value_or(refiner_dir(model_dir.parent_path(), o.gpu));
        if (auto rf = ModelFiles::find(dir); !rf) {
            log::warn("bez drugiego przejścia (więcej błędów): brak modelu ", dir.string(),
                      "; pobierz: pobierz_modele.bat (gotowa paczka) albo cmake -DMODEL=parakeet -P cmake/download_model.cmake");
        } else {
            const auto start = Clock::now();
            auto created = Refiner::create(*rf, o.threads, provider);
            if (!created) {
                log::error(created.error());
                return 2;
            }
            refiner.emplace(std::move(*created));
            log::info("Drugie przejście: ", rf->name, provider == "directml" ? " na karcie graficznej" : "", " (wczytany w ",
                      std::chrono::duration_cast<Millis>(Clock::now() - start).count(), " ms)");
        }
    }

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
        const RunOptions run_options{live, o.stop_after};
        auto interrupted = [] { return g_stop.load(); };
        // jedno albo dwa przejścia: ten sam szablon run() (oba spełniają SpeechRecognizer)
        auto with_recognizer = [&](auto& rec) {
            auto with_file = [&](auto& screen) {
                if (file) {
                    FileSink to_file{*file, o.limits};
                    return run(source, rec, run_options, interrupted, screen, to_file);
                }
                NullSink none;
                return run(source, rec, run_options, interrupted, screen, none);
            };
            if (overlay) {
                OverlaySink to_overlay{*overlay};
                return with_file(to_overlay);
            }
            TerminalSink to_terminal{terminal};
            return with_file(to_terminal);
        };
        if (refiner) {
            TwoPass two{std::move(*recognizer), std::move(*refiner), kRefinerOnset, run_options.live};
            auto stats = with_recognizer(two);
            log::debug("drugie przejście: poprawione zdania ", two.refined(), ", bez zmian ", two.kept(),
                       ", podgląd zdania w trakcie ", two.live_updates(), " razy");
            return stats;
        }
        return with_recognizer(*recognizer);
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
        return run_program(cmd->options);
    } catch (const std::exception& e) {
        log::error("nieoczekiwany wyjątek: ", e.what());
        return 70;  // EX_SOFTWARE
    }
}
