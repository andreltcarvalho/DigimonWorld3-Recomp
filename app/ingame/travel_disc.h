#pragma once
#include "travel_routes.h"
#include <filesystem>

namespace dw3app::ingame {
// Only unambiguous, original door records from the verified PAL overlays.
std::vector<TravelDoor> parse_pal_doors(uint16_t mode, std::span<const uint8_t> bytes);
std::vector<TravelDoor> read_pal_doors(const std::filesystem::path& disc_path);
}
