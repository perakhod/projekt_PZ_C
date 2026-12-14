#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>
#include <vector>

#include "subtitles/subtitles.hpp"

using namespace livesubs;
using namespace livesubs::literals;
using namespace std::chrono_literals;

namespace {

const std::string W = "\xE2\x96\x81";  // „▁”: początek słowa w BPE

std::vector<Word> words_every(std::initializer_list<const char*> texts, Millis step) {
    std::vector<Word> out;
    Timecode t;
    for (const char* s : texts) {
        out.push_back({s, t, t + step});
        t = t + step;
    }
    return out;
}

}  // namespace

// słowa z tokenów BPE
TEST_CASE("words from BPE tokens", "[subtitles]") {
    const std::vector<std::string> tokens{W + "he", "llo", W + "wor", "ld", W + "again"};
    const std::vector<float> times{0.10f, 0.20f, 0.50f, 0.60f, 1.00f};
    const auto words = words_from_tokens(tokens, times, 10'000ms, "00:00:20,000"_tc);
    REQUIRE(words.size() == 3);
    CHECK(words[0].text == "hello");
    CHECK(words[0].start == "00:00:10,100"_tc);
    CHECK(words[0].end == words[1].start);  // koniec słowa = początek następnego
    CHECK(words[1].text == "world");
    CHECK(words[2].end == "00:00:11,300"_tc);  // ostatnie: +0,3 s
}

// bloki napisów mieszczą się w limitach
TEST_CASE("cues fit the limits", "[subtitles]") {
    const auto words = words_every({"one", "two", "three", "four", "five", "six", "seven", "eight"}, 500ms);
    CueLimits limits;
    limits.max_line_chars = 12;
    limits.max_lines = 1;
    const auto cues = make_cues(words, limits);
    REQUIRE(cues.size() >= 3);
    for (const auto& c : cues) {
        CHECK(c.text.size() <= 12);
        CHECK(c.start < c.end);
    }
    CHECK(cues.front().text == "One two");
    CHECK(cues[1].text == "three four");  // dalszy ciąg tej samej wypowiedzi: bez wielkiej litery
    // kolejne bloki nie nachodzą na siebie
    for (std::size_t i = 1; i < cues.size(); ++i) CHECK(cues[i - 1].end <= cues[i].start);
}

// zapis SRT, WebVTT i tekstu
TEST_CASE("writes SRT, WebVTT and text", "[subtitles][formats]") {
    const std::vector<Cue> cues{{"00:00:01,000"_tc, "00:00:02,500"_tc, "Hello there"},
                                {"00:01:00,000"_tc, "00:01:01,000"_tc, "Two\nlines"}};
    std::ostringstream srt, vtt, txt;
    write_all(srt, SrtFormat{}, cues);
    write_all(vtt, VttFormat{}, cues);
    write_all(txt, TxtFormat{}, cues);
    CHECK(srt.str() ==
          "1\n00:00:01,000 --> 00:00:02,500\nHello there\n\n"
          "2\n00:01:00,000 --> 00:01:01,000\nTwo\nlines\n\n");
    CHECK(vtt.str() ==
          "WEBVTT\n\n"
          "00:00:01.000 --> 00:00:02.500\nHello there\n\n"
          "00:01:00.000 --> 00:01:01.000\nTwo\nlines\n\n");
    CHECK(txt.str() == "[0:01] Hello there\n[1:00] Two lines\n");
}

// odtwarzanie pliku: na ekranie tylko słowa, które już padły
TEST_CASE("only words already spoken are shown during playback", "[subtitles][playback]") {
    const std::vector<Word> words{{"Hello", "00:00:01,000"_tc, "00:00:01,400"_tc},
                                  {"there.", "00:00:01,500"_tc, "00:00:02,000"_tc}};
    CHECK(spoken_words(words, "00:00:00,900"_tc) == 0);
    CHECK(spoken_words(words, "00:00:01,000"_tc) == 1);
    CHECK(spoken_words(words, "00:00:01,499"_tc) == 1);
    CHECK(spoken_words(words, "00:00:05,000"_tc) == 2);
}
