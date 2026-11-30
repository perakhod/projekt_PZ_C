#pragma once
// Układ napisów na żywo w stylu „roll-up” (jak napisy na żywo w telewizji):
// słowo raz postawione w wierszu zostaje na swoim miejscu, nowe słowa
// dopisywane są na końcu, pełny wiersz odjeżdża w górę. Wcześniej tekst był
// za każdym razem łamany od nowa i wyśrodkowany, więc przy każdym słowie
// wszystko się przesuwało i nie dało się czytać.
//
// Każde słowo pamięta, kiedy się pojawiło: okno rysuje je wtedy wyróżnione
// (styl karaoke: najnowsze słowa żółte, gasnące do bieli).
//
// Moduł nie zależy od systemu: szerokość słów podaje funkcja mierząca
// (DirectWrite w oknie napisów, ImGui w oknie programu, stała w testach).
//
// Zagadnienia C++: std::chrono (czas pojawienia się słów, animacje),
// std::function, zakresy (std::ranges::mismatch), std::deque.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace livesubs {

using SteadyClock = std::chrono::steady_clock;

struct CaptionWord {
    std::string text;
    float width = 0;
    SteadyClock::time_point appeared{};  // pierwsze pojawienie się (karaoke, wjazd)
    bool final = false;                  // zdanie już zakończone
};

struct CaptionLine {
    std::vector<CaptionWord> words;
    float width = 0;
};

class CaptionBoard {
public:
    /** Szerokość słowa (bez spacji) w jednostkach rysowania. */
    using Measure = std::function<float(std::string_view)>;

    struct Layout {
        float max_width = 600;   // szerokość wiersza
        float space = 8;         // szerokość odstępu między słowami
        std::size_t lines = 2;   // widoczne wiersze
        /** Nowe zdanie zaczyna nowy wiersz, gdy bieżący jest zajęty ponad tyle. */
        float new_line_fill = 0.6f;
    };

    CaptionBoard(Layout layout, Measure measure);

    /** Tekst bieżącego zdania (cały, od początku). */
    void partial(std::string_view text, SteadyClock::time_point now);
    /** Zdanie zakończone. */
    void final(std::string_view text, SteadyClock::time_point now);
    void clear();

    /**
     * Wiersze do narysowania: ostatnie `layout.lines` oraz (w czasie animacji)
     * jeden nad nimi, który właśnie odjeżdża.
     */
    [[nodiscard]] const std::deque<CaptionLine>& lines() const { return lines_; }
    /** Ile wierszy odjechało w górę od początku; zmiana = animacja przewinięcia. */
    [[nodiscard]] std::uint64_t scrolled() const { return scrolled_; }
    [[nodiscard]] SteadyClock::time_point last_scroll() const { return last_scroll_; }
    [[nodiscard]] SteadyClock::time_point last_change() const { return last_change_; }
    [[nodiscard]] const Layout& layout() const { return layout_; }

private:
    void set_utterance(std::string_view text, SteadyClock::time_point now, bool final);
    void append(CaptionWord word, SteadyClock::time_point now);
    void pop_word();

    Layout layout_;
    Measure measure_;
    std::deque<CaptionLine> lines_;
    std::vector<CaptionWord> current_;   // słowa bieżącego zdania (są na końcu lines_)
    std::uint64_t scrolled_ = 0;
    SteadyClock::time_point last_scroll_{};
    SteadyClock::time_point last_change_{};
};

/**
 * Słowa zdania z chwilą pojawienia się (dla widoku bez układu, np. lista w
 * oknie programu): wspólny początek ze starą wersją zachowuje stare chwile,
 * słowo na tym samym miejscu (urosło, poprawione) też, nowe dostają `now`.
 */
void update_words(std::vector<CaptionWord>& words, std::string_view text, SteadyClock::time_point now);

/**
 * Wyróżnienie słowa w stylu karaoke: 1 zaraz po pojawieniu się, liniowo do 0
 * po `fade`. Okno miesza kolor wyróżnienia z normalnym w tej proporcji.
 */
[[nodiscard]] float highlight(SteadyClock::time_point appeared, SteadyClock::time_point now,
                              std::chrono::milliseconds fade = std::chrono::milliseconds{700});

/** Płynne przejście 0 -> 1 (ease-out) dla animacji przewijania. */
[[nodiscard]] float ease_out(float t);

}  // namespace livesubs
