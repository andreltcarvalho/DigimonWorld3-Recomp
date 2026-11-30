#include "travel_disc.h"
#include "travel_stage_ids.h"
#include "psxdisc/iso9660.h"
#include <set>
#include <string>

namespace dw3app::ingame {
namespace {
constexpr uint32_t stage_base = 0x800A5DE0, field_state = 0x80099D80;
uint16_t half(std::span<const uint8_t> b, size_t i) {
    return uint16_t(b[i] | (uint16_t(b[i+1]) << 8));
}
uint32_t word(std::span<const uint8_t> b, size_t i) {
    return uint32_t(half(b,i)) | (uint32_t(half(b,i+2)) << 16);
}
// Recognise a compiler-emitted LUI/ADDIU constant, including a different destination register.
uint32_t constant(uint32_t a, uint32_t b) {
    if ((a >> 26) != 15 || (b >> 26) != 9 || ((a >> 16) & 31) != ((b >> 21) & 31)) return 0;
    return ((a & 0xffff) << 16) + static_cast<int16_t>(b);
}
}

std::vector<TravelDoor> parse_pal_doors(uint16_t mode, std::span<const uint8_t> bytes) {
    std::set<uint32_t> pointers;
    for (size_t i = 8; i + 4 <= bytes.size(); i += 4) {
        const uint32_t sw = word(bytes,i), add = word(bytes,i-4);
        if ((sw >> 26) != 43 || (sw & 0xffff) != 20 || ((sw >> 16) & 31) != ((add >> 16) & 31)) continue;
        const uint32_t ptr = constant(word(bytes,i-8), add);
        if (ptr < stage_base || ptr - stage_base >= bytes.size() || (ptr & 3)) continue;
        // The store must target the field state's slots pointer, not a stack or unrelated object.
        const uint32_t base = (sw >> 21) & 31;
        bool field = false;
        const size_t start = i > 320 ? i - 320 : 4;
        for (size_t j = i-8; j >= start && j >= 4; j -= 4) {
            const uint32_t a = word(bytes,j);
            if (((a >> 16) & 31) == base) {
                for (size_t back = 4; back <= 16 && back <= j; back += 4)
                    if (constant(word(bytes,j-back),a) == field_state) { field = true; break; }
                if (field) break;
            }
            if (j == 4) break;
        }
        if (field) pointers.insert(ptr);
    }
    // Multiple slot tables may depend on the stage's story setup. Do not guess.
    if (pointers.size() != 1) return {};
    std::vector<TravelDoor> out;
    for (size_t i = *pointers.begin() - stage_base, n = 0; i + 24 <= bytes.size() && n < 256; i += 24, ++n) {
        const uint16_t type = half(bytes,i+8), to = half(bytes,i+10);
        if (type == 0) return out;
        if (type != 1) continue;
        const uint16_t dir = half(bytes,i+16);
        if (to < 0x200 || to > 0x2d6 || dir > 7) continue;
        out.push_back({{mode,to,static_cast<int16_t>(half(bytes,i+12)),static_cast<int16_t>(half(bytes,i+14)),
            static_cast<uint8_t>(dir),false,true,half(bytes,i+20),half(bytes,i+22)},
            {half(bytes,i),half(bytes,i+2)},{half(bytes,i+4),half(bytes,i+6)}});
    }
    return {}; // Missing terminator: reject the entire table.
}

std::vector<TravelDoor> read_pal_doors(const std::filesystem::path& path) {
    auto disc = psxdisc::Disc::open(path);
    if (!disc) return {};
    const auto root = psxdisc::find_hidden_root(*disc);
    if (!root || *root != 475) return {};
    const auto files = psxdisc::walk(*disc,*root,2048,"AAA/");
    std::vector<TravelDoor> out;
    for (size_t i = 0; i < kTravelStageIds.size(); ++i) {
        if (!kTravelStageIds[i]) continue;
        const std::string name = "AAA/PRO/WSTAG" + std::to_string(kTravelStageIds[i]) + ".PRO";
        for (const auto& f : files) if (f.path == name && f.size < 0x20000) {
            auto doors = parse_pal_doors(static_cast<uint16_t>(0x200 + i),disc->read_file(f.lba,f.size));
            out.insert(out.end(),doors.begin(),doors.end());
            break;
        }
    }
    return out;
}
}
