#pragma once
// Rozpoznawanie dwuprzebiegowe, jak w serwerze pracy dyplomowej:
//
//   dźwięk ──► model strumieniowy ──► tekst na żywo, koniec zdania
//        └──► historia dźwięku ──► (koniec zdania) ──► Parakeet: to samo zdanie jeszcze raz,
//                                                       wynik zastępuje słowa zdania
//
// Wnioski z pracy dyplomowej przeniesione tutaj:
//  * fragment do drugiego przejścia: zdanie ±1 s (czasy modelu strumieniowego
//    są przybliżone), z 0,3 s ciszy z obu stron (okno zaczynające się w środku
//    słowa dawało czasem pusty wynik dla całego okna);
//  * do zdania należą słowa o środku w [koniec poprzedniego zdania, koniec + 0,4 s):
//    przerwa przed zdaniem (do 10 s) też jest dekodowana, bo krótkich wtrąceń
//    („yeah”, „okay”) model strumieniowy często nie słyszy wcale (na zebraniach
//    AMI: pominięte słowa 320 -> 153 na 2198); bez powtórzeń tego samego słowa
//    (to samo słowo w dwóch dekodowaniach ma nieco inny czas);
//  * gdy drugie przejście nic nie da, zostaje tekst modelu strumieniowego.
//
// TwoPass sam spełnia koncept SpeechRecognizer, więc pętla run() nie wie, czy
// rozpoznawanie ma jedno, czy dwa przejścia.
//
// Zagadnienia C++: koncepty (WordDecoder, SpeechRecognizer; szablon klasy
// ograniczony konceptami), std::chrono, std::span, std::deque.

#include <algorithm>
#include <cctype>
#include <concepts>
#include <cstdint>
#include <deque>
#include <span>
#include <utility>
#include <vector>

#include "audio.hpp"
#include "pipeline.hpp"
#include "subtitles.hpp"

namespace livesubs {

/** Dekoder fragmentu dźwięku (Refiner albo atrapa w testach). */
template <typename D>
concept WordDecoder = requires(const D d, std::span<const float> samples, Millis offset) {
    { d.decode(samples, offset) } -> std::same_as<std::vector<Word>>;
};

/** Ostatnie `keep` sekund dźwięku z pozycją na osi czasu rozpoznawania. */
class AudioHistory {
public:
    explicit AudioHistory(Seconds keep = Seconds{60}) : keep_{static_cast<std::size_t>(keep.count() * kSampleRate)} {}

    void append(std::span<const float> samples) {
        buf_.insert(buf_.end(), samples.begin(), samples.end());
        total_ += samples.size();
        if (buf_.size() > keep_) buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(buf_.size() - keep_));
    }

    /** Czas końca historii (= ile dźwięku przyjęto). */
    [[nodiscard]] Timecode end() const { return at(total_); }

    /** Fragment [from, to), przycięty do tego, co jeszcze jest; zwraca też jego faktyczny początek. */
    [[nodiscard]] std::pair<std::vector<float>, Timecode> slice(Timecode from, Timecode to) const {
        const std::uint64_t first = total_ - buf_.size();
        auto index = [&](Timecode t) {
            const auto s = static_cast<std::uint64_t>(std::max<std::int64_t>(0, t.millis().count()) * kSampleRate / 1000);
            return std::clamp(s, first, total_);
        };
        const auto a = index(from), b = std::max(index(to), a);
        return {std::vector<float>(buf_.begin() + static_cast<std::ptrdiff_t>(a - first),
                                   buf_.begin() + static_cast<std::ptrdiff_t>(b - first)),
                at(a)};
    }

private:
    static Timecode at(std::uint64_t sample) { return Timecode{Millis{static_cast<std::int64_t>(sample * 1000 / kSampleRate)}}; }
    std::size_t keep_;
    std::vector<float> buf_;
    std::uint64_t total_ = 0;
};

/** Słowo bez interpunkcji i wielkości liter (do porównań). */
[[nodiscard]] inline std::string word_key(std::string_view w) {
    std::string k;
    for (const char c : w) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '\'') k += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return k;
}

