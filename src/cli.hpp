#pragma once
// Opcje wiersza poleceń (Boost.Program_options).
//
// Zagadnienia C++: biblioteka Boost (program_options), std::expected (błąd
// zamiast wyjątku na zewnątrz), std::variant (rodzaj wejścia), literały
// napisowe surowe (R"(...)") w tekście pomocy.

#include <chrono>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

#include "audio.hpp"
#include "subtitles.hpp"

namespace livesubs {

struct Options {
    InputSpec input = LoopbackInput{};
    std::optional<std::filesystem::path> model_dir;  // brak = domyślny (patrz main)
    std::optional<std::filesystem::path> output;
    std::optional<std::string> format;  // srt | vtt | txt; brak = z rozszerzenia pliku
    int threads = 2;
    double pause = 0.6;
    std::optional<int> onset_ms;  // brak = wartość zmierzona dla modelu
    std::optional<std::chrono::seconds> stop_after;  // zakończ po tylu sekundach pracy
    CueLimits limits;
    bool color = true;
    bool timestamps = true;
    bool partial = true;
    bool verbose = false;
    bool overlay = false;     // napisy na ekranie zamiast w konsoli
    bool fast = false;        // model z wyprzedzeniem 80 ms (słowa wcześniej)
    bool gpu = false;         // karta graficzna (DirectML)
    bool refine = true;       // drugie przejście (Parakeet) dla zakończonych zdań, jeśli jest model
    std::optional<std::filesystem::path> refine_model;  // brak = models/<kRefinerModel>
    int font_px = 32;         // wielkość liter napisów na ekranie
    int overlay_lines = 2;    // wiersze napisów na ekranie
};

enum class Action { run, help, version, list_devices };

struct Command {
    Action action = Action::run;
    Options options;
};

/** Argumenty bez nazwy programu (argv[1..]). */
[[nodiscard]] std::expected<Command, std::string> parse_command_line(std::span<const std::string> args);

/** Tekst dla -h / --help. */
[[nodiscard]] std::string help_text();

}  // namespace livesubs
