#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <string>
#include <vector>

#include "overlay/captions.hpp"

using namespace livesubs;
using namespace std::chrono_literals;

namespace {

/** Każdy znak 10 jednostek, odstęp 10; wiersz domyślnie 100 (mieszczą się np. dwa słowa po 4 litery). */
CaptionBoard board(std::size_t lines = 2, float width = 100.0f) {
    return CaptionBoard{{width, 10.0f, lines, 0.6f}, [](std::string_view w) { return 10.0f * static_cast<float>(w.size()); }};
}

std::vector<std::string> line_words(const CaptionLine& l) {
    std::vector<std::string> out;
    for (const auto& w : l.words) out.push_back(w.text);
    return out;
}

}  // namespace

// słowa dopisywane na końcu, wcześniejsze stoją w miejscu
TEST_CASE("new words are appended, placed words stay put", "[captions]") {
    auto b = board(2, 300.0f);
    const auto t0 = SteadyClock::now();
    b.partial("the cat", t0);
    REQUIRE(b.lines().size() == 1);
    CHECK(line_words(b.lines()[0]) == std::vector<std::string>{"The", "cat"});  // wielka litera na początku zdania
    b.partial("the cat sat", t0 + 100ms);
    CHECK(line_words(b.lines()[0]) == std::vector<std::string>{"The", "cat", "sat"});
    // „The” i „cat” nie zostały postawione od nowa: chwila pojawienia się bez zmian
    CHECK(b.lines()[0].words[0].appeared == t0);
    CHECK(b.lines()[0].words[2].appeared == t0 + 100ms);
}

// pełny wiersz: następne słowo w nowym, najstarszy wiersz odjeżdża
TEST_CASE("full line: next word on a new line, oldest line scrolls away", "[captions]") {
    auto b = board(2);
    const auto t = SteadyClock::now();
    b.partial("aaaa bbbb cccc", t);          // 40+10+40 = 90, trzecie słowo już nie mieści się w 100
    REQUIRE(b.lines().size() == 2);
    CHECK(line_words(b.lines()[0]) == std::vector<std::string>{"Aaaa", "bbbb"});
    b.partial("aaaa bbbb cccc dddd eeee ffff gggg", t + 1s);
    // widoczne 2 wiersze + 1 odjeżdżający
    CHECK(b.lines().size() == 3);
    CHECK(b.scrolled() == 1);
    CHECK(b.last_scroll() == t + 1s);
    CHECK(line_words(b.lines().back()) == std::vector<std::string>{"gggg"});
    for (const auto& l : b.lines()) CHECK(l.width <= 100.0f);
}
