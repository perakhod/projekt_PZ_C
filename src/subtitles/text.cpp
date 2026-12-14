#include "subtitles/text.hpp"

#include <algorithm>
#include <cctype>

namespace livesubs::text {

namespace {

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

}  // namespace

std::vector<std::string> split_words(std::string_view s) {
    // split na spacji, potem odrzucenie pustych kawałków (kilka spacji, tabulatory)
    std::string normalized{s};
    std::ranges::replace_if(normalized, is_space, ' ');
    return normalized
         | std::views::split(' ')
         | std::views::transform([](auto&& part) { return std::string(part.begin(), part.end()); })
         | std::views::filter([](const std::string& w) { return !w.empty(); })
         | std::ranges::to<std::vector>();
}

std::string continuation_case(std::string_view s) {
    auto words = split_words(s);
    for (auto& w : words) {
        // "i", "i'm", "i've", "i'll", "i'd"
        if (w == "i" || w.starts_with("i'")) w[0] = 'I';
    }
    return join(words, " ");
}

std::string sentence_case(std::string_view s) {
    auto out = continuation_case(s);
    // tekst z wielkimi literami (drugie przejście) ma już poprawną pisownię: zdanie
    // zaczynające się małą literą to dalszy ciąg poprzedniego („…but | no, I don't”)
    const bool cased = std::ranges::any_of(s, [](char c) { return std::isupper(static_cast<unsigned char>(c)) != 0; });
    if (!cased && !out.empty() && std::islower(static_cast<unsigned char>(out[0]))) {
        out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    }
    return out;
}

std::string plural(long long n, std::string_view one, std::string_view few, std::string_view many) {
    const auto last = n % 10;
    const auto last2 = n % 100;
    const auto word = n == 1 ? one : (last >= 2 && last <= 4 && (last2 < 12 || last2 > 14)) ? few : many;
    return std::to_string(n) + ' ' + std::string{word};
}

std::size_t utf8_length(std::string_view s) {
    // bajty kontynuacji UTF-8 mają postać 10xxxxxx
    return static_cast<std::size_t>(std::ranges::count_if(
        s, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

std::vector<std::string> wrap(std::string_view s, std::size_t width) {
    std::vector<std::string> lines;
    std::string line;
    for (const auto& word : split_words(s)) {
        if (!line.empty() && utf8_length(line) + 1 + utf8_length(word) > width) {
            lines.push_back(std::move(line));
            line.clear();
        }
        if (!line.empty()) line += ' ';
        line += word;
    }
    if (!line.empty()) lines.push_back(std::move(line));
    return lines;
}

}  // namespace livesubs::text
