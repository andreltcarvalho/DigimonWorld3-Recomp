#include "gameplay.h"
#include "game_addresses.h"

#include "dw3/recomp.h"
#include "gameplay_scaling.h"
#include "settings_screen.h"
#include <array>
#include <algorithm>
#include <cstdio>

namespace dw3app::ingame {
namespace {

// FIELDSTG, once per field frame. While the party stands on ground with random encounters it counts a countdown down
// by the area's rate; at zero or below it starts a battle (which sets game_addresses().battlePending) and draws a new countdown.

// FIGHTSTG attack task (one per attack, run every frame). +80 is the side of the attacker.
constexpr uint32_t kAttackerSide = 80;
// Combatants: 32-byte records, three per side, the party's first at game_addresses().records and the enemies' 96 bytes after;
// game_addresses().active holds, per side, the index of the member being acted on. The attacker's side is 0 for the party.
constexpr uint32_t kRecordSize = 32, kSideStride = 96, kHp = 8;
constexpr uint32_t kPartySide = 0, kEnemySide = 1;
constexpr uint16_t kLift = 0x4000;

// STFGTREP (the battle results screen, game mode 0x14): each party member's row finalises its experience share in
// the method at game_addresses().finaliseShare (a0 = row; the share is at +96, the done flag at +100, the share is returned). The
// results screen prints that share and the grant adds it to the member's total (capped at 999999), so scaling it
// there, once, keeps the printed figure equal to the amount granted. The overlay's code overlaps other mode overlays
// at this address, so the override only acts in the results mode and when the function holds the instructions of this
// overlay.
constexpr uint32_t kShare = 96, kShareFinalised = 100;
constexpr uint32_t kResultsMode = 0x14;
constexpr uint32_t kBattleMode = 6;
constexpr uint32_t kBattleRewardCount = 335; // STFGTREP_rewards, both retail editions

// Message windows (field dialogue, menus, battle text), MAIN, once per frame; a0 is the window. State +12 is 1 while the
// text prints. It prints with a delay: the halfword at +170 is the frames between characters and +168 counts them; each
// time it is passed the halfword at +164 (the position printed so far, from the start at +166) goes up by one, and the
// byte at +193 enables the typewriter while the byte at +195 is set once the box is full. game_addresses().measureBox is the function
// that, for a window in state 1, stores the position of the end of the box in +164 (what pressing a button does).
constexpr uint32_t kWindowState = 12, kWindowPrinted = 164, kWindowTimer = 168, kWindowDelay = 170;
constexpr uint32_t kWindowTypewriter = 193, kWindowBoxFull = 195;
constexpr uint32_t kWindowPrinting = 1;

enum Encounters { kNormal, kHalf, kOff, kDouble };

}  // namespace

struct GameplayHook {
    static inline GameplayHooks* instance = nullptr;

