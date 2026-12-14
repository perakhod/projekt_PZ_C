#pragma once
// Czas w napisach: chwila na osi nagrania z dokładnością do milisekundy.
//
// Zagadnienia C++: std::chrono (durations, hh_mm_ss, round), porównywanie
// (operator<=> = default), literał zdefiniowany przez użytkownika ("..."_tc)
// sprawdzany w czasie kompilacji (consteval).

#include <chrono>
#include <compare>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace livesubs {

using Millis = std::chrono::milliseconds;
using Seconds = std::chrono::duration<double>;

class Timecode {
public:
    constexpr Timecode() = default;
    // ujemny czas (np. po korekcie opóźnienia modelu) przycinany do zera
    constexpr explicit Timecode(Millis ms) : ms_{ms < Millis::zero() ? Millis::zero() : ms} {}

    static constexpr Timecode from_seconds(double s) {
        return Timecode{std::chrono::round<Millis>(Seconds{s})};
    }

    [[nodiscard]] constexpr Millis millis() const { return ms_; }
    [[nodiscard]] constexpr double seconds() const { return Seconds{ms_}.count(); }

    /** 01:02:03,456 (SubRip) */
    [[nodiscard]] std::string srt() const;
    /** 01:02:03.456 (WebVTT) */
    [[nodiscard]] std::string vtt() const;
    /** 2:03 albo 1:02:03, do wyświetlania w oknie i pliku TXT */
    [[nodiscard]] std::string clock() const;

    /** "HH:MM:SS,mmm" lub "HH:MM:SS.mmm" */
    static std::expected<Timecode, std::string> parse(std::string_view text);

    constexpr auto operator<=>(const Timecode&) const = default;

    constexpr Timecode operator+(Millis d) const { return Timecode{ms_ + d}; }
    constexpr Timecode operator-(Millis d) const { return Timecode{ms_ - d}; }
    friend constexpr Millis operator-(Timecode a, Timecode b) { return a.ms_ - b.ms_; }

private:
    Millis ms_{0};
};

namespace detail {

/** Analiza "HH:MM:SS,mmm" bez wyjątków i alokacji, więc używalna w consteval. */
constexpr std::optional<Millis> parse_timecode(std::string_view s) {
    if (s.size() != 12 || s[2] != ':' || s[5] != ':' || (s[8] != ',' && s[8] != '.')) {
        return std::nullopt;
    }
    auto number = [&](std::size_t pos, std::size_t len) -> std::optional<std::int64_t> {
        std::int64_t v = 0;
        for (std::size_t i = pos; i < pos + len; ++i) {
            if (s[i] < '0' || s[i] > '9') return std::nullopt;
            v = v * 10 + (s[i] - '0');
        }
        return v;
    };
    const auto h = number(0, 2), m = number(3, 2), sec = number(6, 2), ms = number(9, 3);
    if (!h || !m || !sec || !ms || *m > 59 || *sec > 59) return std::nullopt;
    using namespace std::chrono;
    return duration_cast<Millis>(hours{*h} + minutes{*m} + seconds{*sec} + Millis{*ms});
}

}  // namespace detail

namespace literals {

/** "00:01:02,500"_tc — błędny zapis jest błędem kompilacji. */
consteval Timecode operator""_tc(const char* text, std::size_t len) {
    const auto ms = detail::parse_timecode(std::string_view{text, len});
    if (!ms) throw "niepoprawny kod czasu, oczekiwano HH:MM:SS,mmm";  // w consteval: błąd kompilacji
    return Timecode{*ms};
}

}  // namespace literals

}  // namespace livesubs
