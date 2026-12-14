// RAII dla uchwytów z C sprawdzone na „udawanej” bibliotece C, bez sherpa-onnx.
#include <catch2/catch_test_macros.hpp>

#include <type_traits>

#include "recognition/recognizer.hpp"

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