    // PAL STSTATUS world map: its cursor, visited-area list and normal mode request.
    // No new story flags or persistent save fields are introduced.
    static void map_tick(RecompContext* ctx) {
        auto& self = *instance;
        constexpr uint32_t fn = 0x800986C0, game = 0x80048D34;
        constexpr uint32_t area_table = 0x8009B5FC, condition_ptr = 0x80048ACC;
        auto original = [&] { self.machine_.lookup_original(fn)(ctx); };
        const uint32_t screen = ctx->r[4];
        Guest g(ctx);
        if (ctx->resume || !self.controller_.active().gameplay.fast_travel ||
            g.r32(game_addresses().gameMode) != 0x10 || g.r32(fn) != 0x27BDFFE0 ||
            g.r32(fn+4) != 0xAFB20018 || screen < 0x80000000 || screen >= 0x801FF000 ||
            g.r32(screen+12) != 1) { self.travel_pending_ = 0; return original(); }
        const uint32_t spot = g.r32(screen+388), half = g.r32(screen+120);
        const uint32_t home = g.r32(game+0x34);
        const bool valid = g.r32(screen+384) == 1 && spot >= 1 && spot <= 46 && half <= 1 &&
            g.r32(screen+168+4*(spot-1)) == 1 && home >= 0x200 && home <= 0x2d6;
        const bool confirm = g.pressed(kConfirm,false);
        const bool moving = g.pressed(kUp,true) || g.pressed(kDown,true) || g.pressed(kLeft,true) || g.pressed(kRight,true);
        const bool cancel = g.pressed(kCancel,false) || g.pressed(kMenuClose,false);
        const uint32_t key = (home << 8) | spot;
        if (!valid || moving || cancel || self.travel_pending_ != key) self.travel_pending_ = 0;
        original();
        if (g.r32(screen+12) != 1 || g.r32(screen+388) != spot || g.r32(screen+120) != half ||
            g.r32(game+0x34) != home) { self.travel_pending_ = 0; return; }
        if (!valid || moving || cancel || !confirm) return;
        auto notify = [&](const std::string& s) { if (self.travel_notify_) self.travel_notify_(s); };
        if (!self.travel_loaded_) {
            self.travel_loaded_ = true;
            self.travel_doors_ = read_pal_doors(self.travel_disc_);
            std::fprintf(stderr,"Fast travel: %zu original door records\n",self.travel_doors_.size());
        }
        if (self.travel_doors_.empty()) { notify("Fast travel: map unavailable"); return; }
        if ((g.r8(area_table + (home & 0xff)) & 0x7f) == spot-1) {
            notify("Fast travel: already here"); return;
        }
        const uint32_t check = g.r32(condition_ptr), request = g.r32(game+0x270c);
        if (check < 0x80010000 || check >= 0x80040000 || request < 0x80010000 || request >= 0x80040000 ||
            g.r32(game+0x26c4) != 0x1000 || g.r32(game+0x26c8) != 0) {
            self.travel_pending_ = 0;
            notify("Fast travel: unavailable here"); return;
        }
        // Calls below are pure game-state queries. Preserve the original task's registers.
        std::array<uint32_t,32> regs;
        std::copy_n(ctx->r,32,regs.begin());
        const auto hi = ctx->hi, lo = ctx->lo;
        auto restore = [&] { std::copy(regs.begin(),regs.end(),ctx->r); ctx->hi = hi; ctx->lo = lo; };
        auto condition = [&](TravelCondition c) {
            if (c.code == 0xffff) return true;
            // Exclude local event/warp predicates whose answer could differ on another map.
            if (!travel_condition_supported(c.code)) return false;
            const bool result = g.call(check,c.code,c.value) == 1;
            restore(); return result;
        };
        std::vector<uint16_t> visited;
        const uint16_t first = half ? 0x270 : 0x200, last = half ? 0x2d6 : 0x26f;
        if (home < first || home > last) { notify("Fast travel: unavailable here"); return; }
        for (uint16_t m = first; m <= last; ++m)
            if (condition({static_cast<uint16_t>(0x2000 | (m & 0xff)),1})) visited.push_back(m);
        std::vector<TravelExit> exits;
        for (const auto& door : self.travel_doors_) {
            auto e = door.exit;
            if (e.from < first || e.from > last || e.to < first || e.to > last) continue;
            e.open = condition(door.first) && condition(door.second);
            exits.push_back(e);
        }
        const auto route = travel_area_route(static_cast<uint16_t>(home),static_cast<uint8_t>(spot-1),visited,exits,
            [&](uint16_t m) { return static_cast<uint8_t>(g.r8(area_table + (m & 0xff)) & 0x7f); });
        if (!route) {
            self.travel_pending_ = 0;
            std::fprintf(stderr,"Fast travel: blocked (origin=%03x, area=%u, visited=%zu, open exits=%zu)\n",
                home,spot-1,visited.size(),static_cast<size_t>(std::count_if(exits.begin(),exits.end(),[](const auto& e){return e.open;})));
            notify("Fast travel: no open route"); return;
        }
        if (self.travel_pending_ != key) {
            self.travel_pending_ = key;
            notify("Press confirm again to travel"); return;
        }
        self.travel_pending_ = 0;
        const auto& e = *route;
        // Use the original door's arrival fields and game's mode transition, not a fabricated spawn.
        g.w32(game+0x34,e.to);
        g.w32(game+0x38,static_cast<uint32_t>(static_cast<int32_t>(e.x)*256));
        g.w32(game+0x3c,static_cast<uint32_t>(static_cast<int32_t>(e.y)*256));
        g.w32(game+0x40,e.direction);
        g.w16(game+0x44,e.place);
        g.w16(game+0x46,e.place_arg);
        g.w32(screen+12,3); // normal map TASK_KILL
        g.call(request,e.to,0);
        restore();
        notify("Fast travel");
    }

