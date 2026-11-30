#include <catch2/catch_test_macros.hpp>

#include <array>
#include <numeric>
#include <thread>
#include <vector>

#include "sample_queue.hpp"

using namespace livesubs;

// kolejka oddaje próbki w kolejności
TEST_CASE("queue returns samples in order", "[queue]") {
    SampleQueue<float> q{16};
    const std::array<float, 4> in{1, 2, 3, 4};
    q.push(in);
    CHECK(q.available() == 4);
    std::array<float, 8> out{};
    REQUIRE(q.pop(out) == 4);
    CHECK(out[0] == 1);
    CHECK(out[3] == 4);
    CHECK(q.available() == 0);
}

// przepełnienie liczy zgubione próbki zamiast czekać
TEST_CASE("overflow counts dropped samples instead of waiting", "[queue]") {
    SampleQueue<float> q{8};
    const std::vector<float> in(20, 0.5f);
    q.push(in);
    CHECK(q.dropped() == 20 - q.available());
    CHECK(q.dropped() > 0);
}

// jeden producent i jeden konsument w osobnych wątkach
TEST_CASE("one producer and one consumer in separate threads", "[queue][threads]") {
    constexpr std::size_t total = 200'000;
    SampleQueue<double> q{total};  // dość miejsca: nic nie ginie
    std::jthread producer{[&] {
        std::array<double, 100> chunk{};
        for (std::size_t sent = 0; sent < total; sent += chunk.size()) {
            std::iota(chunk.begin(), chunk.end(), static_cast<double>(sent));
            q.push(chunk);
        }
    }};
    std::vector<double> got;
    std::array<double, 64> buf{};
    while (got.size() < total) {
        const auto n = q.pop(buf);
        got.insert(got.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n));
    }
    CHECK(q.dropped() == 0);
    for (std::size_t i = 0; i < total; ++i) REQUIRE(got[i] == static_cast<double>(i));
}
