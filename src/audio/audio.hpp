#pragma once
// Źródła dźwięku: to, co gra komputer (WASAPI loopback), mikrofon, plik.
// Każde daje próbki float, mono, 16 kHz (tak jak oczekuje model); zamianę
// formatu i częstotliwości wykonuje miniaudio. Player odtwarza plik na
// głośnikach (napisy do rozpoznanego pliku).
//
// Zagadnienia C++: std::variant (InputSpec) + std::visit z „overloaded”
// (szablon o zmiennej liczbie argumentów), koncept SampleSource,
// std::expected, std::atomic (pozycja odtwarzania z wątku dźwięku).

#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "subtitles/timecode.hpp"

namespace livesubs {

inline constexpr std::uint32_t kSampleRate = 16000;

/** Dźwięk odtwarzany przez komputer (np. film w przeglądarce). */
struct LoopbackInput {
    std::optional<std::size_t> device;  // numer z --list-devices; brak = domyślne wyjście
};
/** Mikrofon lub inne wejście. */
struct MicrophoneInput {
    std::optional<std::size_t> device;
};
/** Plik WAV / MP3 / FLAC. */
struct FileInput {
    std::filesystem::path path;
};

using InputSpec = std::variant<LoopbackInput, MicrophoneInput, FileInput>;

/** Pomocnik do std::visit: zbiór lambd jako jeden obiekt z wieloma operator(). */
template <typename... Fs>
struct overloaded : Fs... {
    using Fs::operator()...;
};

enum class DeviceKind { playback, capture };

struct DeviceInfo {
    std::size_t index;
    std::string name;
    bool is_default;
};

/** Urządzenia wyjściowe (dla loopback) albo wejściowe (mikrofony). */
[[nodiscard]] std::expected<std::vector<DeviceInfo>, std::string> list_devices(DeviceKind kind);

/** Źródło próbek dla pętli rozpoznawania. */
template <typename S>
concept SampleSource = requires(S s, const S cs, std::span<float> buffer) {
    /** Kopiuje do bufora dostępne próbki (może chwilę poczekać); 0 = na razie brak. */
    { s.read(buffer) } -> std::same_as<std::size_t>;
    /** Koniec danych (plik się skończył). */
    { cs.finished() } -> std::convertible_to<bool>;
    /** Opis do wyświetlenia. */
    { cs.name() } -> std::convertible_to<std::string>;
};

/** Urządzenie audio (loopback lub mikrofon) przechwytywane w osobnym wątku. */
class LiveSource {
public:
    static std::expected<LiveSource, std::string> open(const InputSpec& input);

    LiveSource(LiveSource&&) noexcept;
    LiveSource& operator=(LiveSource&&) noexcept;
    ~LiveSource();

    std::size_t read(std::span<float> buffer);
    [[nodiscard]] bool finished() const { return false; }
    [[nodiscard]] std::string name() const;
    /** Próbki zgubione, bo rozpoznawanie nie nadążało (kolejka pełna). */
    [[nodiscard]] std::uint64_t dropped() const;

private:
    struct Impl;
    explicit LiveSource(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

/** Plik audio dekodowany do 16 kHz mono. */
class FileSource {
public:
    static std::expected<FileSource, std::string> open(const FileInput& input);

    FileSource(FileSource&&) noexcept;
    FileSource& operator=(FileSource&&) noexcept;
    ~FileSource();

    std::size_t read(std::span<float> buffer);
    [[nodiscard]] bool finished() const;
    [[nodiscard]] std::string name() const;
    [[nodiscard]] Seconds duration() const;

private:
    struct Impl;
    explicit FileSource(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

static_assert(SampleSource<LiveSource> && SampleSource<FileSource>);

/** Odtwarzanie pliku na domyślnym wyjściu dźwięku; pozycja do zgrania napisów. */
class Player {
public:
    static std::expected<Player, std::string> open(const std::filesystem::path& path);

    Player(Player&&) noexcept;
    Player& operator=(Player&&) noexcept;
    ~Player();

    /** Odtwarza (od początku, jeśli plik się skończył). */
    void play();
    void pause();
    void seek(Timecode at);
    [[nodiscard]] bool playing() const;
    [[nodiscard]] bool finished() const;
    [[nodiscard]] Timecode position() const;
    [[nodiscard]] Seconds duration() const;

private:
    struct Impl;
    explicit Player(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace livesubs
