// Napisy na ekranie poza Windows: jeszcze nie zrobione (wersja alfa).
#include "overlay.hpp"

namespace livesubs {

struct Overlay::Impl {};

Overlay::Overlay(std::unique_ptr<Impl> impl) : impl_{std::move(impl)} {}
Overlay::Overlay(Overlay&&) noexcept = default;
Overlay& Overlay::operator=(Overlay&&) noexcept = default;
Overlay::~Overlay() = default;

std::expected<Overlay, std::string> Overlay::open(Options) {
    return std::unexpected(std::string{"napisy na ekranie (--overlay) działają na razie tylko w systemie Windows"});
}

void Overlay::show_partial(std::string) {}
void Overlay::show_final(std::string) {}

}  // namespace livesubs
