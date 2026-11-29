#pragma once
// Komunikaty diagnostyczne na stderr (stdout zostaje dla napisów).
//
// Zagadnienia C++: szablony o zmiennej liczbie argumentów (variadic
// templates), wyrażenia złożenia (fold expressions), doskonałe
// przekazywanie (std::forward).

#include <atomic>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace livesubs::log {

enum class Level { debug, info, warn, error, off };

inline std::atomic<Level>& threshold() {
    static std::atomic<Level> level{Level::info};
    return level;
}

/** Dowolne argumenty z operatorem << złożone w jeden napis. */
template <typename... Args>
[[nodiscard]] std::string concat(Args&&... args) {
    std::ostringstream os;
    (os << ... << std::forward<Args>(args));  // fold expression po operatorze <<
    return os.str();
}

constexpr std::string_view prefix(Level level) {
    switch (level) {
        case Level::debug: return "[debug] ";
        case Level::info: return "";
        case Level::warn: return "[uwaga] ";
        case Level::error: return "[błąd] ";
        case Level::off: break;
    }
    return "";
}

template <typename... Args>
void write(Level level, Args&&... args) {
    if (level < threshold().load(std::memory_order_relaxed)) return;
    // jeden zapis całej linii: wątki nie przeplatają fragmentów
    std::cerr << (std::string{prefix(level)} + concat(std::forward<Args>(args)...) + '\n') << std::flush;
}

template <typename... Args> void debug(Args&&... args) { write(Level::debug, std::forward<Args>(args)...); }
template <typename... Args> void info(Args&&... args) { write(Level::info, std::forward<Args>(args)...); }
template <typename... Args> void warn(Args&&... args) { write(Level::warn, std::forward<Args>(args)...); }
template <typename... Args> void error(Args&&... args) { write(Level::error, std::forward<Args>(args)...); }

}  // namespace livesubs::log
