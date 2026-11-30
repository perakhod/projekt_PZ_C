#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <string>
#include <vector>

#include "captions.hpp"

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

// poprawione ostatnie słowo: reszta zostaje, chwila pojawienia się też
TEST_CASE("revised last word keeps the rest and its appearance time", "[captions]") {
    auto b = board(2, 300.0f);
    const auto t0 = SteadyClock::now();
    b.partial("i want to hel", t0);
    b.partial("i want to help you", t0 + 200ms);
    const auto& words = b.lines().back().words;
    REQUIRE(words.size() == 5);
    CHECK(words[0].text == "I");          // zaimek wielką literą
    CHECK(words[3].text == "help");
    CHECK(words[3].appeared == t0);       // to samo miejsce w zdaniu: nie mruga od nowa
    CHECK(words[4].appeared == t0 + 200ms);
}

// zdanie zakończone przygaszone, nowe od nowego wiersza gdy stary pełny
TEST_CASE("finished sentence dimmed, next one on a new line when the old is full", "[captions]") {
    auto b = board();
    const auto t = SteadyClock::now();
    b.final("hello there friends", t);    // każde słowo w osobnym wierszu; ostatni „friends” = 70 (> 60 % ze 100)
    for (const auto& l : b.lines()) {
        for (const auto& w : l.words) CHECK(w.final);
    }
    const auto before = b.lines().size();
    b.partial("ok", t + 1s);
    CHECK(b.lines().size() >= before);    // nowe zdanie: nowy wiersz
    CHECK(b.lines().back().words.size() == 1);
    CHECK(b.lines().back().words[0].text == "Ok");
    CHECK_FALSE(b.lines().back().words[0].final);
}

// krótkie zdanie po krótkim dzieli wiersz
TEST_CASE("short sentence after a short one shares the line", "[captions]") {
    auto b = board();
    const auto t = SteadyClock::now();
    b.final("yes", t);                    // 30 z 100: wiersz niepełny
    b.partial("no", t + 1s);
    REQUIRE(b.lines().size() == 1);
    CHECK(line_words(b.lines()[0]) == std::vector<std::string>{"Yes", "No"});
}

// cofnięcie słów zdejmuje je z końca
TEST_CASE("withdrawn words are removed from the end", "[captions]") {
    auto b = board();
    const auto t = SteadyClock::now();
    b.partial("aaaa bbbb cccc dddd", t);
    b.partial("aaaa bbbb", t + 100ms);    // model zmienił zdanie: dwa ostatnie słowa znikają
    REQUIRE(b.lines().size() == 1);
    CHECK(line_words(b.lines()[0]) == std::vector<std::string>{"Aaaa", "bbbb"});
    CHECK_THAT(b.lines()[0].width, Catch::Matchers::WithinAbs(90.0, 1e-4));
}

// karaoke i płynność
TEST_CASE("karaoke highlight and easing", "[captions]") {
    const auto t = SteadyClock::now();
    CHECK(highlight(t, t) == 1.0f);
    CHECK_THAT(highlight(t, t + 350ms), Catch::Matchers::WithinAbs(0.5, 0.01));
    CHECK(highlight(t, t + 2s) == 0.0f);
    CHECK(ease_out(0.0f) == 0.0f);
    CHECK(ease_out(1.0f) == 1.0f);
    CHECK(ease_out(0.5f) > 0.5f);  // szybko na początku, łagodnie na końcu
    std::vector<CaptionWord> words;
    update_words(words, "one two", t);
    update_words(words, "one two three", t + 1s);
    REQUIRE(words.size() == 3);
    CHECK(words[0].appeared == t);
    CHECK(words[2].appeared == t + 1s);
}
