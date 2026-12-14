#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "audio/auto_gain.hpp"

using namespace livesubs;

namespace {

constexpr std::uint32_t kRate = 16000;

std::vector<float> sine(float amplitude, float seconds) {
    std::vector<float> s(static_cast<std::size_t>(seconds * kRate));
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = amplitude * static_cast<float>(std::sin(2 * std::numbers::pi * 440.0 * static_cast<double>(i) / kRate));
    return s;
}

float peak(const std::vector<float>& s) {
    float p = 0;
    for (const float x : s) p = std::max(p, std::abs(x));
    return p;
}

}  // namespace

// cicha mowa (głośniki laptopa ściszone do 5 %, -45 dB) podniesiona, głośna bez zmian, cisza zostaje ciszą
TEST_CASE("auto gain raises quiet sound, keeps loud sound and silence", "[gain]") {
    AutoGain quiet{kRate};
    auto s = sine(0.5f * 0.0056f, 1.0f);
    quiet.process(s);
    CHECK(peak(s) == Catch::Approx(0.5f).margin(0.01f));

    AutoGain loud{kRate};
    auto l = sine(0.8f, 1.0f);
    const auto original = l;
    loud.process(l);
    // po pierwszym szczycie (pierwsza milisekunda) próbki bez zmian
    CHECK(std::equal(l.begin() + 40, l.end(), original.begin() + 40));

    AutoGain silent{kRate};
    std::vector<float> z(kRate, 0.0f);
    silent.process(z);
    CHECK(std::ranges::all_of(z, [](float x) { return x == 0.0f; }));
}

// po długiej ciszy wzmocnienie rośnie najwyżej do +50 dB, a nagły głośny dźwięk się nie przesterowuje
TEST_CASE("auto gain is limited and does not clip after silence", "[gain]") {
    AutoGain g{kRate};
    std::vector<float> z(30 * kRate, 0.0f);
    g.process(z);
    CHECK(g.gain() == Catch::Approx(316.0f));

    auto s = sine(0.9f, 0.5f);
    g.process(s);
    CHECK(peak(s) <= 0.9f);
    CHECK(g.gain() == Catch::Approx(1.0f));
}