    static bool living_member(RecompContext* ctx, uint32_t index) {
        const auto& self = *instance;
        return index < 3 && self.xp_eligibility_valid_ && self.xp_eligible_[index] &&
               dw3_read32(ctx, game_addresses().partyMemberIds + index * 4) < 8;
    }

    // WFIGHTMN writes 1 HP back to a defeated partner before opening results.
    // Capture the real battle HP before that conversion, including bench members.
    static void battle_finish_tick(RecompContext* ctx) {
        auto& self = *instance;
        const auto& a = game_addresses();
        auto original = [&] { self.machine_.lookup_original(a.battleFinishTick)(ctx); };
        const uint32_t task = ctx->r[4];
        if (ctx->resume || dw3_read32(ctx, a.gameMode) != kBattleMode ||
            dw3_read32(ctx, a.battleFinishTick) != 0x27BDFFD0u ||
            dw3_read32(ctx, a.battleFinishTick + 4) != 0xAFB40020u ||
            task < 0x80000000u || task >= 0x801FF000u || dw3_read32(ctx, task + 20) != 0) return original();
        self.reset_xp_report();
        std::array<bool, 3> eligible{};
        for (uint32_t i = 0; i < 3; ++i)
            eligible[i] = dw3_read32(ctx, a.partyMemberIds + i * 4) < 8 &&
                static_cast<int16_t>(dw3_read16(ctx, a.records + i * kRecordSize + kHp)) > 0;
        original();
        if (dw3_read32(ctx, task + 20) == 1) {
            self.xp_eligible_ = eligible;
            self.xp_eligibility_valid_ = true;
        }
    }

    // Stock report initialization calls boostExp and populates report->exp only
    // for fought partners. Temporarily expose living bench members as eligible
    // so the original UI and grant sequence includes them, then restore the flags.
    static void report_tick(RecompContext* ctx) {
        auto& self = *instance;
        const auto& a = game_addresses();
        auto original = [&] { self.machine_.lookup_original(a.reportTick)(ctx); };
        const uint32_t report = ctx->r[4];
        if (ctx->resume ||
            dw3_read32(ctx, a.gameMode) != kResultsMode ||
            dw3_read32(ctx, a.reportTick) != 0x27BDFFD0u ||
            dw3_read32(ctx, a.finaliseShareSignatureAt) != a.finaliseShareSignature ||
            report < 0x80000000u || report >= 0x801FF000u) return original();
        self.quick_report_ = self.quick_report_owner_ = self.quick_report_window_ = 0;
        // Parent report substate 8 displays the current partner's XP award.
        // Substate 8 then advances to the original growth/skill sequence.
        if (self.controller_.active().gameplay.quick_battle_results &&
            dw3_read32(ctx, report + 12) == 1 && dw3_read32(ctx, report + 16) == 8) {
            const uint32_t owner = ctx->r[5];
            if (owner >= 0x80000000u && owner < 0x801FF000u) {
                const uint32_t window = dw3_read32(ctx, owner + 8);
                if (window >= 0x80000000u && window < 0x801FF000u &&
                    dw3_read32(ctx, window + 296) == a.measureBox &&
                    dw3_read32(ctx, window + 360) == a.measureBox + 0x4b0 &&
                    dw3_read32(ctx, window + 368) == a.measureBox + 0x4c8) {
                    self.quick_report_ = report;
                    self.quick_report_owner_ = owner;
                    self.quick_report_window_ = window;
                }
            }
        }
        if (dw3_read32(ctx, report + 12) != 0 || dw3_read32(ctx, report + 16) != 1) return original();
        self.xp_report_active_ = self.controller_.active().gameplay.xp_share && self.xp_eligibility_valid_;
        if (!self.xp_report_active_) return original();
        std::array<uint8_t, 3> fought{};
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t addr = a.battleRewardId + 6 + 4 * i;
            fought[i] = dw3_read8(ctx, addr);
            dw3_write8(ctx, addr, living_member(ctx, i) ? 1 : 0);
        }
        original();
        for (uint32_t i = 0; i < 3; ++i) dw3_write8(ctx, a.battleRewardId + 6 + 4 * i, fought[i]);
        if (dw3_read32(ctx, report + 96) > 0 && dw3_read32(ctx, report + 96) <= 3) {
            std::fprintf(stderr, "XP share: eligible=%d,%d,%d awards=%u,%u,%u\n",
                static_cast<int>(self.xp_eligible_[0]), static_cast<int>(self.xp_eligible_[1]), static_cast<int>(self.xp_eligible_[2]),
                dw3_read32(ctx, report + 100), dw3_read32(ctx, report + 104), dw3_read32(ctx, report + 108));
        }
    }

