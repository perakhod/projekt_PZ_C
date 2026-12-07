#pragma once
// Wspólne dla wersji konsolowej i okienkowej (modele wczytuje load_models z
// recognizer.hpp): jedno albo dwa przejścia, otwarcie źródła dźwięku. Każda
// wersja dokłada tylko swoich odbiorców (terminal, plik, okno, napisy).
//
// Zagadnienia C++: std::expected, szablony z lambdami generycznymi (rodzaj
// źródła i liczba przejść znane w czasie kompilacji), std::visit,
// doskonałe przekazywanie.

#include <expected>
#include <string>
#include <utility>

#include "audio.hpp"
#include "pipeline.hpp"
#include "recognizer.hpp"
#include "two_pass.hpp"

namespace livesubs {

/** f(rozpoznawanie): jedno przejście albo TwoPass – ten sam szablon run() dla obu. */
template <typename F>
decltype(auto) with_passes(Models& models, bool live, F&& f) {
    if (models.second) {
        TwoPass two{std::move(models.first), std::move(*models.second), kRefinerOnset, live};
        return std::forward<F>(f)(two);
    }
    return std::forward<F>(f)(models.first);
}

/**
 * Otwiera źródło dźwięku i woła f(źródło, live); live = dźwięk na żywo albo
 * plik w tempie odtwarzania. Rodzaj źródła (FileSource / LiveSource) f może
 * rozpoznać przez if constexpr.
 */
template <typename F>
std::expected<RunStats, std::string> with_source(const InputSpec& input, F&& f) {
    return std::visit(overloaded{
                          [&](const FileInput& in) -> std::expected<RunStats, std::string> {
                              auto source = FileSource::open(in);
                              if (!source) return std::unexpected(source.error());
                              return f(*source, in.realtime);
                          },
                          [&](const auto& device) -> std::expected<RunStats, std::string> {
                              auto source = LiveSource::open(InputSpec{device});
                              if (!source) return std::unexpected(source.error());
                              return f(*source, true);
                          },
                      },
                      input);
}

}  // namespace livesubs
