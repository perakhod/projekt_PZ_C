#include "subtitles.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <ranges>

#include "text.hpp"

namespace livesubs {

namespace {

// „▁” w UTF-8: znacznik początku słowa w słowniku BPE (SentencePiece)
constexpr std::string_view kWordStart = "\xE2\x96\x81";
constexpr Millis kLastWordTail{300};

/** Tekst bloku: łamanie na wiersze; wielka litera tylko na początku wypowiedzi. */
std::string cue_text(std::span<const Word> words, std::size_t width, bool first) {
    const auto plain = text::join(words | std::views::transform(&Word::text), " ");
    const auto cased = first ? text::sentence_case(plain) : text::continuation_case(plain);
    return text::join(text::wrap(cased, width), "\n");
}

}  // namespace

std::vector<Word> words_from_tokens(std::span<const std::string> tokens, std::span<const float> times,
                                    Millis offset, Timecode utterance_end) {
    std::vector<Word> words;
    const auto n = std::min(tokens.size(), times.size());
    for (std::size_t i = 0; i < n; ++i) {
        std::string_view tok = tokens[i];
        const bool starts = tok.starts_with(kWordStart) || tok.starts_with(' ');
        if (tok.starts_with(kWordStart)) tok.remove_prefix(kWordStart.size());
        if (tok.starts_with(' ')) tok.remove_prefix(1);
        const Timecode at{offset + std::chrono::round<Millis>(Seconds{times[i]})};
        if (starts || words.empty()) {
            if (tok.empty()) continue;  // samotny znacznik słowa
            words.push_back({std::string{tok}, at, at});
        } else {
            words.back().text += tok;
        }
    }
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto next = i + 1 < words.size() ? words[i + 1].start : std::min(words[i].start + kLastWordTail, utterance_end);
        words[i].end = std::max(next, words[i].start);
    }
    return words;
}

std::vector<Cue> make_cues(std::span<const Word> words, const CueLimits& limits) {
    std::vector<Cue> cues;
    const auto budget = limits.max_line_chars * limits.max_lines;
    std::size_t begin = 0;
    while (begin < words.size()) {
        // dokładaj słowa, póki tekst mieści się w wierszach i czasie bloku
        std::size_t end = begin + 1;
        while (end < words.size()) {
            const auto candidate = words.subspan(begin, end - begin + 1);
            const auto lines = text::wrap(text::join(candidate | std::views::transform(&Word::text), " "),
                                          limits.max_line_chars);
            const auto too_long = lines.size() > limits.max_lines ||
                                  text::utf8_length(text::join(lines, " ")) > budget;
            if (too_long || words[end].end - words[begin].start > limits.max_duration) break;
            ++end;
        }
        const auto part = words.subspan(begin, end - begin);
        Cue cue{part.front().start, part.back().end, cue_text(part, limits.max_line_chars, begin == 0)};
        if (cue.end - cue.start < limits.min_duration) cue.end = cue.start + limits.min_duration;
        // blok nie może nachodzić na następny
        if (end < words.size()) cue.end = std::min(cue.end, words[end].start);
        cues.push_back(std::move(cue));
        begin = end;
    }
    return cues;
}

// ── formaty ─────────────────────────────────────────────────────────────────

void SrtFormat::cue(std::ostream& os, std::size_t index, const Cue& c) const {
    os << index << '\n' << c.start.srt() << " --> " << c.end.srt() << '\n' << c.text << "\n\n";
}

void VttFormat::header(std::ostream& os) const { os << "WEBVTT\n\n"; }

void VttFormat::cue(std::ostream& os, std::size_t, const Cue& c) const {
    os << c.start.vtt() << " --> " << c.end.vtt() << '\n' << c.text << "\n\n";
}

void TxtFormat::cue(std::ostream& os, std::size_t, const Cue& c) const {
    auto one_line = c.text;
    std::ranges::replace(one_line, '\n', ' ');
    os << '[' << c.start.clock() << "] " << one_line << '\n';
}

std::expected<AnyFormat, std::string> format_from_name(std::string_view name) {
    if (name == "srt") return SrtFormat{};
    if (name == "vtt") return VttFormat{};
    if (name == "txt") return TxtFormat{};
    return std::unexpected(std::format("nieznany format napisów '{}' (srt, vtt, txt)", name));
}

std::expected<AnyFormat, std::string> format_from_path(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    if (ext.empty()) return std::unexpected(std::format("plik '{}' nie ma rozszerzenia; podaj --format", path.string()));
    std::ranges::transform(ext, ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return format_from_name(std::string_view{ext}.substr(1));
}

std::expected<SubtitleFile, std::string> SubtitleFile::open(const std::filesystem::path& path, AnyFormat format) {
    auto out = std::make_unique<std::ofstream>(path, std::ios::binary | std::ios::trunc);
    if (!*out) return std::unexpected(std::format("nie można utworzyć pliku '{}'", path.string()));
    std::visit([&](const auto& f) { f.header(*out); }, format);
    out->flush();
    return SubtitleFile{path, std::move(out), format};
}

void SubtitleFile::write(const Cue& cue) {
    std::visit([&](const auto& f) { f.cue(*out_, index_, cue); }, format_);
    ++index_;
    out_->flush();
}

}  // namespace livesubs
