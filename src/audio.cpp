#include "audio.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <thread>

#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <miniaudio.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include "sample_queue.hpp"

namespace livesubs {

namespace {

using namespace std::chrono_literals;

/** Kolejka mieści tyle sekund dźwięku, zanim zacznie gubić próbki. */
constexpr std::size_t kQueueSeconds = 30;

std::string ma_error(std::string_view what, ma_result r) {
    return std::format("{}: {}", what, ma_result_description(r));
}

/** Kontekst miniaudio (lista urządzeń, backend) z automatycznym zwolnieniem. */
struct Context {
    ma_context ctx{};
    bool ok = false;
    Context() { ok = ma_context_init(nullptr, 0, nullptr, &ctx) == MA_SUCCESS; }
    ~Context() {
        if (ok) ma_context_uninit(&ctx);
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
};

struct DeviceLists {
    ma_device_info* playback = nullptr;
    ma_uint32 playback_count = 0;
    ma_device_info* capture = nullptr;
    ma_uint32 capture_count = 0;
};

std::expected<DeviceLists, std::string> devices(Context& c) {
    DeviceLists d;
    if (const auto r = ma_context_get_devices(&c.ctx, &d.playback, &d.playback_count, &d.capture, &d.capture_count);
        r != MA_SUCCESS) {
        return std::unexpected(ma_error("nie można odczytać listy urządzeń", r));
    }
    return d;
}

}  // namespace

std::string describe(const InputSpec& input) {
    return std::visit(
        overloaded{
            [](const LoopbackInput& l) {
                return l.device ? std::format("dźwięk komputera (wyjście nr {})", *l.device)
                                : std::string{"dźwięk komputera (domyślne wyjście)"};
            },
            [](const MicrophoneInput& m) {
                return m.device ? std::format("mikrofon (wejście nr {})", *m.device)
                                : std::string{"mikrofon (domyślne wejście)"};
            },
            [](const FileInput& f) {
                return std::format("plik {}{}", f.path.string(), f.realtime ? " (w czasie rzeczywistym)" : "");
            },
        },
        input);
}

std::expected<std::vector<DeviceInfo>, std::string> list_devices(DeviceKind kind) {
    Context c;
    if (!c.ok) return std::unexpected(std::string{"nie można zainicjować podsystemu audio"});
    auto lists = devices(c);
    if (!lists) return std::unexpected(lists.error());
    const auto* infos = kind == DeviceKind::playback ? lists->playback : lists->capture;
    const auto count = kind == DeviceKind::playback ? lists->playback_count : lists->capture_count;
    std::vector<DeviceInfo> out;
    for (ma_uint32 i = 0; i < count; ++i) out.push_back({i, infos[i].name, infos[i].isDefault != 0});
    return out;
}

// ── urządzenie na żywo ───────────────────────────────────────────────────────

struct LiveSource::Impl {
    Context context;
    ma_device device{};
    bool device_ok = false;
    SampleQueue<float> queue{kSampleRate * kQueueSeconds};
    std::string name;
    bool fill_silence = false;          // loopback: Windows nic nie wysyła, gdy nic nie gra
    std::chrono::steady_clock::time_point started{};
    std::uint64_t delivered = 0;        // próbki oddane rozpoznawaniu (z ciszą dopełnioną)
    /** chwila ostatniego pakietu z urządzenia (ns zegara steady_clock); zapis z wątku audio */
    std::atomic<std::int64_t> last_packet_ns{0};
    std::uint64_t filled = 0;           // próbki ciszy dopełnionej
    std::uint64_t fills = 0;            // ile razy dopełniano

    ~Impl() {
        if (device_ok) ma_device_uninit(&device);
    }

