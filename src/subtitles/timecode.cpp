#include "subtitles/timecode.hpp"

#include <format>

namespace livesubs {

namespace {

std::string with_separator(Millis ms, char sep) {
    const std::chrono::hh_mm_ss hms{ms};
    return std::format("{:02}:{:02}:{:02}{}{:03}", hms.hours().count(), hms.minutes().count(),
                       hms.seconds().count(), sep, hms.subseconds().count());
}

}  // namespace

std::string Timecode::srt() const { return with_separator(ms_, ','); }

std::string Timecode::vtt() const { return with_separator(ms_, '.'); }

std::string Timecode::clock() const {
    const std::chrono::hh_mm_ss hms{std::chrono::floor<std::chrono::seconds>(ms_)};
    if (hms.hours().count() > 0) {
        return std::format("{}:{:02}:{:02}", hms.hours().count(), hms.minutes().count(), hms.seconds().count());
    }
    return std::format("{}:{:02}", hms.minutes().count(), hms.seconds().count());
}

std::expected<Timecode, std::string> Timecode::parse(std::string_view text) {
    if (const auto ms = detail::parse_timecode(text)) return Timecode{*ms};
    return std::unexpected(std::format("niepoprawny kod czasu '{}' (oczekiwano HH:MM:SS,mmm)", text));
}

}  // namespace livesubs
