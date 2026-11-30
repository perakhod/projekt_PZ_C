#include <catch2/catch_test_macros.hpp>

#include "timecode.hpp"

using namespace livesubs;
using namespace livesubs::literals;
using namespace std::chrono_literals;

// formatowanie kodów czasu
TEST_CASE("timecode formatting", "[timecode]") {
    const Timecode t{Millis{3'723'456}};  // 1 h 2 min 3,456 s
    CHECK(t.srt() == "01:02:03,456");
    CHECK(t.vtt() == "01:02:03.456");
    CHECK(t.clock() == "1:02:03");
    CHECK(Timecode{Millis{65'000}}.clock() == "1:05");
    CHECK(Timecode{}.srt() == "00:00:00,000");
}

// zaokrąglanie sekund i przycinanie ujemnego czasu
TEST_CASE("rounding seconds and clamping negative time", "[timecode]") {
    CHECK(Timecode::from_seconds(1.2346).millis() == 1235ms);  // 1.2345 to w double 1.23449999…
    CHECK(Timecode::from_seconds(0.0004).millis() == 0ms);
    CHECK(Timecode::from_seconds(-0.3).millis() == 0ms);
    CHECK((Timecode{Millis{200}} - Millis{500}).millis() == 0ms);
}

// literał _tc działa w czasie kompilacji
TEST_CASE("_tc literal works at compile time", "[timecode][literals]") {
    static_assert("00:01:02,500"_tc.millis() == 62'500ms);
    static_assert("10:00:00.001"_tc > "09:59:59,999"_tc);
    // "1:2:3"_tc nie skompilowałby się (zły format w consteval)
    CHECK("00:00:01,000"_tc == Timecode{1s});
}

// porównania i odejmowanie
TEST_CASE("comparisons and subtraction", "[timecode]") {
    const auto a = "00:00:01,000"_tc;
    const auto b = "00:00:02,250"_tc;
    CHECK(a < b);
    CHECK((a <=> a) == std::strong_ordering::equal);
    CHECK(b - a == 1250ms);
    CHECK(a + 250ms == "00:00:01,250"_tc);
}

// analiza tekstu w czasie działania
TEST_CASE("parsing at run time", "[timecode]") {
    REQUIRE(Timecode::parse("00:10:00,042").has_value());
    CHECK(Timecode::parse("00:10:00,042")->millis() == 600'042ms);
    CHECK(Timecode::parse("00:10:00.042")->millis() == 600'042ms);
    CHECK_FALSE(Timecode::parse("0:10:00,042").has_value());
    CHECK_FALSE(Timecode::parse("00:61:00,000").has_value());
    CHECK_FALSE(Timecode::parse("ab:cd:ef,ghi").has_value());
    CHECK(Timecode::parse("xx").error().contains("xx"));
}
