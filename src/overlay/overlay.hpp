#pragma once
// Napisy na ekranie: okno bez ramki u dołu ekranu, zawsze na wierzchu,
// przezroczyste dla myszy (klika się przez nie w film), jak napisy w
// telewizji. Działa we własnym wątku z pętlą komunikatów Windows; tekst
// rysuje Direct2D + DirectWrite (część systemu, bez dodatkowych bibliotek).
//
// Zagadnienia C++: std::jthread i std::stop_token, std::expected (błąd
// utworzenia okna przekazany z wątku interfejsu przez std::promise),
// std::chrono (chowanie po ciszy).

#include <chrono>
#include <expected>
#include <memory>
#include <string>

namespace livesubs {

class Overlay {
public:
    struct Options {
        int font_px = 32;                       // wielkość liter (przy 100 % skalowania)
        int lines = 2;                          // najwięcej wierszy na ekranie
        std::chrono::milliseconds hide_after{4000};  // ukryj po tylu ms bez nowych słów
    };

    /** Tworzy okno (we własnym wątku); błąd, gdy system go nie obsługuje. */
    static std::expected<Overlay, std::string> open(Options options);

    Overlay(Overlay&&) noexcept;
    Overlay& operator=(Overlay&&) noexcept;
    ~Overlay();

    /** Zdanie w trakcie (zastępuje poprzedni tekst w trakcie). */
    void show_partial(std::string text);
    /** Zdanie zakończone. */
    void show_final(std::string text);

private:
    struct Impl;
    explicit Overlay(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace livesubs
