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