/**
 * Słowa drugiego przejścia należące do zdania: środek w [from, to) i nie to
 * samo słowo (o początku w odległości < 0,4 s), które już wydano
 * w poprzednim zdaniu. `said` jest uzupełniane.
 */
[[nodiscard]] inline std::vector<Word> pick_words(std::span<const Word> decoded, Timecode from, Timecode to,
                                                  std::deque<Word>& said) {
    constexpr Millis jitter{400};
    std::vector<Word> out;
    for (const auto& w : decoded) {
        const auto mid = Timecode{w.start.millis() + (w.end - w.start) / 2};
        if (mid < from || !(mid < to)) continue;
        const auto key = word_key(w.text);
        const bool repeated = std::ranges::any_of(said, [&](const Word& s) {
            const auto d = s.start > w.start ? s.start - w.start : w.start - s.start;
            return word_key(s.text) == key && d < jitter;
        });
        if (repeated) continue;
        out.push_back(w);
        said.push_back(w);
        if (said.size() > 16) said.pop_front();
    }
    return out;
}

template <SpeechRecognizer First, WordDecoder Second>
class TwoPass {
public:
    TwoPass(First first, Second second, Millis second_onset = Millis{0})
        : first_{std::move(first)}, second_{std::move(second)}, onset_{second_onset} {}

    void accept(std::span<const float> samples) {
        first_.accept(samples);
        history_.append(samples);
    }
    [[nodiscard]] std::vector<RecognitionEvent> poll() { return refine(first_.poll()); }
    [[nodiscard]] std::vector<RecognitionEvent> finish() { return refine(first_.finish()); }
    [[nodiscard]] Timecode audio_time() const { return first_.audio_time(); }

    /** Ile zdań poprawił drugi przebieg (a ile zostało z pierwszego). */
    [[nodiscard]] std::size_t refined() const { return refined_; }
    [[nodiscard]] std::size_t kept() const { return kept_; }

private:
    static constexpr Millis kMargin{1000};   // dźwięku z każdej strony zdania
    static constexpr Millis kEdgePad{300};   // ciszy na brzegach fragmentu
    static constexpr Millis kBefore{200}, kAfter{400};
    static constexpr Millis kMaxGap{10000};  // dłuższa przerwa: nie dekodujemy jej w całości

    std::vector<RecognitionEvent> refine(std::vector<RecognitionEvent> events) {
        for (auto& e : events) {
            auto* f = std::get_if<FinalUtterance>(&e);
            if (!f || f->words.empty()) continue;
            const auto t0 = f->words.front().start, t1 = f->words.back().end;
            // od końca poprzedniego zdania (jeśli przerwa krótka): krótkie wtrącenia
            // („yeah”, „okay”), których model strumieniowy nie usłyszał, też trafiają do napisów
            const auto lo = (span_end_ < t0 && t0 - span_end_ <= kMaxGap) ? span_end_ : t0 - kBefore;
            const auto [audio, start] = history_.slice(lo - kMargin, std::min(t1 + kMargin, history_.end()));
            std::vector<float> padded(static_cast<std::size_t>(kEdgePad.count() * kSampleRate / 1000), 0.0f);
            padded.insert(padded.end(), audio.begin(), audio.end());
            padded.resize(padded.size() + static_cast<std::size_t>(kEdgePad.count() * kSampleRate / 1000), 0.0f);
            const auto decoded = second_.decode(padded, start.millis() - kEdgePad - onset_);
            const auto from = std::max(lo, span_end_);
            const auto to = t1 + kAfter;
            span_end_ = to;
            auto words = pick_words(decoded, from, to, said_);
            if (words.empty()) {
                ++kept_;  // nic nie rozpoznano: zostaje tekst modelu strumieniowego
                continue;
            }
            f->words = std::move(words);
            ++refined_;
        }
        return events;
    }

    First first_;
    Second second_;
    Millis onset_;
    AudioHistory history_;
    Timecode span_end_;
    std::deque<Word> said_;
    std::size_t refined_ = 0, kept_ = 0;
};

}  // namespace livesubs
