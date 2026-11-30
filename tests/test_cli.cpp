#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "cli.hpp"

using namespace livesubs;

namespace {

std::expected<Command, std::string> parse(std::vector<std::string> args) { return parse_command_line(args); }

}  // namespace

// domyślnie: dźwięk komputera, bez pliku
TEST_CASE("defaults: computer audio, no file", "[cli]") {
    const auto cmd = parse({});
    REQUIRE(cmd.has_value());
    CHECK(cmd->action == Action::run);
    CHECK(std::holds_alternative<LoopbackInput>(cmd->options.input));
    CHECK_FALSE(cmd->options.output.has_value());
    CHECK(cmd->options.threads == 2);
    CHECK(cmd->options.limits.max_line_chars == 42);
}

// pomoc, wersja, lista urządzeń
TEST_CASE("help, version, device list", "[cli]") {
    CHECK(parse({"-h"})->action == Action::help);
    CHECK(parse({"--help"})->action == Action::help);
    CHECK(parse({"--version"})->action == Action::version);
    CHECK(parse({"-L"})->action == Action::list_devices);
    CHECK(help_text().contains("--source"));
    CHECK(help_text().contains("Przykłady"));
}

// plik wejściowy ustawia źródło
TEST_CASE("input file sets the source", "[cli]") {
    const auto cmd = parse({"-i", "wyklad.mp3", "--realtime", "-o", "out.vtt"});
    REQUIRE(cmd.has_value());
    const auto* file = std::get_if<FileInput>(&cmd->options.input);
    REQUIRE(file != nullptr);
    CHECK(file->path == "wyklad.mp3");
    CHECK(file->realtime);
    CHECK(cmd->options.output == std::filesystem::path{"out.vtt"});
}

// mikrofon z numerem urządzenia
TEST_CASE("microphone with a device number", "[cli]") {
    const auto cmd = parse({"--source", "mic", "--device", "3"});
    REQUIRE(cmd.has_value());
    const auto* mic = std::get_if<MicrophoneInput>(&cmd->options.input);
    REQUIRE(mic != nullptr);
    CHECK(mic->device == 3u);
}

// błędne opcje dają czytelny komunikat
TEST_CASE("bad options give a readable message", "[cli]") {
    CHECK(parse({"--source", "radio"}).error().contains("radio"));
    CHECK(parse({"--source", "file"}).error().contains("--input"));
    CHECK(parse({"--source", "mic", "-i", "x.wav"}).error().contains("--input"));
    CHECK(parse({"--threads", "0"}).error().contains("threads"));
    CHECK(parse({"--pause", "9"}).error().contains("pause"));
    CHECK(parse({"-o", "napisy.doc"}).error().contains("doc"));
    CHECK(parse({"--format", "ass"}).error().contains("ass"));
    CHECK(parse({"--device", "-1"}).has_value() == false);
    CHECK_FALSE(parse({"--nieznana"}).has_value());
}

// format podany wprost wygrywa z rozszerzeniem
TEST_CASE("explicit format wins over the extension", "[cli]") {
    const auto cmd = parse({"-o", "napisy.dat", "--format", "srt"});
    REQUIRE(cmd.has_value());
    CHECK(cmd->options.format == "srt");
}

// zakończenie po czasie
TEST_CASE("stop after a time limit", "[cli]") {
    using namespace std::chrono_literals;
    const auto cmd = parse({"--stop-after", "90"});
    REQUIRE(cmd.has_value());
    CHECK(cmd->options.stop_after == 90s);
    CHECK_FALSE(parse({}).value().options.stop_after.has_value());
    CHECK_FALSE(parse({"--stop-after", "0"}).has_value());
}

// napisy na ekranie
TEST_CASE("subtitles on screen", "[cli]") {
    const auto cmd = parse({"--overlay", "--font-size", "40", "--lines", "3"});
    REQUIRE(cmd.has_value());
    CHECK(cmd->options.overlay);
    CHECK(cmd->options.font_px == 40);
    CHECK(cmd->options.overlay_lines == 3);
    CHECK_FALSE(parse({}).value().options.overlay);
    CHECK_FALSE(parse({"--lines", "9"}).has_value());
    CHECK_FALSE(parse({"--font-size", "4"}).has_value());
}

// szybszy model
TEST_CASE("faster model", "[cli]") {
    CHECK(parse({"--fast"}).value().options.fast);
    CHECK_FALSE(parse({}).value().options.fast);
    CHECK_FALSE(parse({"--fast", "--model", "x"}).has_value());
}
