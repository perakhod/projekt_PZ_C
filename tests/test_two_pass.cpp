// Drugie przejście (two_pass.hpp) z atrapami obu modeli: wybór słów zdania,
// historia dźwięku i zastępowanie zakończonych zdań.
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "two_pass.hpp"

using namespace livesubs;
using namespace livesubs::literals;
using namespace std::chrono_literals;

namespace {

Word word(std::string text, Timecode start, Timecode end) { return {std::move(text), start, end}; }

/** Pierwsze przejście: każde 1 s dźwięku to zakończone zdanie „one two”. */
struct FakeFirst {
    std::size_t samples = 0;
    void accept(std::span<const float> s) { samples += s.size(); }
    std::vector<RecognitionEvent> poll() {
        if (samples % kSampleRate != 0) return {PartialText{"one"}};
        const auto end = audio_time();
        return {FinalUtterance{{word("one", end - 900ms, end - 600ms), word("two", end - 500ms, end - 200ms)}}};
    }
    std::vector<RecognitionEvent> finish() { return {}; }
    [[nodiscard]] Timecode audio_time() const { return Timecode::from_seconds(static_cast<double>(samples) / kSampleRate); }
};

/** Drugie przejście: słowa w stałych miejscach fragmentu (od jego początku). */
struct FakeSecond {
    std::vector<Word> pattern;  // czasy względem początku fragmentu (bez ciszy na brzegach)
    mutable std::vector<Millis> offsets;
    std::vector<Word> decode(std::span<const float>, Millis offset) const {
        offsets.push_back(offset);
        std::vector<Word> out;
        for (auto w : pattern) {
            w.start = Timecode{offset + 300ms + w.start.millis()};
            w.end = Timecode{offset + 300ms + w.end.millis()};
            out.push_back(w);
        }
        return out;
    }
};
static_assert(WordDecoder<FakeSecond> && SpeechRecognizer<TwoPass<FakeFirst, FakeSecond>>);

}  // namespace

// wybór słów zdania: środek w zakresie, bez powtórzeń z poprzedniego zdania
TEST_CASE("pick_words keeps words centred in the span, once", "[two_pass]") {
    std::deque<Word> said;
    const std::vector<Word> decoded{word("Before", "00:00:00,000"_tc, "00:00:00,400"_tc),
                                    word("Hello,", "00:00:01,000"_tc, "00:00:01,400"_tc),
                                    word("world.", "00:00:01,500"_tc, "00:00:02,000"_tc),
                                    word("After", "00:00:03,000"_tc, "00:00:03,400"_tc)};
    const auto first = pick_words(decoded, "00:00:00,800"_tc, "00:00:02,500"_tc, said);
    REQUIRE(first.size() == 2);
    CHECK(first[0].text == "Hello,");
    CHECK(first[1].text == "world.");
    // to samo słowo w następnym dekodowaniu, czas lekko inny: nie drugi raz
    const std::vector<Word> again{word("world", "00:00:01,650"_tc, "00:00:02,100"_tc),
                                  word("Next", "00:00:02,600"_tc, "00:00:03,000"_tc)};
    const auto second = pick_words(again, "00:00:01,600"_tc, "00:00:04,000"_tc, said);
    REQUIRE(second.size() == 1);
    CHECK(second[0].text == "Next");
}

// historia dźwięku: wycinek przycięty do tego, co jest
TEST_CASE("audio history slices and clamps", "[two_pass]") {
    AudioHistory h{Seconds{2}};
    std::vector<float> one_second(kSampleRate, 0.5f);
    for (int i = 0; i < 3; ++i) h.append(one_second);  // 3 s, pamięta ostatnie 2
    CHECK(h.end() == "00:00:03,000"_tc);
    const auto [all, start] = h.slice(Timecode{}, "00:00:10,000"_tc);
    CHECK(start == "00:00:01,000"_tc);                   // pierwsza sekunda już zapomniana
    CHECK(all.size() == 2 * kSampleRate);
    const auto [part, from] = h.slice("00:00:02,000"_tc, "00:00:02,500"_tc);
    CHECK(from == "00:00:02,000"_tc);
    CHECK(part.size() == kSampleRate / 2);
}

// zakończone zdanie zastąpione słowami drugiego przejścia, zdanie w trakcie bez zmian
TEST_CASE("finished sentences are replaced by the second pass", "[two_pass]") {
    // zdanie pierwszego przejścia: 0,1–0,8 s; fragment od 0 (zapas 1 s przycięty do początku nagrania)
    FakeSecond second{{word("Hello", Timecode{100ms}, Timecode{400ms}), word("there.", Timecode{500ms}, Timecode{800ms})}};
    TwoPass two{FakeFirst{}, second};
    std::vector<float> chunk(kSampleRate / 10, 0.0f);
    std::vector<RecognitionEvent> events;
    for (int i = 0; i < 10; ++i) {
        two.accept(chunk);
        auto e = two.poll();
        events.insert(events.end(), e.begin(), e.end());
    }
    REQUIRE(std::holds_alternative<PartialText>(events.front()));  // w trakcie: bez drugiego przejścia
    const auto* f = std::get_if<FinalUtterance>(&events.back());
    REQUIRE(f != nullptr);
    CHECK(f->text() == "Hello there.");
    CHECK(two.refined() == 1);
    CHECK(two.kept() == 0);
}