    // The original results task already grants form XP, levels and skills.
    // Override only its inputs for substate 20, leaving the rest of the task intact.
    static void report_partner_tick(RecompContext* ctx) {
        auto& self = *instance;
        const auto& a = game_addresses();
        auto original = [&] { self.machine_.lookup_original(a.reportPartnerTick)(ctx); };
        const uint32_t row = ctx->r[4];
        const auto ram = [](uint32_t p) { return p >= 0x80000000u && p < 0x801FF000u; };
        if (ctx->resume ||
            dw3_read32(ctx, a.gameMode) != kResultsMode ||
            dw3_read32(ctx, a.reportPartnerTick) != 0x27BDFFD8u ||
            dw3_read32(ctx, a.finaliseShareSignatureAt) != a.finaliseShareSignature ||
            !ram(row)) return original();
        const uint32_t state = dw3_read32(ctx, row + 16);
        const uint32_t notice = dw3_read32(ctx, row + 20);
        // Both retail report dispatchers share these wait states. Type 0 is
        // form level-up, type 3 partner level-up. Types 1/2/4/5 are other
        // announcements and retain manual confirmation. Let the original
        // window code finish printing/closing and advance its own state.
        if (self.quick_row_ == row) self.quick_row_ = self.quick_owner_ = self.quick_window_ = 0;
        if (self.controller_.active().gameplay.quick_battle_results &&
            ((state == 25 && notice == 0) || (state == 45 && notice == 3))) {
            const uint32_t owner = ctx->r[5];
            const uint32_t report = dw3_read32(ctx, row + 80);
            if (ram(owner) && ram(report)) {
                const uint32_t window = dw3_read32(ctx, owner + 44);
                // Verify the retail MAIN window methods, not just a plausible pointer.
                if (ram(window) && dw3_read32(ctx, window + 296) == a.measureBox &&
                    dw3_read32(ctx, window + 360) == a.measureBox + 0x4b0 &&
                    dw3_read32(ctx, window + 368) == a.measureBox + 0x4c8 &&
                    !dw3_read8(ctx, window + kWindowBoxFull)) {
                    // Confirmation is actually consumed by MAIN's independent
                    // window task, not the report task (which only draws the prompt).
                    self.quick_row_ = row;
                    self.quick_owner_ = owner;
                    self.quick_window_ = window;
                }
            }
            return original();
        }
        if (!self.xp_report_active_ || !self.xp_eligibility_valid_ || state != 20) return original();
        const uint32_t index = dw3_read32(ctx, row + 92), slot = dw3_read32(ctx, row + 232);
        if (index >= 3 || slot >= 3) return original();
        const uint32_t member = dw3_read32(ctx, a.partyMemberIds + index * 4);
        const uint32_t report = dw3_read32(ctx, row + 80);
        if (member >= 8 || !ram(report)) return original();
        const uint32_t stats = a.partnerStats + member * 988;
        const bool alive = living_member(ctx, index);
        // getPartnerSlots packs the three valid, owned entry IDs in order.
        int16_t form = -1;
        uint32_t entry_addr = 0;
        uint32_t packed = 0;
        for (uint32_t i = 0; i < 3; ++i) {
            const auto candidate = static_cast<int16_t>(dw3_read16(ctx, stats + 0x48 + i * 2));
            if (candidate < 4) continue;
            uint32_t owned = 0;
            for (uint32_t j = 0; j < 44; ++j) {
                const uint32_t entry = stats + 0x50 + j * 20;
                if (dw3_read16(ctx, entry) == static_cast<uint16_t>(candidate)) { owned = entry; break; }
            }
            if (owned && packed++ == slot) { form = candidate; entry_addr = owned; break; }
        }
        const uint32_t used_addr = a.battleRewardId + 7 + index * 4 + slot;
        const uint8_t used = dw3_read8(ctx, used_addr);
        const uint32_t count = dw3_read32(ctx, report + 112);
        // All owned, equipped forms qualify, regardless of their ON status.
        const bool eligible = shared_form_eligible(alive, form);
        const uint32_t before = entry_addr ? dw3_read32(ctx, entry_addr + 4) : 0;
        const uint8_t level_before = entry_addr ? dw3_read8(ctx, entry_addr + 2) : 0;
        dw3_write8(ctx, used_addr, eligible ? 1 : 0);
        dw3_write32(ctx, report + 112, 1);
        original();
        dw3_write8(ctx, used_addr, used);
        dw3_write32(ctx, report + 112, count);
        if (eligible && entry_addr) {
            std::fprintf(stderr, "Form XP: partner=%u slot=%u id=%d exp=%u->%u level=%u->%u\n",
                index, slot, form, before, dw3_read32(ctx, entry_addr + 4),
                static_cast<unsigned>(level_before), static_cast<unsigned>(dw3_read8(ctx, entry_addr + 2)));
        }
    }

