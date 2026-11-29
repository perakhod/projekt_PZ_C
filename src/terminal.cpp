#include "terminal.hpp"

#include <cstdio>
#include <iostream>
#include <string>

#include "text.hpp"

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace livesubs {

namespace {

constexpr std::string_view kClearLine = "\r\x1b[2K";
constexpr std::string_view kDim = "\x1b[2m";
constexpr std::string_view kCyan = "\x1b[36m";
constexpr std::string_view kReset = "\x1b[0m";

bool stdout_is_terminal() {
#if defined(_WIN32)
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(fileno(stdout)) != 0;
#endif
}

/** Ostatnie `n` znaków UTF-8 napisu (koniec zdania jest najświeższy). */
std::string_view utf8_tail(std::string_view s, std::size_t n) {
    std::size_t count = 0;
    for (std::size_t i = s.size(); i > 0; --i) {
        if ((static_cast<unsigned char>(s[i - 1]) & 0xC0) != 0x80 && ++count == n) return s.substr(i - 1);
    }
    return s;
}

}  // namespace

void setup_console() {
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    for (const DWORD which : {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) {
        const HANDLE h = GetStdHandle(which);
        DWORD mode = 0;
        if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
            SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#endif
}

Terminal::Terminal(Options options) : options_{options}, interactive_{stdout_is_terminal()} {
    if (!interactive_) options_.color = false;
}

Terminal::~Terminal() { clear_partial(); }

std::size_t Terminal::width() const {
#if defined(_WIN32)
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        return static_cast<std::size_t>(info.srWindow.Right - info.srWindow.Left + 1);
    }
#else
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
#endif
    return 100;
}

void Terminal::partial(std::string_view raw) {
    if (!interactive_ || !options_.partial) return;
    const auto text = text::sentence_case(raw);
    const auto room = width() > 4 ? width() - 4 : 1;   // miejsce na „… ” i kursor
    const auto shown = text::utf8_length(text) > room ? std::string{"…"} + std::string{utf8_tail(text, room - 1)} : text;
    std::cout << kClearLine;
    if (options_.color) std::cout << kDim;
    std::cout << shown;
    if (options_.color) std::cout << kReset;
    std::cout << std::flush;
    partial_shown_ = true;
}

void Terminal::clear_partial() {
    if (partial_shown_) {
        std::cout << kClearLine << std::flush;
        partial_shown_ = false;
    }
}

void Terminal::final_line(Timecode at, std::string_view text) {
    clear_partial();
    if (options_.timestamps) {
        if (options_.color) std::cout << kCyan;
        std::cout << '[' << at.clock() << "] ";
        if (options_.color) std::cout << kReset;
    }
    std::cout << text << '\n' << std::flush;
}

}  // namespace livesubs