    /** Wątek audio miniaudio: tylko kopiowanie do kolejki bez blokad. */
    static void on_data(ma_device* dev, void*, const void* input, ma_uint32 frames) {
        auto* self = static_cast<Impl*>(dev->pUserData);
        if (input) self->queue.push({static_cast<const float*>(input), frames});
        self->last_packet_ns.store(std::chrono::steady_clock::now().time_since_epoch().count(),
                                  std::memory_order_relaxed);
    }
};

LiveSource::LiveSource(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
LiveSource::LiveSource(LiveSource&&) noexcept = default;
LiveSource& LiveSource::operator=(LiveSource&&) noexcept = default;
LiveSource::~LiveSource() = default;

std::expected<LiveSource, std::string> LiveSource::open(const InputSpec& input) {
    const bool loopback = std::holds_alternative<LoopbackInput>(input);
    if (!loopback && !std::holds_alternative<MicrophoneInput>(input)) {
        return std::unexpected(std::string{"LiveSource obsługuje tylko urządzenia (loopback, mikrofon)"});
    }
    const auto index = loopback ? std::get<LoopbackInput>(input).device : std::get<MicrophoneInput>(input).device;

    auto impl = std::make_unique<Impl>();
    if (!impl->context.ok) return std::unexpected(std::string{"nie można zainicjować podsystemu audio"});
#if !defined(_WIN32)
    if (loopback) {
        return std::unexpected(std::string{
            "przechwytywanie dźwięku komputera (loopback) działa tylko w systemie Windows (WASAPI); "
            "na Linuksie wybierz urządzenie „Monitor of …” jako mikrofon (--source mic --device N)"});
    }
#endif
    auto lists = devices(impl->context);
    if (!lists) return std::unexpected(lists.error());
    // dla loopback urządzeniem jest wyjście (głośniki), a nie wejście
    const auto* infos = loopback ? lists->playback : lists->capture;
    const auto count = loopback ? lists->playback_count : lists->capture_count;

    ma_device_config cfg = ma_device_config_init(loopback ? ma_device_type_loopback : ma_device_type_capture);
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 1;           // miniaudio miksuje kanały do mono
    cfg.sampleRate = kSampleRate;       // i przepróbkowuje
    cfg.dataCallback = &Impl::on_data;
    cfg.pUserData = impl.get();
    if (index) {
        if (*index >= count) {
            return std::unexpected(std::format("nie ma urządzenia nr {} (dostępne: 0–{}; zob. --list-devices)",
                                               *index, count == 0 ? 0 : count - 1));
        }
        cfg.capture.pDeviceID = &infos[*index].id;
        impl->name = infos[*index].name;
    } else {
        const auto* def = std::ranges::find_if(infos, infos + count, [](const ma_device_info& d) { return d.isDefault != 0; });
        impl->name = def != infos + count ? def->name : "urządzenie domyślne";
    }
    if (const auto r = ma_device_init(&impl->context.ctx, &cfg, &impl->device); r != MA_SUCCESS) {
        return std::unexpected(ma_error("nie można otworzyć urządzenia audio", r));
    }
    impl->device_ok = true;
    if (const auto r = ma_device_start(&impl->device); r != MA_SUCCESS) {
        return std::unexpected(ma_error("nie można uruchomić przechwytywania", r));
    }
    impl->name = std::format("{}: {}", loopback ? "dźwięk komputera" : "mikrofon", impl->name);
    impl->fill_silence = loopback;
    impl->started = std::chrono::steady_clock::now();
    return LiveSource{std::move(impl)};
}

std::size_t LiveSource::read(std::span<float> buffer) {
    auto& d = *impl_;
    // czekaj krótko na dane, żeby pętla nie kręciła się na pusto
    for (int i = 0; i < 5 && d.queue.available() < buffer.size() / 2; ++i) std::this_thread::sleep_for(10ms);
    auto got = d.queue.pop(buffer);
    const auto now = std::chrono::steady_clock::now();
    const auto last = std::chrono::steady_clock::time_point{
        std::chrono::steady_clock::duration{d.last_packet_ns.load(std::memory_order_relaxed)}};
    if (got == 0 && d.fill_silence && now - last > 300ms) {
        // WASAPI loopback nie przysyła pakietów, kiedy nic nie gra: bez dopełnienia
        // czas napisów stawałby w ciszy i rozjeżdżał się z zegarem (i z filmem).
        // Dopełnienie tylko przy prawdziwej ciszy (brak pakietów > 0,3 s): między
        // pakietami w trakcie mowy kolejka też bywa na chwilę pusta, a wstawione
        // tam zera model brał za pauzę i ucinał zdanie.
        const Seconds elapsed = now - d.started;
        const auto due = static_cast<std::uint64_t>(elapsed.count() * kSampleRate);
        constexpr std::uint64_t slack = kSampleRate / 5;
        if (due > d.delivered + slack) {
            got = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), due - d.delivered - slack));
            std::fill_n(buffer.begin(), got, 0.0f);
            d.filled += got;
            ++d.fills;
        }
    }
    d.delivered += got;
    return got;
}

