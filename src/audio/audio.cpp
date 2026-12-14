#include "audio/audio.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <thread>

#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#pragma warning(push, 0)  // ostrzeżenia z cudzego nagłówka nie zasłaniają własnych
#include <miniaudio.h>
#pragma warning(pop)

#include "audio/auto_gain.hpp"
#include "audio/sample_queue.hpp"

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
    /** loopback: na części laptopów sygnał jest już ściszony suwakiem głośności (zob. auto_gain.hpp) */
    std::optional<AutoGain> gain;
    std::chrono::steady_clock::time_point started{};
    std::uint64_t delivered = 0;        // próbki oddane rozpoznawaniu (z ciszą dopełnioną)
    /** chwila ostatniego pakietu z urządzenia (ns zegara steady_clock); zapis z wątku audio */
    std::atomic<std::int64_t> last_packet_ns{0};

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
    if (loopback) impl->gain.emplace(kSampleRate);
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
        }
    }
    if (d.gain) d.gain->process(buffer.first(got));
    d.delivered += got;
    return got;
}

std::string LiveSource::name() const { return impl_->name; }
std::uint64_t LiveSource::dropped() const { return impl_->queue.dropped(); }

// ── plik ─────────────────────────────────────────────────────────────────────

struct FileSource::Impl {
    ma_decoder decoder{};
    bool ok = false;
    bool at_end = false;
    std::string name;
    ma_uint64 length = 0;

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
    const auto r = ma_decoder_init_file_w(input.path.wstring().c_str(), &cfg, &impl->decoder);
    if (r != MA_SUCCESS) {
        return std::unexpected(std::format("nie można odczytać pliku '{}' ({}); obsługiwane: WAV, MP3, FLAC",
                                           input.path.string(), ma_result_description(r)));
    }
    impl->ok = true;
    impl->name = input.path.filename().string();
    ma_decoder_get_length_in_pcm_frames(&impl->decoder, &impl->length);
    return FileSource{std::move(impl)};
}

std::size_t FileSource::read(std::span<float> buffer) {
    auto& d = *impl_;
    if (d.at_end) return 0;
    ma_uint64 got = 0;
    const auto r = ma_decoder_read_pcm_frames(&d.decoder, buffer.data(), buffer.size(), &got);
    if (r != MA_SUCCESS || got == 0) d.at_end = true;
    return static_cast<std::size_t>(got);
}

bool FileSource::finished() const { return impl_->at_end; }
std::string FileSource::name() const { return std::format("plik {}", impl_->name); }
Seconds FileSource::duration() const { return Seconds{static_cast<double>(impl_->length) / kSampleRate}; }

// ── odtwarzanie ──────────────────────────────────────────────────────────────

struct Player::Impl {
    ma_decoder decoder{};
    ma_device device{};
    bool decoder_ok = false;
    bool device_ok = false;
    bool playing = false;
    ma_uint64 length = 0;
    std::atomic<ma_uint64> frame{0};  // pisane w wątku dźwięku
    std::atomic<bool> at_end{false};

    ~Impl() {
        if (device_ok) ma_device_uninit(&device);
        if (decoder_ok) ma_decoder_uninit(&decoder);
    }
};

Player::Player(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
Player::Player(Player&&) noexcept = default;
Player& Player::operator=(Player&&) noexcept = default;
Player::~Player() = default;

std::expected<Player, std::string> Player::open(const std::filesystem::path& path) {
    auto impl = std::make_unique<Impl>();
    const ma_decoder_config dcfg = ma_decoder_config_init(ma_format_f32, 0, 0);  // kanały i częstotliwość z pliku
    if (const auto r = ma_decoder_init_file_w(path.wstring().c_str(), &dcfg, &impl->decoder); r != MA_SUCCESS) {
        return std::unexpected(ma_error(std::format("nie można odczytać pliku '{}'", path.filename().string()), r));
    }
    impl->decoder_ok = true;
    ma_decoder_get_length_in_pcm_frames(&impl->decoder, &impl->length);

    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = impl->decoder.outputChannels;
    cfg.sampleRate = impl->decoder.outputSampleRate;
    cfg.pUserData = impl.get();
    cfg.dataCallback = [](ma_device* device, void* out, const void*, ma_uint32 count) {
        auto& d = *static_cast<Impl*>(device->pUserData);
        ma_uint64 got = 0;
        ma_decoder_read_pcm_frames(&d.decoder, out, count, &got);  // reszta bufora: cisza
        d.frame += got;
        if (got < count) d.at_end = true;
    };
    if (const auto r = ma_device_init(nullptr, &cfg, &impl->device); r != MA_SUCCESS) {
        return std::unexpected(ma_error("nie można otworzyć wyjścia dźwięku", r));
    }
    impl->device_ok = true;
    return Player{std::move(impl)};
}

void Player::play() {
    auto& d = *impl_;
    if (d.at_end) seek(Timecode{});
    if (!d.playing && ma_device_start(&d.device) == MA_SUCCESS) d.playing = true;
}

void Player::pause() {
    auto& d = *impl_;
    if (d.playing) ma_device_stop(&d.device);  // czeka, aż wątek dźwięku skończy
    d.playing = false;
}

void Player::seek(Timecode at) {
    auto& d = *impl_;
    const bool was_playing = d.playing && !d.at_end;
    pause();
    const auto frame = std::min(static_cast<ma_uint64>(at.seconds() * d.decoder.outputSampleRate), d.length);
    ma_decoder_seek_to_pcm_frame(&d.decoder, frame);
    d.frame = frame;
    d.at_end = false;
    if (was_playing) play();
}

bool Player::playing() const { return impl_->playing && !impl_->at_end; }
bool Player::finished() const { return impl_->at_end; }
Timecode Player::position() const {
    return Timecode::from_seconds(static_cast<double>(impl_->frame) / impl_->decoder.outputSampleRate);
}
Seconds Player::duration() const { return Seconds{static_cast<double>(impl_->length) / impl_->decoder.outputSampleRate}; }

}  // namespace livesubs
