#pragma once
// Napisy: słowa z czasem -> bloki napisów (cue) -> plik SRT / WebVTT / tekst.
//
// Zagadnienia C++: koncepty (SubtitleFormat), std::variant + std::visit
// (format wybierany w czasie działania), std::expected (błędy otwarcia
// pliku), porównywanie (operator<=> dla Word i Cue), std::span.

#include <concepts>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "timecode.hpp"

namespace livesubs {

struct Word {
    std::string text;
    Timecode start;
    Timecode end;
    auto operator<=>(const Word&) const = default;
};

struct Cue {
    Timecode start;
    Timecode end;
    std::string text;  // wiersze rozdzielone '\n'
    auto operator<=>(const Cue&) const = default;
};

/** Ograniczenia jak w zwykłych napisach telewizyjnych. */
struct CueLimits {
    std::size_t max_line_chars = 42;
    std::size_t max_lines = 2;
    Millis max_duration{6000};
    Millis min_duration{700};
};

/**
 * Słowa z tokenów modelu BPE: token zaczynający się od „▁” (U+2581) zaczyna
 * nowe słowo, pozostałe są jego dalszym ciągiem. Czas tokenu jest w
 * sekundach od chwili `offset` (może być ujemna: przesunięcie o opóźnienie
 * modelu; czas słowa przycinany do zera dopiero na końcu). Koniec słowa to
 * początek następnego, a dla ostatniego czas ostatniego tokenu + 0,3 s, nie
 * dalej niż `utterance_end`.
 */
[[nodiscard]] std::vector<Word> words_from_tokens(std::span<const std::string> tokens,
                                                  std::span<const float> times, Millis offset,
                                                  Timecode utterance_end);

/** Podział słów jednej wypowiedzi na bloki napisów mieszczące się w limitach. */
[[nodiscard]] std::vector<Cue> make_cues(std::span<const Word> words, const CueLimits& limits = {});

// ── formaty plików ──────────────────────────────────────────────────────────

/** Format pliku napisów: nagłówek i zapis jednego bloku. */
template <typename F>
concept SubtitleFormat = requires(const F f, std::ostream& os, std::size_t index, const Cue& cue) {
    { F::extension } -> std::convertible_to<std::string_view>;
    { f.header(os) } -> std::same_as<void>;
    { f.cue(os, index, cue) } -> std::same_as<void>;
};

struct SrtFormat {
    static constexpr std::string_view extension = ".srt";
    void header(std::ostream&) const {}
    void cue(std::ostream& os, std::size_t index, const Cue& cue) const;
};

struct VttFormat {
    static constexpr std::string_view extension = ".vtt";
    void header(std::ostream& os) const;
    void cue(std::ostream& os, std::size_t index, const Cue& cue) const;
};

/** Zwykły tekst z czasem początku: [0:12] Hello there. */
struct TxtFormat {
    static constexpr std::string_view extension = ".txt";
    void header(std::ostream&) const {}
    void cue(std::ostream& os, std::size_t index, const Cue& cue) const;
};

static_assert(SubtitleFormat<SrtFormat> && SubtitleFormat<VttFormat> && SubtitleFormat<TxtFormat>);

using AnyFormat = std::variant<SrtFormat, VttFormat, TxtFormat>;

/** Format z nazwy ("srt", "vtt", "txt"). */
[[nodiscard]] std::expected<AnyFormat, std::string> format_from_name(std::string_view name);
/** Format z rozszerzenia pliku. */
[[nodiscard]] std::expected<AnyFormat, std::string> format_from_path(const std::filesystem::path& path);

/** Cały plik naraz (np. w testach). */
template <SubtitleFormat F>
void write_all(std::ostream& os, const F& format, std::span<const Cue> cues) {
    format.header(os);
    std::size_t index = 1;
    for (const auto& c : cues) format.cue(os, index++, c);
}

/**
 * Zapis na bieżąco: każdy blok trafia do pliku od razu (opróżnienie bufora),
 * więc plik jest poprawny także po przerwaniu programu.
 */
class SubtitleFile {
public:
    static std::expected<SubtitleFile, std::string> open(const std::filesystem::path& path, AnyFormat format);

    void write(const Cue& cue);
    [[nodiscard]] std::size_t count() const { return index_ - 1; }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    SubtitleFile(std::filesystem::path path, std::unique_ptr<std::ofstream> out, AnyFormat format)
        : path_{std::move(path)}, out_{std::move(out)}, format_{format} {}

    std::filesystem::path path_;
    std::unique_ptr<std::ofstream> out_;
    AnyFormat format_;
    std::size_t index_ = 1;
};

}  // namespace livesubs
