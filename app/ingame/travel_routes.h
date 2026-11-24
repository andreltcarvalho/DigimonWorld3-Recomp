#pragma once

#include <cstdint>
#include <algorithm>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace dw3app::ingame {

// Host-only representation of an original field exit. The adapter must evaluate
// the original event conditions before constructing this snapshot.
struct TravelExit {
    uint16_t from, to;
    int16_t x, y;
    uint8_t direction;
    bool open, door;
    uint16_t place = 0, place_arg = 0;
};

struct TravelCondition { uint16_t code, value; };
struct TravelDoor { TravelExit exit; TravelCondition first, second; };

// PAL checkCondition dispatches 0x70 to the global story-progress equality
// predicate (including its negated form). Unlike local warp predicates it is
// valid to evaluate from the world map, even for doors in other stages.
inline bool travel_condition_supported(uint16_t code) {
    if (code == 0xffff) return true;
    const auto kind = (code >> 8) & 0xfe;
    return (kind != 0 && kind <= 0x40) || kind == 0x60 || kind == 0x70;
}

// Conservative route policy: every edge must be currently walkable, and the
// destination must have previously been visited. Never use a guessed spawn.
inline std::optional<TravelExit> travel_route(uint16_t home, uint16_t destination,
                                             std::span<const uint16_t> visited,
                                             std::span<const TravelExit> exits) {
    if (home == destination) return std::nullopt;
    bool visited_destination = false;
    for (auto map : visited) visited_destination |= map == destination;
    if (!visited_destination) return std::nullopt;
    std::vector<uint16_t> queue{home};
    for (std::size_t i = 0; i < queue.size(); ++i) {
        for (const auto& edge : exits) {
            if (!edge.open || !edge.door || edge.from != queue[i]) continue;
            bool known = false;
            for (auto map : visited) known |= map == edge.to;
            if (!known) continue;
            if (edge.to == destination && edge.door) return edge;
            bool seen = false;
            for (auto map : queue) seen |= map == edge.to;
            if (!seen) queue.push_back(edge.to);
        }
    }
    return std::nullopt;
}

// A visited area is not proof that it remains accessible. Require a continuous
// open path and a return path in the current story state. Scripted transports
// are not represented by these door records and must be verified separately.
inline std::optional<TravelExit> travel_area_route(uint16_t home, uint8_t target_area,
    std::span<const uint16_t> visited, std::span<const TravelExit> exits,
    const std::function<uint8_t(uint16_t)>& area_of) {
    if (area_of(home) == target_area) return std::nullopt;
    auto known = [&](uint16_t m) { return std::find(visited.begin(),visited.end(),m) != visited.end(); };
    if (!known(home)) return std::nullopt;
    for (auto m : visited) {
        if (area_of(m) != target_area || !travel_route(m,home,visited,exits)) continue;
        if (auto route = travel_route(home,m,visited,exits)) return route;
    }
    return std::nullopt;
}

} // namespace dw3app::ingame
