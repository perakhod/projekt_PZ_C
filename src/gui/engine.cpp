#include "gui/engine.hpp"

#include <concepts>
#include <format>
#include <type_traits>

#include "recognition/session.hpp"
#include "subtitles/text.hpp"

namespace livesubs::gui {

/** Odbiorca zdarzeń: wpisuje tekst i postęp do stanu silnika. */
struct ViewSink {
    Engine& engine;
    void handle(const PartialText& p) {
        engine.update([&](EngineView& v) {
            v.partial = text::sentence_case(p.text);
            ++v.version;
        });
    }
    void handle(const FinalUtterance& f) {
        engine.update([&](EngineView& v) {
            v.lines.push_back({f.words, text::sentence_case(f.text())});
            v.partial.clear();
            ++v.version;
        });
    }
    void progress(const Progress& p) {
        engine.update([&](EngineView& v) {
            v.audio = p.audio;
            v.lag = p.lag;
        });
    }
};

static_assert(EventSink<ViewSink> && ProgressSink<ViewSink>);

/** Napisy nad filmem. */
struct OverlaySink {
    Overlay& overlay;
    void handle(const PartialText& p) { overlay.show_partial(p.text); }
    void handle(const FinalUtterance& f) { overlay.show_final(f.text()); }
};

static_assert(EventSink<OverlaySink>);

void Engine::start(EngineConfig config) {
    stop();
    update([](EngineView& v) {
        v.state = EngineState::loading;
        v.message = "Wczytywanie modeli…";
        v.partial.clear();
        v.audio = {};
        v.lag = Seconds{0};
        v.duration.reset();
        v.dropped = 0;
    });
    worker_ = std::jthread{[this, config = std::move(config)](std::stop_token st) { work(st, config); }};
}

void Engine::request_stop() {
    if (!worker_.joinable() || !busy()) return;
    update([](EngineView& v) {
        v.state = EngineState::finishing;
        v.message = "Kończenie (ostatnie zdanie)…";
    });
    worker_.request_stop();
}

void Engine::stop() {
    if (!worker_.joinable()) return;
    request_stop();
    worker_.join();
}

bool Engine::busy() const {
    return read([](const EngineView& v) {
        return v.state == EngineState::loading || v.state == EngineState::running || v.state == EngineState::finishing;
    });
}

void Engine::clear() {
    update([](EngineView& v) {
        v.lines.clear();
        v.partial.clear();
        ++v.version;
    });
}

std::vector<Cue> Engine::cues(const CueLimits& limits) const {
    return read([&](const EngineView& v) {
        std::vector<Cue> out;
        for (const auto& line : v.lines) {
            auto part = make_cues(line.words, limits);
            out.insert(out.end(), std::make_move_iterator(part.begin()), std::make_move_iterator(part.end()));
        }
        return out;
    });
}

void Engine::work(std::stop_token stop, EngineConfig config) {
    auto fail = [this](std::string message) {
        update([&](EngineView& v) {
            v.state = EngineState::failed;
            v.message = std::move(message);
        });
    };

    auto models = load_models({config.model_dir, config.refine, config.threads, config.pause});
    if (!models) return fail(models.error());

    std::optional<Overlay> overlay;
    if (config.overlay) {
        auto opened = Overlay::open(config.overlay_options);
        if (!opened) return fail(opened.error());
        overlay.emplace(std::move(*opened));
    }

    ViewSink to_view{*this};
    auto stopped = [&stop] { return stop.stop_requested(); };
    const auto result = with_source(config.input, [&](auto& source, bool live) {
        // rodzaj źródła znany w czasie kompilacji (każde ma swoją kopię tej lambdy)
        constexpr bool is_file = std::same_as<std::remove_cvref_t<decltype(source)>, FileSource>;
        update([&](EngineView& v) {
            v.state = EngineState::running;
            v.source_name = source.name();
            if constexpr (is_file) {
                v.message = live ? "Odtwarzanie pliku" : "Rozpoznawanie pliku";
                v.duration = source.duration();
            } else {
                v.message = "Słucham";
            }
        });
        auto stats = with_passes(*models, live, [&](auto& rec) {
            if (overlay) {
                OverlaySink to_overlay{*overlay};
                return run(source, rec, live, stopped, to_view, to_overlay);
            }
            return run(source, rec, live, stopped, to_view);
        });
        if constexpr (!is_file) update([&](EngineView& v) { v.dropped = source.dropped(); });
        return stats;
    });
    if (!result) return fail(result.error());

    const auto* file = std::get_if<FileInput>(&config.input);
    const bool fast = file && !file->realtime;  // plik najszybciej, jak się da: pokaż szybkość
    update([&](EngineView& v) {
        v.state = EngineState::finished;
        v.message = std::format("Zakończono: {:.0f} s dźwięku, {}", result->audio.count(),
                                text::plural(static_cast<long long>(result->utterances), "zdanie", "zdania", "zdań"));
        if (fast && result->wall.count() > 0) {
            v.message += std::format(", {:.0f}× szybciej niż czas rzeczywisty", result->audio.count() / result->wall.count());
        }
    });
}

}  // namespace livesubs::gui
