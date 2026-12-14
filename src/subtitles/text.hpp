#pragma once
// Obróbka rozpoznanego tekstu: podział na słowa, wielkie litery, łamanie
// wierszy napisów.
//
// Zagadnienia C++: zakresy (std::views::split, filter, transform,
// std::ranges::to), koncepty (std::ranges::input_range), widoki.

#include <concepts>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace livesubs::text {

/** Słowa oddzielone białymi znakami (puste pomijane). */
[[nodiscard]] std::vector<std::string> split_words(std::string_view s);

/**
 * Tekst z modelu (małe litery, bez interpunkcji) w postaci do czytania:
 * pierwsza litera wielka, samodzielne „i” jako „I” („i'm” -> „I'm”),
 * pojedyncze spacje.
 */
[[nodiscard]] std::string sentence_case(std::string_view s);

/** Jak sentence_case, ale bez wielkiej litery na początku (dalszy ciąg zdania). */
[[nodiscard]] std::string continuation_case(std::string_view s);

/** Polska forma liczebnika: 1 zdanie, 2 zdania, 5 zdań, 22 zdania, 12 zdań. */
[[nodiscard]] std::string plural(long long n, std::string_view one, std::string_view few, std::string_view many);

/** Łamanie zachłanne na wiersze najwyżej `width` znaków (dłuższe słowo zostaje całe). */
[[nodiscard]] std::vector<std::string> wrap(std::string_view s, std::size_t width);

/** Liczba znaków UTF-8 (nie bajtów): do limitów długości wiersza. */
[[nodiscard]] std::size_t utf8_length(std::string_view s);

/** Złączenie elementów dowolnego zakresu napisów separatorem. */
template <std::ranges::input_range R>
    requires std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>
[[nodiscard]] std::string join(R&& parts, std::string_view sep) {
    std::string out;
    bool first = true;
    for (std::string_view p : parts) {
        if (!first) out += sep;
        out += p;
        first = false;
    }
    return out;
}

}  // namespace livesubs::text
