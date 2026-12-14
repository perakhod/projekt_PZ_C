#include <catch2/catch_test_macros.hpp>

#include "subtitles/timecode.hpp"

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

// literał _tc działa w czasie kompilacji
TEST_CASE("_tc literal works at compile time", "[timecode][literals]") {
    static_assert("00:01:02,500"_tc.millis() == 62'500ms);
    static_assert("10:00:00.001"_tc > "09:59:59,999"_tc);
    // "1:2:3"_tc nie skompilowałby się (zły format w consteval)
    CHECK("00:00:01,000"_tc == Timecode{1s});
}
