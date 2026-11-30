// Gameplay options that change what the game does: random encounters, the party's invulnerability and experience.
// Each is a host override of one game function (see docs/ARCHITECTURE.md, "Host overrides"); the options are read from
// the controller every time the function runs, so a change takes effect at once.
#pragma once

#include "controller.h"
#include "dw3/machine.h"
#include <array>
#include <functional>
#include "travel_disc.h"

namespace dw3app::ingame {

class GameplayHooks {
public:
    // At most one instance per process may exist at a time; the machine and the controller must outlive it.
    GameplayHooks(dw3::Machine& machine, SettingsController& controller);
    ~GameplayHooks();
    GameplayHooks(const GameplayHooks&) = delete;
    GameplayHooks& operator=(const GameplayHooks&) = delete;
    void reset_xp_report() { xp_eligibility_valid_ = false; xp_report_active_ = false; quick_row_ = quick_owner_ = quick_window_ = quick_report_ = quick_report_owner_ = quick_report_window_ = 0; }
    bool xp_checkpoint_blocked(uint32_t mode) const {
        return (mode == 6 || mode == 0x14) &&
            (controller_.active().gameplay.xp_share || xp_report_active_);
    }
    void reset_travel_confirmation() { travel_pending_ = 0; }
    void configure_travel(std::filesystem::path disc, std::function<void(const std::string&)> notify) {
        travel_disc_ = std::move(disc); travel_notify_ = std::move(notify);
    }
    void observe_game_mode(uint32_t mode) {
        if (mode == 6 && previous_mode_ != 6) reset_xp_report();
        previous_mode_ = mode;
        if (mode != 0x10) travel_pending_ = 0;
        if (mode != 0x14) quick_row_ = quick_owner_ = quick_window_ = quick_report_ = quick_report_owner_ = quick_report_window_ = 0;
    }

private:
    friend struct GameplayHook;
    dw3::Machine& machine_;
    SettingsController& controller_;
    std::array<bool, 3> xp_eligible_{};
    bool xp_eligibility_valid_ = false;
    bool xp_report_active_ = false;
    uint32_t previous_mode_ = 0;
    uint32_t quick_row_ = 0, quick_owner_ = 0, quick_window_ = 0;
    uint32_t quick_report_ = 0, quick_report_owner_ = 0, quick_report_window_ = 0;
    std::filesystem::path travel_disc_;
    std::function<void(const std::string&)> travel_notify_;
    std::vector<TravelDoor> travel_doors_;
    bool travel_loaded_ = false;
    uint32_t travel_pending_ = 0;
};

}  // namespace dw3app::ingame
