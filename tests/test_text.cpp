#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>
#include <vector>

#include "subtitles/text.hpp"

using namespace livesubs;

// podział na słowa pomija nadmiarowe odstępy
TEST_CASE("word split skips extra spaces", "[text]") {
    CHECK(text::split_words("  hello \t world  ") == std::vector<std::string>{"hello", "world"});
    CHECK(text::split_words("").empty());
    CHECK(text::split_words("   ").empty());
}

// wielkie litery w tekście z modelu
TEST_CASE("capitalisation of model text", "[text]") {
    CHECK(text::sentence_case("i think i'm fine") == "I think I'm fine");
    CHECK(text::sentence_case("  what   did i say ") == "What did I say");
    // tekst już z wielkimi literami (Parakeet): bez zmian, także mała litera na początku
    CHECK(text::sentence_case("no, I don't have it.") == "no, I don't have it.");
    CHECK(text::sentence_case("") == "");
    // „i” w środku słowa zostaje
    CHECK(text::sentence_case("it is in italy") == "It is in italy");
}
