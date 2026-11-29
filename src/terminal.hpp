#pragma once
// Napisy w terminalu: bieżąca wypowiedź nadpisywana w jednej linii, gotowe
// zdania drukowane z czasem.

#include <cstddef>
#include <string_view>

#include "timecode.hpp"

namespace livesubs {

class Terminal {
public:
    struct Options {
        bool color = true;
        bool timestamps = true;
        bool partial = true;  // pokazywać tekst jeszcze niezakończonej wypowiedzi
    };

    explicit Terminal(Options options);
    ~Terminal();
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    /** Tekst w trakcie wypowiedzi (nadpisuje poprzedni). */
    void partial(std::string_view text);
    /** Zakończona wypowiedź. */
    void final_line(Timecode at, std::string_view text);
    /** Usuwa linię z tekstem częściowym. */
    void clear_partial();

    /** Wyjście to konsola (a nie plik lub potok)? */
    [[nodiscard]] bool interactive() const { return interactive_; }

private:
    [[nodiscard]] std::size_t width() const;

    Options options_;
    bool interactive_ = false;
    bool partial_shown_ = false;
};

/** Konsola Windows: UTF-8 i sekwencje ANSI (kolory, czyszczenie linii). */
void setup_console();

}  // namespace livesubs
