// Pętla run() z atrapami źródła i rozpoznawania: bez modelu i karty dźwiękowej.
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "pipeline.hpp"

using namespace livesubs;
using namespace livesubs::literals;

namespace {

/** Źródło z gotowym buforem próbek, oddawanym po 0,1 s. */
struct FakeSource {
    std::size_t remaining;
    std::size_t read(std::span<float> buf) {
        const auto n = std::min(buf.size(), remaining);
        std::fill_n(buf.begin(), n, 0.0f);
        remaining -= n;
        return n;
    }
    [[nodiscard]] bool finished() const { return remaining == 0; }
    [[nodiscard]] std::string name() const { return "atrapa"; }
};
static_assert(SampleSource<FakeSource>);

/** „Rozpoznaje” słowo co 5 kawałków dźwięku; finish() oddaje ostatnie. */
struct FakeRecognizer {
    std::size_t samples = 0;
    int chunks = 0;
    bool finished = false;
    void accept(std::span<const float> s) {
        samples += s.size();
        ++chunks;
    }
    std::vector<RecognitionEvent> poll() {
        if (chunks % 5 == 0) return {FinalUtterance{{Word{"word", audio_time(), audio_time()}}}};
        return {PartialText{"wo"}};
    }
    std::vector<RecognitionEvent> finish() {
        finished = true;
        return {FinalUtterance{{Word{"last", audio_time(), audio_time()}}}};
    }
    [[nodiscard]] Timecode audio_time() const { return Timecode::from_seconds(static_cast<double>(samples) / kSampleRate); }
};
static_assert(SpeechRecognizer<FakeRecognizer>);

/** Zbiera zdarzenia; drugi wariant przyjmuje też postęp. */
struct Collect {
    std::vector<std::string> finals;
    int partials = 0;
    void handle(const PartialText&) { ++partials; }
    void handle(const FinalUtterance& f) { finals.push_back(f.text()); }
};
struct CollectWithProgress : Collect {
    int progress_calls = 0;
    Timecode last;
    void progress(const Progress& p) {
        ++progress_calls;
        last = p.audio;
    }
};
static_assert(EventSink<Collect> && !ProgressSink<Collect> && ProgressSink<CollectWithProgress>);

}  // namespace

// pętla oddaje zdarzenia wszystkim odbiorcom i domyka rozpoznawanie
TEST_CASE("loop sends events to all sinks and finishes recognition", "[pipeline]") {
    FakeSource source{kSampleRate * 2};  // 2 s = 20 kawałków po 0,1 s
    FakeRecognizer rec;
    Collect a;
    CollectWithProgress b;
    const auto stats = run(source, rec, RunOptions{false, std::nullopt}, [] { return false; }, a, b);

    CHECK(rec.finished);
    CHECK(stats.utterances == 5);  // 4 w trakcie (co 5 kawałków) + 1 z finish()
    CHECK(a.finals == b.finals);
    CHECK(a.finals.back() == "last");
    CHECK(a.partials == 16);
    CHECK(b.progress_calls == 21);  // po każdym kawałku i raz na końcu; Collect postępu nie dostaje
    CHECK(b.last == "00:00:02,000"_tc);
    CHECK(stats.audio.count() == 2.0);
}

// zatrzymanie z zewnątrz też domyka ostatnie zdanie
TEST_CASE("external stop still finishes the last sentence", "[pipeline]") {
    FakeSource source{kSampleRate * 60};
    FakeRecognizer rec;
    Collect sink;
    int asked = 0;
    const auto stats = run(source, rec, RunOptions{}, [&] { return ++asked > 3; }, sink);  // „Stop” po 3 kawałkach
    CHECK(rec.chunks == 3);
    CHECK(rec.finished);
    CHECK(sink.finals == std::vector<std::string>{"last"});
    CHECK(stats.utterances == 1);
    CHECK_FALSE(source.finished());
}

// limit czasu kończy pętlę
TEST_CASE("time limit ends the loop", "[pipeline]") {
    FakeSource source{kSampleRate * 3600};
    FakeRecognizer rec;
    NullSink none;
    const auto stats = run(source, rec, RunOptions{false, std::chrono::seconds{0}}, [] { return false; }, none);
    CHECK(rec.chunks == 0);
    CHECK(rec.finished);
    CHECK(stats.utterances == 1);
}
