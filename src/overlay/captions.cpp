#include "overlay/captions.hpp"

#include <algorithm>
#include <ranges>

#include "subtitles/text.hpp"

namespace livesubs {

CaptionBoard::CaptionBoard(Layout layout, Measure measure) : layout_{layout}, measure_{std::move(measure)} {}

void CaptionBoard::partial(std::string_view text, SteadyClock::time_point now) { set_utterance(text, now, false); }

void CaptionBoard::final(std::string_view text, SteadyClock::time_point now) { set_utterance(text, now, true); }

void CaptionBoard::clear() {
    lines_.clear();
    current_.clear();
}

void CaptionBoard::set_utterance(std::string_view text, SteadyClock::time_point now, bool final) {
    // wielka litera na początku zdania, „I” jako zaimek
    const auto words = text::split_words(text::sentence_case(text));

    // wspólny początek z tym, co już stoi na ekranie, zostaje nietknięty
    const auto [old_end, new_end] = std::ranges::mismatch(current_, words, {}, &CaptionWord::text);
    const auto keep = static_cast<std::size_t>(old_end - current_.begin());

    // dalsze słowa zdejmowane od końca; słowo, które tylko urosło („hel” -> „hello”),
    // zachowuje chwilę pojawienia się, żeby nie mrugało od nowa
    std::vector<SteadyClock::time_point> times;
    for (std::size_t i = keep; i < current_.size(); ++i) times.push_back(current_[i].appeared);
    while (current_.size() > keep) {
        pop_word();
        current_.pop_back();
    }

    // nowe zdanie od nowego wiersza, jeśli bieżący jest już w większości zajęty
    if (current_.empty() && !lines_.empty() && !lines_.back().words.empty() &&
        lines_.back().width > layout_.new_line_fill * layout_.max_width && !words.empty()) {
        lines_.push_back({});
    }

    for (std::size_t i = keep; i < words.size(); ++i) {
        CaptionWord w{words[i], measure_(words[i]), now, final};
        // to samo miejsce w zdaniu (słowo dłuższe albo poprawione): dawna chwila pojawienia się
        if (const auto j = i - keep; j < times.size()) w.appeared = times[j];
        current_.push_back(w);
        append(std::move(w), now);
    }
    if (final) {
        // zakończone zdanie: słowa zostają, ale następne zdanie jest już nowym
        for (auto& line : lines_) {
            for (auto& w : line.words) w.final = true;
        }
        current_.clear();
    }
    last_change_ = now;
}

void CaptionBoard::append(CaptionWord word, SteadyClock::time_point now) {
    const bool fits = !lines_.empty() &&
                      (lines_.back().words.empty() ||
                       lines_.back().width + layout_.space + word.width <= layout_.max_width);
    if (!fits) lines_.push_back({});
    auto& line = lines_.back();
    line.width += (line.words.empty() ? 0.0f : layout_.space) + word.width;
    line.words.push_back(std::move(word));
    // widoczne wiersze + jeden odjeżdżający; starszy znika
    while (lines_.size() > layout_.lines + 1) {
        lines_.pop_front();
        ++scrolled_;
        last_scroll_ = now;
    }
}

void CaptionBoard::pop_word() {
    while (!lines_.empty() && lines_.back().words.empty()) lines_.pop_back();
    if (lines_.empty()) return;
    auto& line = lines_.back();
    line.width -= line.words.back().width + (line.words.size() > 1 ? layout_.space : 0.0f);
    line.words.pop_back();
    if (line.words.empty()) lines_.pop_back();
}

void update_words(std::vector<CaptionWord>& words, std::string_view text, SteadyClock::time_point now) {
    const auto fresh = text::split_words(text);
    std::vector<CaptionWord> out;
    out.reserve(fresh.size());
    for (std::size_t i = 0; i < fresh.size(); ++i) {
        out.push_back({fresh[i], 0.0f, i < words.size() ? words[i].appeared : now, false});
    }
    words = std::move(out);
}

float highlight(SteadyClock::time_point appeared, SteadyClock::time_point now, std::chrono::milliseconds fade) {
    const auto age = std::chrono::duration<float>(now - appeared).count();
    const auto len = std::chrono::duration<float>(fade).count();
    return std::clamp(1.0f - age / len, 0.0f, 1.0f);
}

float ease_out(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

}  // namespace livesubs