    // The battle's attack task runs once per frame; in the frame that applies a hit it subtracts the damage from the
    // target's HP and, at zero or below, starts the defeat. God mode keeps the target's HP out of that arithmetic's
    // reach: a party member is lifted far above any damage for the duration of the call and put back afterwards, and
    // an enemy is lowered to 1 HP so that any hit that lands defeats it (a miss leaves it at the HP it had).
    static void attack_task(RecompContext* ctx) {
        GameplayHooks& self = *instance;
        const auto original = [&] { self.machine_.lookup_original(game_addresses().attackTask)(ctx); };
        if (!self.controller_.active().gameplay.god_mode) return original();
        const uint32_t task = ctx->r[4];
        const uint32_t target_side = dw3_read8(ctx, task + kAttackerSide) == kPartySide ? kEnemySide : kPartySide;
        const uint32_t record = game_addresses().records + kSideStride * target_side + kRecordSize * dw3_read32(ctx, game_addresses().active + 4 * target_side);
        const uint16_t before = dw3_read16(ctx, record + kHp);
        if (before == 0 || before > 0x3FFF) return original();
        dw3_write16(ctx, record + kHp, target_side == kPartySide ? before + kLift : 1);
        original();
        const uint16_t after = dw3_read16(ctx, record + kHp);
        const bool defeated = target_side == kEnemySide && static_cast<int16_t>(after) <= 0;
        if (!defeated) dw3_write16(ctx, record + kHp, before);
    }
    static void finalise_share(RecompContext* ctx) {
        GameplayHooks& self = *instance;
        const uint32_t row = ctx->r[4];
        const bool scalable = !ctx->resume && row >= 0x80000000u && row < 0x801FF000u &&
                              dw3_read32(ctx, game_addresses().gameMode) == kResultsMode &&
                              dw3_read32(ctx, game_addresses().finaliseShareSignatureAt) == game_addresses().finaliseShareSignature &&
                              dw3_read32(ctx, row + kShareFinalised) == 0;
        if (scalable && self.xp_report_active_ && self.xp_eligibility_valid_) {
            // STFGTREP's row initializer reads this same encounter reward table.
            // All existing rows finalize before being granted; never create new partners.
            const auto id = static_cast<int16_t>(dw3_read16(ctx, game_addresses().battleRewardId));
            const uint32_t party_index = dw3_read32(ctx, row + 92);
            // Both regional getPartyMember/getPartnerStats routines resolve this
            // same table and 988-byte stride. PartnerStats.stats[STAT_HP] is +0x20.
            const uint32_t member = party_index < 3 ? dw3_read32(ctx, game_addresses().partyMemberIds + party_index * 4) : 0xFFFFFFFFu;
            const bool alive = living_member(ctx, party_index);
            if (member < 8 && !alive) {
                dw3_write32(ctx, row + kShare, 0);
            } else if (id >= 0 && static_cast<uint32_t>(id) < kBattleRewardCount && alive) {
                const uint32_t reward = dw3_read32(ctx, game_addresses().battleRewardTable + 12u * static_cast<uint32_t>(id) + 4);
                dw3_write32(ctx, row + kShare, shared_experience(dw3_read32(ctx, row + kShare), reward, true));
            }
        }
        self.machine_.lookup_original(game_addresses().finaliseShare)(ctx);
        if (!scalable) return;
        const uint32_t share = scaled_experience(dw3_read32(ctx, row + kShare), xp_multiplier(self.controller_.active().gameplay.xp_multiplier));
        dw3_write32(ctx, row + kShare, share);
        ctx->r[2] = share;
    }
    // Scale the form award AFTER retail getDigimonExp clamps it to 10/50.
    // Retail addDigimonExp handles all crossed levels and skill progression.
    static void add_digimon_exp(RecompContext* ctx) {
        auto& self = *instance;
        const auto& a = game_addresses();
        if (!ctx->resume && dw3_read32(ctx, a.gameMode) == kResultsMode &&
            dw3_read32(ctx, a.finaliseShareSignatureAt) == a.finaliseShareSignature &&
            ctx->r[6] > 0 && ctx->r[6] <= 50) {
            ctx->r[6] = scaled_experience(ctx->r[6], xp_multiplier(self.controller_.active().gameplay.xp_multiplier));
        }
        self.machine_.lookup_original(a.addDigimonExp)(ctx);
    }
    static void text_window_tick(RecompContext* ctx) {
        GameplayHooks& self = *instance;
        const auto& settings = self.controller_.active().gameplay;
        const auto& a = game_addresses();
        const auto mode = dw3_read32(ctx, a.gameMode);
        const bool battle = mode == kBattleMode;
        const uint32_t window = ctx->r[4];
        const bool quick_partner = window == self.quick_window_ && self.quick_row_ && self.quick_owner_ &&
            dw3_read32(ctx, self.quick_owner_ + 44) == window &&
            ((dw3_read32(ctx, self.quick_row_ + 16) == 25 && dw3_read32(ctx, self.quick_row_ + 20) == 0) ||
             (dw3_read32(ctx, self.quick_row_ + 16) == 45 && dw3_read32(ctx, self.quick_row_ + 20) == 3));
        const bool quick_award = window == self.quick_report_window_ && self.quick_report_ && self.quick_report_owner_ &&
            dw3_read32(ctx, self.quick_report_owner_ + 8) == window &&
            dw3_read32(ctx, self.quick_report_ + 12) == 1 &&
            dw3_read32(ctx, self.quick_report_ + 16) == 8;
        const bool quick = !ctx->resume && settings.quick_battle_results && mode == kResultsMode && (quick_partner || quick_award);
        auto original = [&] { self.machine_.lookup_original(a.textWindowTick)(ctx); };
        if (quick && dw3_read32(ctx, window + kWindowState) == 2 && dw3_read32(ctx, window + 16) == 1) {
            // MAIN consumes the newly pressed mask in this exact wait branch.
            const uint32_t shift = dw3_read8(ctx, a.pad + 0xA4 + kConfirm);
            if (shift < 16) {
                const uint16_t mask = static_cast<uint16_t>(1u << shift);
                const uint32_t pressed = a.pad + 0x48;
                const uint16_t before = dw3_read16(ctx, pressed);
                if (before & mask) return original();
                dw3_write16(ctx, pressed, before | mask);
                original();
                dw3_write16(ctx, pressed, dw3_read16(ctx, pressed) & ~mask);
                if (dw3_read32(ctx, window + kWindowState) != 2)
                    std::fprintf(stderr, "Quick Results: level notice confirmed\n");
                return;
            }
        }
        const TextSpeed speed = quick ? TextSpeed::Instant : text_speed(battle && settings.battle_text_speed != 0 ? settings.battle_text_speed : settings.text_speed);
        const bool typing = dw3_read32(ctx, window + kWindowState) == kWindowPrinting && dw3_read8(ctx, window + kWindowTypewriter) != 0 &&
                            static_cast<int16_t>(dw3_read16(ctx, window + kWindowDelay)) > 0 && dw3_read8(ctx, window + kWindowBoxFull) == 0;
        if (speed != TextSpeed::Normal && typing) {
            const uint32_t sp = ctx->r[29], ra = ctx->r[31];
            const uint16_t shown = dw3_read16(ctx, window + kWindowPrinted);
            dw3_call(ctx, game_addresses().measureBox);
            const uint16_t page_end = dw3_read16(ctx, window + kWindowPrinted);
            ctx->r[4] = window;
            ctx->r[29] = sp;
            ctx->r[31] = ra;
            dw3_write16(ctx, window + kWindowPrinted, static_cast<uint16_t>(text_position_before_tick(speed, shown, page_end)));
            // The window counts a character when the timer passes the delay; leave it just short for instant (its box is
            // already printed) and make it pass for fast.
            dw3_write16(ctx, window + kWindowTimer, speed == TextSpeed::Fast ? dw3_read16(ctx, window + kWindowDelay) : 0);
        }
        original();
    }
    static void encounter_tick(RecompContext* ctx) {
        GameplayHooks& self = *instance;
        const int mode = self.controller_.active().gameplay.encounters;
        auto original = [&] { self.machine_.lookup_original(game_addresses().encounterTick)(ctx); };
        if (mode == kOff) return;
        if (mode == kHalf && (self.machine_.video().frame_count() & 1)) return;
        const uint32_t sp = ctx->r[29], ra = ctx->r[31];
        original();
        if (mode == kDouble && game_addresses().battlePending && dw3_read32(ctx, game_addresses().battlePending) == 0) {
            ctx->r[29] = sp;
            ctx->r[31] = ra;
            original();
        }
    }
};

