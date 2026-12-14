#pragma once
// Kolejka próbek dźwięku między wątkiem karty dźwiękowej (producent) a
// wątkiem rozpoznawania (konsument).
//
// W wywołaniu zwrotnym urządzenia audio nie wolno czekać na blokadę ani
// alokować pamięci: opóźnienie kończy się przerwą w dźwięku. Dlatego kolejka
// bez blokad dla jednego producenta i jednego konsumenta z Boost.Lockfree.
//
// Zagadnienia C++: biblioteka Boost (lockfree::spsc_queue), cechy typów
// (type_traits: static_assert na rodzaju próbki), koncepty (std::floating_point
// w szablonie), std::span.

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

#include <boost/lockfree/spsc_queue.hpp>

namespace livesubs {

template <std::floating_point Sample = float>
class SampleQueue {
    static_assert(std::is_trivially_copyable_v<Sample>, "próbki kopiowane są bajt po bajcie");
    static_assert(std::is_nothrow_copy_assignable_v<Sample>, "push() wołany z wątku audio nie może rzucać");

public:
    explicit SampleQueue(std::size_t capacity) : queue_{capacity} {}

    SampleQueue(const SampleQueue&) = delete;
    SampleQueue& operator=(const SampleQueue&) = delete;

    /** Wątek audio: dokłada próbki; czego nie zmieści, to liczy jako zgubione. */
    void push(std::span<const Sample> samples) noexcept {
        const auto pushed = queue_.push(samples.data(), samples.size());
        if (pushed < samples.size()) dropped_.fetch_add(samples.size() - pushed, std::memory_order_relaxed);
    }

    /** Wątek rozpoznawania: zabiera najwyżej out.size() próbek, zwraca ile. */
    std::size_t pop(std::span<Sample> out) noexcept { return queue_.pop(out.data(), out.size()); }

    [[nodiscard]] std::size_t available() const noexcept { return queue_.read_available(); }
    [[nodiscard]] std::uint64_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }

private:
    boost::lockfree::spsc_queue<Sample> queue_;
    std::atomic<std::uint64_t> dropped_{0};
};

}  // namespace livesubs
