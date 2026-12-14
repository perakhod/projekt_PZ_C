#pragma once
// Automatyczne wzmocnienie dźwięku komputera (loopback) przed rozpoznawaniem.
//
// Po co: na części laptopów (np. głośniki Realtek z Dolby) Windows oddaje w
// loopback dźwięk już ściszony suwakiem głośności. Głośniki laptopa są głośne,
// więc słucha się ich na 5–20 % – to -45…-24 dB, a model przy takim poziomie
// gubi słowa albo nie rozpoznaje nic. Słuchawki USB oddają pełny sygnał i tam
// wszystko działa. Wzmocnienie wyrównuje te różnice: cichą mowę podnosi do
// stałego poziomu, głośnej nie rusza.
//
// Jak: śledzenie szczytu sygnału – nowy głośniejszy szczyt od razu zmniejsza
// wzmocnienie (nic się nie przesteruje), a w ciszy poziom opada powoli
// (20 dB w kilka sekund), więc wzmocnienie rośnie łagodnie, najwyżej do max_gain.
// Cisza cyfrowa (zera) zostaje ciszą.
//
// Zagadnienia C++: std::span, constexpr, std::clamp.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace livesubs {

class AutoGain {
public:
    struct Options {
        float target_peak = 0.5f;      // do takiego szczytu podnosi cichą mowę
        float max_gain = 316.0f;       // najwyżej +50 dB
        float release_seconds = 5.0f;  // tyle trwa opadanie poziomu o 20 dB w ciszy
    };

    explicit AutoGain(std::uint32_t sample_rate) : AutoGain{sample_rate, Options{}} {}
    AutoGain(std::uint32_t sample_rate, Options o)
        : options_{o},
          release_{static_cast<float>(std::pow(0.1, 1.0 / (static_cast<double>(o.release_seconds) * sample_rate)))} {}

    /** Wzmacnia próbki w miejscu. */
    void process(std::span<float> samples) noexcept {
        const float min_level = options_.target_peak / options_.max_gain;
        for (auto& x : samples) {
            level_ = std::max(std::abs(x), level_ * release_);
            gain_ = std::clamp(options_.target_peak / std::max(level_, min_level), 1.0f, options_.max_gain);
            x = std::clamp(x * gain_, -1.0f, 1.0f);
        }
    }

    /** Obecne wzmocnienie (1 = bez zmian). */
    [[nodiscard]] float gain() const noexcept { return gain_; }

private:
    Options options_;
    float release_;      // mnożnik poziomu na próbkę ciszy
    float level_ = 0.0f;  // śledzony szczyt sygnału
    float gain_ = 1.0f;
};

}  // namespace livesubs
