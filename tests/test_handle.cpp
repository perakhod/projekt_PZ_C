// RAII dla uchwytów z C sprawdzone na „udawanej” bibliotece C, bez sherpa-onnx.
#include <catch2/catch_test_macros.hpp>

#include <type_traits>

#include "recognizer.hpp"

using namespace livesubs;

namespace {

struct FakeHandle {
    int value;
};

int g_created = 0;
int g_destroyed = 0;

FakeHandle* fake_create(int value) {
    ++g_created;
    return value >= 0 ? new FakeHandle{value} : nullptr;  // ujemne = błąd jak w C API
}

void fake_destroy(FakeHandle* h) {
    ++g_destroyed;
    delete h;
}

}  // namespace

// make_handle zwalnia uchwyt dokładnie raz
TEST_CASE("make_handle releases the handle exactly once", "[handle][metaprogramming]") {
    g_created = g_destroyed = 0;
    {
        auto h = make_handle<&fake_create, &fake_destroy>(7);
        static_assert(std::is_same_v<decltype(h), CHandle<FakeHandle, &fake_destroy>>);
        REQUIRE(h);
        CHECK(h->value == 7);
        auto moved = std::move(h);  // tylko przenoszenie, bez podwójnego zwolnienia
        CHECK_FALSE(h);
        CHECK(moved->value == 7);
    }
    CHECK(g_created == 1);
    CHECK(g_destroyed == 1);
}

// błąd tworzenia daje pusty uchwyt bez zwalniania
TEST_CASE("failed creation gives an empty handle, nothing released", "[handle]") {
    g_created = g_destroyed = 0;
    {
        auto h = make_handle<&fake_create, &fake_destroy>(-1);
        CHECK_FALSE(h);
    }
    CHECK(g_destroyed == 0);
}

// uchwyty są tylko przenoszalne
TEST_CASE("handles are move-only", "[handle][type_traits]") {
    using H = CHandle<FakeHandle, &fake_destroy>;
    STATIC_CHECK_FALSE(std::is_copy_constructible_v<H>);
    STATIC_CHECK(std::is_nothrow_move_constructible_v<H>);
    STATIC_CHECK(sizeof(H) == sizeof(FakeHandle*));  // deleter bez stanu nic nie kosztuje
}

// liczba z wyniku JSON
TEST_CASE("number from the JSON result", "[recognizer]") {
    CHECK(json_number(R"({"text": "hi", "start_time": 12.5, "x": 1})", "start_time") == 12.5);
    CHECK(json_number(R"({"start_time":0})", "start_time") == 0.0);
    CHECK_FALSE(json_number(R"({"text": "hi"})", "start_time").has_value());
    CHECK_FALSE(json_number(R"({"start_time": "abc"})", "start_time").has_value());
}

// opóźnienie słów zależne od modelu
TEST_CASE("word onset depends on the model", "[recognizer]") {
    using namespace std::chrono_literals;
    CHECK(default_onset("sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8") == 410ms);
    CHECK(default_onset("sherpa-onnx-streaming-zipformer-en-2023-06-26") == 350ms);
    CHECK(default_onset(kFastModel) == 375ms);
    CHECK(default_onset("inny-model") == 0ms);
}
