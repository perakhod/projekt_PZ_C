#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>
#include <vector>

#include "text.hpp"

using namespace livesubs;

TEST_CASE("podział na słowa pomija nadmiarowe odstępy", "[text]") {
    CHECK(text::split_words("  hello \t world  ") == std::vector<std::string>{"hello", "world"});
    CHECK(text::split_words("").empty());
    CHECK(text::split_words("   ").empty());
}

TEST_CASE("wielkie litery w tekście z modelu", "[text]") {
    CHECK(text::sentence_case("i think i'm fine") == "I think I'm fine");
    CHECK(text::sentence_case("  what   did i say ") == "What did I say");
    CHECK(text::sentence_case("") == "");
    // „i” w środku słowa zostaje
    CHECK(text::sentence_case("it is in italy") == "It is in italy");
}

TEST_CASE("łamanie wierszy", "[text]") {
    const auto lines = text::wrap("the quick brown fox jumps over the lazy dog", 15);
    CHECK(lines == std::vector<std::string>{"the quick brown", "fox jumps over", "the lazy dog"});
    for (const auto& l : lines) CHECK(text::utf8_length(l) <= 15);
    // słowo dłuższe niż wiersz nie jest cięte
    CHECK(text::wrap("supercalifragilistic", 5) == std::vector<std::string>{"supercalifragilistic"});
}

TEST_CASE("długość w znakach, nie bajtach", "[text]") {
    CHECK(text::utf8_length("zażółć") == 6);
    CHECK(text::utf8_length("abc") == 3);
}

TEST_CASE("join dla różnych zakresów", "[text]") {
    const std::array<std::string_view, 3> parts{"a", "b", "c"};
    CHECK(text::join(parts, ", ") == "a, b, c");
    CHECK(text::join(std::vector<std::string>{}, "-") == "");
}

TEST_CASE("dalszy ciąg zdania bez wielkiej litery", "[text]") {
    CHECK(text::continuation_case("and then i left") == "and then I left");
}

TEST_CASE("polskie formy liczebników", "[text]") {
    CHECK(text::plural(1, "zdanie", "zdania", "zdań") == "1 zdanie");
    CHECK(text::plural(3, "zdanie", "zdania", "zdań") == "3 zdania");
    CHECK(text::plural(5, "zdanie", "zdania", "zdań") == "5 zdań");
    CHECK(text::plural(12, "zdanie", "zdania", "zdań") == "12 zdań");
    CHECK(text::plural(22, "zdanie", "zdania", "zdań") == "22 zdania");
    CHECK(text::plural(0, "zdanie", "zdania", "zdań") == "0 zdań");
}