GameplayHooks::GameplayHooks(dw3::Machine& machine, SettingsController& controller)
    : machine_(machine), controller_(controller) {
    GameplayHook::instance = this;
    machine_.override_function(game_addresses().encounterTick, &GameplayHook::encounter_tick);
    machine_.override_function(game_addresses().attackTask, &GameplayHook::attack_task);
    machine_.override_function(game_addresses().finaliseShare, &GameplayHook::finalise_share);
    machine_.override_function(game_addresses().addDigimonExp, &GameplayHook::add_digimon_exp);
    machine_.override_function(game_addresses().reportPartnerTick, &GameplayHook::report_partner_tick);
    machine_.override_function(game_addresses().reportTick, &GameplayHook::report_tick);
    machine_.override_function(game_addresses().battleFinishTick, &GameplayHook::battle_finish_tick);
    machine_.override_function(game_addresses().textWindowTick, &GameplayHook::text_window_tick);
    if (&game_addresses() == &kEuropeAddresses) machine_.override_function(0x800986C0, &GameplayHook::map_tick);
}

GameplayHooks::~GameplayHooks() {
    machine_.override_function(game_addresses().encounterTick, nullptr);
    machine_.override_function(game_addresses().attackTask, nullptr);
    machine_.override_function(game_addresses().finaliseShare, nullptr);
    machine_.override_function(game_addresses().addDigimonExp, nullptr);
    machine_.override_function(game_addresses().reportPartnerTick, nullptr);
    machine_.override_function(game_addresses().reportTick, nullptr);
    machine_.override_function(game_addresses().battleFinishTick, nullptr);
    machine_.override_function(game_addresses().textWindowTick, nullptr);
    if (&game_addresses() == &kEuropeAddresses) machine_.override_function(0x800986C0, nullptr);
    GameplayHook::instance = nullptr;
}

}  // namespace dw3app::ingame