// gdy drugie przejście nic nie rozpozna, zostaje tekst pierwszego
TEST_CASE("empty second pass keeps the first pass text", "[two_pass]") {
    TwoPass two{FakeFirst{}, FakeSecond{}};
    std::vector<float> second_of_audio(kSampleRate, 0.0f);
    two.accept(second_of_audio);
    const auto events = two.poll();
    const auto* f = std::get_if<FinalUtterance>(&events.back());
    REQUIRE(f != nullptr);
    CHECK(f->text() == "one two");
    CHECK(two.kept() == 1);
}

// klucz słowa: bez interpunkcji i wielkości liter
TEST_CASE("word key ignores case and punctuation", "[two_pass]") {
    CHECK(word_key("Hello,") == "hello");
    CHECK(word_key("don't.") == "don't");
}

// słowo w przerwie przed zdaniem, którego model strumieniowy nie usłyszał, też trafia do napisów
TEST_CASE("second pass also covers the gap before a sentence", "[two_pass]") {
    struct LateFirst {  // jedno zdanie „late” (2,5–2,8 s), zakończone po 3 s
        std::size_t samples = 0;
        void accept(std::span<const float> s) { samples += s.size(); }
        std::vector<RecognitionEvent> poll() {
            if (samples != 3 * kSampleRate) return {};
            return {FinalUtterance{{word("late", "00:00:02,500"_tc, "00:00:02,800"_tc)}}};
        }
        std::vector<RecognitionEvent> finish() { return {}; }
        [[nodiscard]] Timecode audio_time() const { return Timecode::from_seconds(static_cast<double>(samples) / kSampleRate); }
    };
    FakeSecond second{{word("early", Timecode{500ms}, Timecode{800ms}), word("late", Timecode{2500ms}, Timecode{2800ms})}};
    TwoPass two{LateFirst{}, second};
    std::vector<float> chunk(kSampleRate, 0.0f);
    std::vector<RecognitionEvent> events;
    for (int i = 0; i < 3; ++i) {
        two.accept(chunk);
        auto e = two.poll();
        events.insert(events.end(), e.begin(), e.end());
    }
    REQUIRE(events.size() == 1);
    const auto* f = std::get_if<FinalUtterance>(&events.back());
    REQUIRE(f != nullptr);
    CHECK(f->text() == "early late");
}

// na żywo: zdanie w trakcie pokazuje już tekst drugiego modelu
TEST_CASE("live mode shows the second pass for the sentence in progress", "[two_pass]") {
    FakeSecond second{{word("Hello", Timecode{100ms}, Timecode{400ms}), word("there.", Timecode{500ms}, Timecode{800ms})}};
    TwoPass two{FakeFirst{}, second, Millis{0}, true};
    std::vector<float> half_second(kSampleRate / 2, 0.0f);  // zdanie jeszcze trwa
    two.accept(half_second);
    std::vector<std::string> partials;
    for (const auto& e : two.poll()) {
        if (const auto* p = std::get_if<PartialText>(&e)) partials.push_back(p->text);
    }
    REQUIRE(partials.size() == 2);
    CHECK(partials.front() == "one");     // model strumieniowy
    CHECK(partials.back() == "Hello");    // drugi model: słowa o środku przed „teraz” (0,5 s)
    CHECK(two.live_updates() >= 1);
}

// na żywo: model strumieniowy dopisuje tylko słowa zaczęte po zasięgu drugiego modelu
TEST_CASE("live text adds only streaming words newer than the second pass", "[two_pass]") {
    struct WordsFirst {  // zdanie w trakcie: „hello there friend” z czasami słów
        std::size_t samples = 0;
        void accept(std::span<const float> s) { samples += s.size(); }
        std::vector<RecognitionEvent> poll() {
            return {PartialText{"hello there friend",
                                {word("hello", Timecode{100ms}, Timecode{300ms}), word("there", Timecode{330ms}, Timecode{400ms}),
                                 word("friend", Timecode{400ms}, Timecode{500ms})}}};
        }
        std::vector<RecognitionEvent> finish() { return {}; }
        [[nodiscard]] Timecode audio_time() const { return Timecode::from_seconds(static_cast<double>(samples) / kSampleRate); }
    };
    // drugi model słyszy do 0,5 s; słowo zaczęte po 0,35 s (0,5 − 0,15) zostawia strumieniowemu
    FakeSecond second{{word("Hello,", Timecode{100ms}, Timecode{300ms}), word("there", Timecode{320ms}, Timecode{460ms})}};
    TwoPass two{WordsFirst{}, second, Millis{0}, true};
    two.accept(std::vector<float>(kSampleRate / 2, 0.0f));
    const auto events = two.poll();
    const auto* p = std::get_if<PartialText>(&events.back());
    REQUIRE(p != nullptr);
    CHECK(p->text == "Hello, there friend");  // bez powtórzonego „there”
}