std::string LiveSource::name() const { return impl_->name; }
std::uint64_t LiveSource::dropped() const { return impl_->queue.dropped(); }
std::uint64_t LiveSource::filled() const { return impl_->filled; }
std::uint64_t LiveSource::fills() const { return impl_->fills; }

// ── plik ─────────────────────────────────────────────────────────────────────

struct FileSource::Impl {
    ma_decoder decoder{};
    bool ok = false;
    bool at_end = false;
    bool realtime = false;
    std::string name;
    std::uint64_t frames_read = 0;
    ma_uint64 length = 0;
    std::chrono::steady_clock::time_point started{};

    ~Impl() {
        if (ok) ma_decoder_uninit(&decoder);
    }
};

FileSource::FileSource(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
FileSource::FileSource(FileSource&&) noexcept = default;
FileSource& FileSource::operator=(FileSource&&) noexcept = default;
FileSource::~FileSource() = default;

std::expected<FileSource, std::string> FileSource::open(const FileInput& input) {
    if (!std::filesystem::exists(input.path)) {
        return std::unexpected(std::format("plik '{}' nie istnieje", input.path.string()));
    }
    auto impl = std::make_unique<Impl>();
    const ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 1, kSampleRate);
#if defined(_WIN32)
    const auto r = ma_decoder_init_file_w(input.path.wstring().c_str(), &cfg, &impl->decoder);
#else
    const auto r = ma_decoder_init_file(input.path.string().c_str(), &cfg, &impl->decoder);
#endif
    if (r != MA_SUCCESS) {
        return std::unexpected(std::format("nie można odczytać pliku '{}' ({}); obsługiwane: WAV, MP3, FLAC",
                                           input.path.string(), ma_result_description(r)));
    }
    impl->ok = true;
    impl->realtime = input.realtime;
    impl->name = input.path.filename().string();
    ma_decoder_get_length_in_pcm_frames(&impl->decoder, &impl->length);
    return FileSource{std::move(impl)};
}

std::size_t FileSource::read(std::span<float> buffer) {
    auto& d = *impl_;
    if (d.at_end) return 0;
    if (d.realtime) {
        // nie wyprzedzaj zegara: próbka nr n jest dostępna po n / 16000 s
        if (d.frames_read == 0) d.started = std::chrono::steady_clock::now();
        const auto due = d.started + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                         Seconds{static_cast<double>(d.frames_read) / kSampleRate});
        std::this_thread::sleep_until(due);
    }
    ma_uint64 got = 0;
    const auto r = ma_decoder_read_pcm_frames(&d.decoder, buffer.data(), buffer.size(), &got);
    d.frames_read += got;
    if (r != MA_SUCCESS || got == 0) d.at_end = true;
    return static_cast<std::size_t>(got);
}

bool FileSource::finished() const { return impl_->at_end; }
std::string FileSource::name() const { return std::format("plik {}", impl_->name); }
Seconds FileSource::duration() const { return Seconds{static_cast<double>(impl_->length) / kSampleRate}; }

}  // namespace livesubs
