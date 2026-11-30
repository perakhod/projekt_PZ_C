#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>
#include <vector>

#include "subtitles.hpp"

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

// koniec ostatniego słowa nie wychodzi poza wypowiedź
TEST_CASE("last word does not end after the utterance", "[subtitles]") {
    const std::vector<std::string> tokens{W + "end"};
    const std::vector<float> times{0.95f};
    const auto words = words_from_tokens(tokens, times, 0ms, "00:00:01,000"_tc);
    REQUIRE(words.size() == 1);
    CHECK(words[0].end == "00:00:01,000"_tc);
}

// ujemne przesunięcie (opóźnienie modelu) działa przed przycięciem do zera
TEST_CASE("negative offset (model onset) applies before clamping to zero", "[subtitles]") {
    const std::vector<std::string> tokens{W + "a", W + "b"};
    const std::vector<float> times{0.2f, 1.0f};
    const auto words = words_from_tokens(tokens, times, -410ms, "00:00:05,000"_tc);
    REQUIRE(words.size() == 2);
    CHECK(words[0].start == Timecode{});              // 0,2 - 0,41 < 0 -> 0
    CHECK(words[1].start == "00:00:00,590"_tc);       // 1,0 - 0,41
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

// długa wypowiedź dzielona po czasie
TEST_CASE("long utterance split by duration", "[subtitles]") {
    const auto words = words_every({"a", "b", "c", "d", "e", "f"}, 2000ms);
    CueLimits limits;
    limits.max_duration = 5000ms;
    for (const auto& c : make_cues(words, limits)) CHECK(c.end - c.start <= 5000ms);
}

// krótki blok przedłużony do minimum
TEST_CASE("short cue extended to the minimum", "[subtitles]") {
    const std::vector<Word> words{{"hi", "00:00:01,000"_tc, "00:00:01,100"_tc}};
    const auto cues = make_cues(words);
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].end - cues[0].start == 700ms);
    CHECK(cues[0].text == "Hi");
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

// format z nazwy i rozszerzenia
TEST_CASE("format from name and extension", "[subtitles][formats]") {
    CHECK(std::holds_alternative<SrtFormat>(*format_from_path("film.SRT")));
    CHECK(std::holds_alternative<VttFormat>(*format_from_path("a/b/c.vtt")));
    CHECK(std::holds_alternative<TxtFormat>(*format_from_name("txt")));
    CHECK_FALSE(format_from_path("film.mp4").has_value());
    CHECK_FALSE(format_from_path("bez_rozszerzenia").has_value());
}

// plik napisów zapisywany na bieżąco
TEST_CASE("subtitle file written as it goes", "[subtitles][formats]") {
    const auto path = std::filesystem::temp_directory_path() / "livesubs_test.srt";
    {
        auto file = SubtitleFile::open(path, SrtFormat{});
        REQUIRE(file.has_value());
        file->write({"00:00:00,000"_tc, "00:00:01,000"_tc, "First"});
        // bez zamykania: zawartość już jest na dysku
        std::ifstream in{path};
        const std::string content{std::istreambuf_iterator<char>{in}, {}};
        CHECK(content.starts_with("1\n00:00:00,000 --> 00:00:01,000\nFirst"));
        file->write({"00:00:01,000"_tc, "00:00:02,000"_tc, "Second"});
        CHECK(file->count() == 2);
    }
    std::filesystem::remove(path);
    CHECK_FALSE(SubtitleFile::open("/nie/ma/takiego/katalogu/x.srt", SrtFormat{}).has_value());
}
