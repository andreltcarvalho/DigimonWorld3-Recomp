#include <gtest/gtest.h>
#include "travel_routes.h"
#include "travel_disc.h"
#include <cstdlib>
#include <set>

TEST(TravelRoute, RequiresVisitedReachableDestinationAndRealDoor) {
    using namespace dw3app::ingame;
    const uint16_t visited[] = {1, 2, 3};
    const TravelExit exits[] = {{1, 2, 10, 20, 3, true, true}, {2, 3, 30, 40, 1, true, true},
                               {3, 1, 0, 0, 0, true, true}, {3, 4, 10, 10, 0, true, true}};
    auto route = travel_route(1, 3, visited, exits);
    ASSERT_TRUE(route);
    EXPECT_EQ(route->x, 30);
    EXPECT_FALSE(travel_route(1, 4, visited, exits));
    EXPECT_FALSE(travel_route(1, 1, visited, exits));
    const TravelExit blocked[] = {{1, 2, 10, 20, 3, false, true}, {2, 3, 30, 40, 1, true, true}};
    EXPECT_FALSE(travel_route(1, 3, visited, blocked));
    const TravelExit no_door[] = {{1, 3, 0, 0, 0, true, false}};
    EXPECT_FALSE(travel_route(1, 3, visited, no_door));
    const uint16_t partial[] = {1,3};
    EXPECT_FALSE(travel_route(1, 3, partial, exits)); // never skip unexplored intermediate maps
}

TEST(TravelRoute, OriginalDoorRecordParsing) {
    using namespace dw3app::ingame;
    std::vector<uint8_t> b(128);
    auto write = [&](size_t offset, uint32_t value, size_t size) {
        for (size_t i=0;i<size;++i) b[offset+i]=static_cast<uint8_t>(value >> (i*8));
    };
    // LUI v0,0x800a; addiu s1,v0,-25216; LUI v0,0x800a;
    // addiu v0,v0,0x5e20; sw v0,20(s1). The slot table starts at +64.
    write(0,0x3c02800a,4); write(4,0x24519d80,4);
    write(8,0x3c02800a,4); write(12,0x24425e20,4); write(16,0xae220014,4);
    const uint16_t row[] = {0x7001,1,0xffff,0,1,0x201,300,400,5,0,7,8};
    for (size_t i=0;i<12;++i) write(64+i*2,row[i],2);
    auto doors = parse_pal_doors(0x200,b);
    ASSERT_EQ(doors.size(),1u);
    EXPECT_EQ(doors[0].exit.to,0x201);
    EXPECT_EQ(doors[0].exit.x,300);
    EXPECT_EQ(doors[0].exit.place,7);
    EXPECT_EQ(doors[0].exit.place_arg,8);
    EXPECT_EQ(doors[0].first.code,0x7001);
    b.resize(88); // no terminator
    EXPECT_TRUE(parse_pal_doors(0x200,b).empty());
}

TEST(TravelRoute, GlobalStoryProgressGateIsSupported) {
    using namespace dw3app::ingame;
    EXPECT_TRUE(travel_condition_supported(0x7007));
    EXPECT_TRUE(travel_condition_supported(0x200a));
    EXPECT_TRUE(travel_condition_supported(0xffff));
    EXPECT_FALSE(travel_condition_supported(0x7e01)); // map-local predicate
    const uint16_t visited[] = {0x20a,0x200,0x202};
    TravelExit exits[] = {{0x20a,0x200,10,20,3,true,true},
                         {0x200,0x202,30,40,1,false,true}};
    EXPECT_FALSE(travel_route(0x20a,0x202,visited,exits));
    // The guest's story predicate returns true only after the original gate opens.
    exits[1].open = true;
    EXPECT_TRUE(travel_route(0x20a,0x202,visited,exits));
}

TEST(TravelRoute, DisconnectedContinentsAndOneWayRoutesAreRejected) {
    using namespace dw3app::ingame;
    const uint16_t visited[] = {1,2,3,4,5};
    auto area = [](uint16_t m) -> uint8_t { return m < 3 ? m : m == 3 || m == 5 ? 3 : 4; };
    TravelExit exits[] = {{1,2,10,20,3,true,true}, {4,3,30,40,1,true,true},
                          {3,5,10,20,3,true,true}, {5,4,10,20,3,true,true}};
    EXPECT_FALSE(travel_area_route(1,3,visited,exits,area));
    exits[0].open = false;
    EXPECT_FALSE(travel_area_route(1,3,visited,exits,area));
    exits[0].open = true;
    exits[1].open = false;
    EXPECT_FALSE(travel_area_route(1,3,visited,exits,area));
    exits[1].open = true;
    exits[3].open = false;
    EXPECT_FALSE(travel_area_route(1,3,visited,exits,area));
    exits[3].open = true;
    const uint16_t partial[] = {1,2,3,5};
    EXPECT_FALSE(travel_area_route(1,3,partial,exits,area));
    const TravelExit one_way[] = {{1,2,10,20,3,true,true},{2,3,30,40,1,true,true}};
    EXPECT_FALSE(travel_area_route(1,3,visited,one_way,area));
    TravelExit round_trip[] = {{1,2,10,20,3,true,true},{2,3,30,40,1,true,true},
                              {3,2,10,20,3,true,true},{2,1,10,20,3,true,true}};
    auto route = travel_area_route(1,3,visited,round_trip,area);
    ASSERT_TRUE(route);
    EXPECT_EQ(route->to,3);
    round_trip[2].open = false;
    EXPECT_FALSE(travel_area_route(1,3,visited,round_trip,area));
    round_trip[2].open = true;
    round_trip[1].door = false;
    EXPECT_FALSE(travel_area_route(1,3,visited,round_trip,area));
}

TEST(TravelRoute, RetailPalDiscDoors) {
    const char* disc = std::getenv("DW3_TEST_PAL_DISC");
    if (!disc) GTEST_SKIP() << "Optional local PAL disc";
    const auto doors = dw3app::ingame::read_pal_doors(disc);
    EXPECT_GT(doors.size(),100u);
    std::set<uint16_t> maps;
    for (const auto& door : doors) maps.insert(door.exit.from);
    EXPECT_GT(maps.size(),50u);
}

#include <algorithm>
#include <set>
#include <string>

#include "game_text.h"
#include "settings_list.h"
#include "settings_screen.h"
#include "gameplay.h"
#include "game_addresses.h"
#include <array>

using namespace dw3app;
using namespace dw3app::ingame;

namespace {
constexpr uint32_t kTestReport = 0x80110000, kTestRow = 0x80111000;
// Model the original guest's control flow: only fought rows invoke boostExp;
// the resulting value is stored in the report and later granted.
void xp_fixture_finalise(RecompContext* c) {
    const auto row = c->r[4];
    dw3_write32(c, row + 100, 1);
    c->r[2] = dw3_read32(c, row + 96);
}
void xp_fixture_report(RecompContext* c) {
    const auto& a = game_addresses();
    auto& m = *static_cast<dw3::Machine*>(c->machine);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t row = kTestRow + i * 512;
        dw3_write32(c, row + 92, i);
        if (!dw3_read8(c, a.battleRewardId + 6 + i * 4)) continue;
        dw3_write32(c, row + 96, 60);
        c->r[4] = row;
        m.lookup(a.finaliseShare)(c);
        dw3_write32(c, kTestReport + 100 + i * 4, c->r[2]);
    }
}
void xp_fixture_form(RecompContext* c) {
    const auto& a = game_addresses();
    const auto row = c->r[4];
    const auto i = dw3_read32(c, row + 92), slot = dw3_read32(c, row + 232);
    const auto report = dw3_read32(c, row + 80);
    const uint32_t award = dw3_read8(c, a.battleRewardId + 7 + i * 4 + slot) ? 90 / dw3_read32(c, report + 112) : 0;
    dw3_write32(c, row + 300, award);
    const uint32_t member = dw3_read32(c, a.partyMemberIds + i * 4);
    const uint32_t stats = a.partnerStats + member * 988;
    const uint16_t id = dw3_read16(c, stats + 0x48 + slot * 2);
    for (uint32_t j = 0; id >= 4 && j < 44; ++j) {
        const uint32_t entry = stats + 0x50 + j * 20;
        if (dw3_read16(c, entry) != id) continue;
        dw3_write32(c, entry + 4, dw3_read32(c, entry + 4) + award);
        break;
    }
    dw3_write32(c, row + 16, 21);
}
void xp_fixture_finish(RecompContext* c) {
    const auto& a = game_addresses();
    // Original game revives KO partners to 1 HP before reporting rewards.
    for (uint32_t i = 0; i < 3; ++i) {
        const auto hp = dw3_read16(c, a.records + i * 32 + 8);
        dw3_write16(c, a.partnerStats + i * 988 + 0x20, hp == 0 ? 1 : hp);
    }
    dw3_write32(c, c->r[4] + 20, 1);
}
void quick_results_fixture(RecompContext* c) {
    const auto row = c->r[4];
    const auto owner = c->r[5];
    const auto window = dw3_read32(c, owner + 44);
    if (dw3_read8(c, window + 195))
        dw3_write32(c, row + 16, 22); // model original completion
    dw3_write32(c, row + 304, dw3_read32(c, row + 304) + 1);
}
void quick_measure_fixture(RecompContext* c) {
    dw3_write8(c, c->r[4] + 195, 1);
    c->r[5] = 0; // exercise preservation of guest arguments
}
void quick_window_fixture(RecompContext* c) {
    const auto& a = game_addresses();
    if (dw3_read16(c, a.pad + 0x48) & (1u << dw3_read8(c, a.pad + 0xA4 + kConfirm)))
        dw3_write8(c, c->r[4] + 195, 1);
}
void quick_award_fixture(RecompContext* c) {
    const auto report = c->r[4];
    const auto window = dw3_read32(c, c->r[5] + 8);
    if (dw3_read32(c, report + 16) == 8 && dw3_read8(c, window + 195))
        dw3_write32(c, report + 16, 10);
}
}

TEST(QuickResults, AutoConfirmsPartnerAwardButNotFinalRewards) {
    for (bool europe : {false, true}) {
        select_game_addresses(europe);
        const auto& a = game_addresses();
        const RecompFuncEntry funcs[] = {{a.textWindowTick, quick_window_fixture}, {a.reportTick, quick_award_fixture}};
        const RecompSegment segs[] = {{"MAIN", 0x80010000, 0x100000, 0, funcs, 2, nullptr, 0, nullptr, 0, 0, nullptr, 0, nullptr}};
        dw3::Machine m(segs);
        auto* c = &m.ctx();
        Settings s; s.gameplay.quick_battle_results = true;
        SettingsController controller(s, s, nullptr, {});
        GameplayHooks hooks(m, controller);
        constexpr uint32_t owner = 0x80113000, window = 0x80114000;
        dw3_write32(c, a.gameMode, 0x14);
        dw3_write32(c, a.reportTick, 0x27BDFFD0u);
        dw3_write32(c, a.finaliseShareSignatureAt, a.finaliseShareSignature);
        dw3_write8(c, a.pad + 0xA4 + kConfirm, 14);
        dw3_write32(c, owner + 8, window);
        dw3_write32(c, window + 296, a.measureBox);
        dw3_write32(c, window + 360, a.measureBox + 0x4b0);
        dw3_write32(c, window + 368, a.measureBox + 0x4c8);
        dw3_write32(c, window + 12, 2);
        dw3_write32(c, window + 16, 1);
        dw3_write32(c, kTestReport + 12, 1);
        for (uint32_t state : {8u,8u,8u,21u,25u,50u,51u,52u}) {
            dw3_write32(c, kTestReport + 16, state);
            dw3_write8(c, window + 195, 0);
            dw3_write16(c, a.pad + 0x48, 0x10);
            c->r[4] = kTestReport; c->r[5] = owner;
            m.lookup(a.reportTick)(c);
            c->r[4] = window;
            m.lookup(a.textWindowTick)(c);
            c->r[4] = kTestReport; c->r[5] = owner;
            m.lookup(a.reportTick)(c);
            EXPECT_EQ(dw3_read32(c, kTestReport + 16), state == 8 ? 10u : state);
            EXPECT_EQ(dw3_read16(c, a.pad + 0x48), 0x10u);
        }
    }
    select_game_addresses(false);
}

TEST(QuickResults, AutoConfirmsOnlyLevelNoticesAndRestoresInput) {
    for (bool europe : {false, true}) {
        select_game_addresses(europe);
        const auto& a = game_addresses();
        const RecompFuncEntry funcs[] = {{a.measureBox, quick_measure_fixture}, {a.textWindowTick, quick_window_fixture}, {a.reportPartnerTick, quick_results_fixture}};
        const RecompSegment segs[] = {{"MAIN", 0x80010000, 0x100000, 0, funcs, 3, nullptr, 0, nullptr, 0, 0, nullptr, 0, nullptr}};
        dw3::Machine m(segs);
        auto* c = &m.ctx();
        Settings s; s.gameplay.quick_battle_results = true;
        SettingsController controller(s, s, nullptr, {});
        GameplayHooks hooks(m, controller);
        dw3_write32(c, a.gameMode, 0x14);
        dw3_write32(c, a.reportPartnerTick, 0x27BDFFD8u);
        dw3_write32(c, a.finaliseShareSignatureAt, a.finaliseShareSignature);
        dw3_write8(c, a.pad + 0xA4 + kConfirm, 14);
        const uint32_t pad = a.pad + 0x48;
        constexpr uint32_t owner = 0x80113000, window = 0x80114000;
        dw3_write32(c, kTestRow + 80, kTestReport);
        dw3_write32(c, owner + 44, window);
        dw3_write32(c, window + 296, a.measureBox);
        dw3_write32(c, window + 360, a.measureBox + 0x4b0);
        dw3_write32(c, window + 368, a.measureBox + 0x4c8);
        dw3_write32(c, window + 12, 2);
        dw3_write32(c, window + 16, 1);
        for (uint32_t state : {20u,25u,45u,50u}) {
            for (uint32_t notice = 0; notice < 6; ++notice) {
                dw3_write32(c, kTestRow + 16, state);
                dw3_write32(c, kTestRow + 20, notice);
                dw3_write16(c, pad, 0x10);
                dw3_write32(c, kTestRow + 304, 0);
                dw3_write8(c, window + 195, 0);
                dw3_write32(c, kTestReport + 116, 0);
                c->r[4] = kTestRow;
                c->r[5] = owner;
                m.lookup(a.reportPartnerTick)(c);
                const bool skip = (state == 25 && notice == 0) || (state == 45 && notice == 3);
                EXPECT_EQ(dw3_read32(c, kTestRow + 16), state);
                c->r[4] = window;
                m.lookup(a.textWindowTick)(c);
                c->r[4] = kTestRow;
                c->r[5] = owner;
                m.lookup(a.reportPartnerTick)(c);
                EXPECT_EQ(dw3_read32(c, kTestRow + 16), skip ? 22u : state);
                EXPECT_EQ(dw3_read16(c, pad), 0x10u);
                EXPECT_EQ(dw3_read32(c, kTestRow + 304), 2u);
            }
        }
        dw3_write32(c, kTestRow + 16, 25);
        dw3_write32(c, kTestRow + 20, 0);
        dw3_write8(c, window + 195, 0);
        dw3_write32(c, window + 16, 1);
        dw3_write16(c, pad, 0x4000);
        c->r[4] = kTestRow;
        c->r[5] = owner;
        m.lookup(a.reportPartnerTick)(c);
        c->r[4] = window;
        m.lookup(a.textWindowTick)(c);
        c->r[4] = kTestRow;
        c->r[5] = owner;
        m.lookup(a.reportPartnerTick)(c);
        EXPECT_EQ(dw3_read16(c, pad), 0x4000u); // real confirm preserved
        EXPECT_EQ(dw3_read32(c, kTestRow + 16), 22u);
        controller.set("gameplay.quick_battle_results", "false");
        dw3_write32(c, kTestRow + 16, 25);
        dw3_write32(c, kTestReport + 116, 0);
        dw3_write8(c, window + 195, 0);
        dw3_write16(c, pad, 0);
        c->r[4] = kTestRow;
        c->r[5] = owner;
        m.lookup(a.reportPartnerTick)(c);
        EXPECT_EQ(dw3_read32(c, kTestRow + 16), 25u);
    }
    select_game_addresses(false);
}

TEST(XpMultiplierHooks, ScalesFormAwardAfterRetailCapInBothRegions) {
    for (bool europe : {false, true}) {
        select_game_addresses(europe);
        const auto& a = game_addresses();
        const RecompFuncEntry funcs[] = {{a.addDigimonExp, +[](RecompContext* c) { c->r[2] = c->r[6]; }}};
        const RecompSegment segs[] = {{"MAIN", 0x80010000, 0x100000, 0, funcs, 1, nullptr, 0, nullptr, 0, 0, nullptr, 0, nullptr}};
        dw3::Machine m(segs);
        auto* c = &m.ctx();
        Settings s;
        SettingsController controller(s, s, nullptr, {});
        controller.set("gameplay.xp_multiplier", "200x");
        GameplayHooks hooks(m, controller);
        dw3_write32(c, a.gameMode, 0x14);
        dw3_write32(c, a.finaliseShareSignatureAt, a.finaliseShareSignature);
        for (uint32_t award : {1u, 10u, 50u}) {
            c->r[6] = award;
            m.lookup(a.addDigimonExp)(c);
            EXPECT_EQ(c->r[2], award * 200);
        }
        dw3_write32(c, a.gameMode, 6);
        c->r[6] = 50;
        m.lookup(a.addDigimonExp)(c);
        EXPECT_EQ(c->r[2], 50u);
        dw3_write32(c, a.gameMode, 0x14);
        controller.set("gameplay.xp_multiplier", "1x");
        c->r[6] = 50;
        m.lookup(a.addDigimonExp)(c);
        EXPECT_EQ(c->r[2], 50u);
    }
    select_game_addresses(false);
}

TEST(XpShareHooks, IncludesBenchAndAllEquippedFormsButExcludesKoInBothRegions) {
    for (bool europe : {false, true}) {
        select_game_addresses(europe);
        const auto& a = game_addresses();
        const RecompFuncEntry funcs[] = {{a.reportPartnerTick, xp_fixture_form}, {a.finaliseShare, xp_fixture_finalise}, {a.reportTick, xp_fixture_report}, {a.battleFinishTick, xp_fixture_finish}};
        const RecompSegment segs[] = {{"MAIN", 0x80010000, 0x100000, 0, funcs, 4, nullptr, 0, nullptr, 0, 0, nullptr, 0, nullptr}};
        dw3::Machine m(segs);
        auto* c = &m.ctx();
        Settings s; s.gameplay.xp_share = true;
        SettingsController controller(s, s, nullptr, {});
        GameplayHooks hooks(m, controller);
        EXPECT_TRUE(hooks.xp_checkpoint_blocked(6));
        EXPECT_TRUE(hooks.xp_checkpoint_blocked(0x14));
        EXPECT_FALSE(hooks.xp_checkpoint_blocked(0x200));
        dw3_write32(c, a.gameMode, 6);
        dw3_write32(c, a.battleFinishTick, 0x27BDFFD0);
        dw3_write32(c, a.battleFinishTick + 4, 0xAFB40020);
        dw3_write32(c, a.reportTick, 0x27BDFFD0);
        dw3_write32(c, a.reportPartnerTick, 0x27BDFFD8);
        dw3_write32(c, a.finaliseShareSignatureAt, a.finaliseShareSignature);
        dw3_write16(c, a.battleRewardId, 1);
        dw3_write32(c, a.battleRewardTable + 16, 100);
        for (uint32_t i = 0; i < 3; ++i) {
            dw3_write32(c, a.partyMemberIds + i * 4, i);
            dw3_write16(c, a.partnerStats + i * 988 + 0x20, i == 2 ? 0 : 40);
            dw3_write16(c, a.records + i * 32 + 8, i == 2 ? 0 : 40);
            dw3_write8(c, a.battleRewardId + 6 + i * 4, i == 1 ? 0 : 1);
        }
        c->r[4] = kTestReport;
        m.lookup(a.battleFinishTick)(c);
        EXPECT_EQ(dw3_read16(c, a.partnerStats + 2 * 988 + 0x20), 1u);
        dw3_write32(c, a.gameMode, 0x14);
        dw3_write32(c, kTestReport + 16, 1);
        c->r[4] = kTestReport;
        m.lookup(a.reportTick)(c);
        EXPECT_EQ(dw3_read32(c, kTestReport + 100), 100u);
        EXPECT_EQ(dw3_read32(c, kTestReport + 104), 100u);
        EXPECT_EQ(dw3_read32(c, kTestReport + 108), 0u);
        EXPECT_EQ(dw3_read8(c, a.battleRewardId + 10), 0u);
        EXPECT_EQ(dw3_read8(c, a.battleRewardId + 14), 1u);
        const auto row = kTestRow + 512;
        const auto stats = a.partnerStats + 988;
        dw3_write16(c, stats + 0x48, 9);
        dw3_write16(c, stats + 0x50, 9);
        dw3_write16(c, stats + 0x4A, 10);
        dw3_write16(c, stats + 0x50 + 20, 10);
        dw3_write16(c, stats + 0x4C, 11);
        dw3_write16(c, stats + 0x50 + 40, 11);
        dw3_write16(c, stats + 0x50 + 60, 12); // owned but not equipped
        dw3_write32(c, stats - 4, 10); // second equipped form is ON
        dw3_write8(c, a.battleRewardId + 11, 1); // inactive form was used
        dw3_write32(c, row + 80, kTestReport);
        dw3_write32(c, row + 92, 1);
        dw3_write32(c, row + 232, 0);
        dw3_write32(c, row + 16, 20);
        dw3_write32(c, kTestReport + 112, 3);
        c->r[4] = row;
        m.lookup(a.reportPartnerTick)(c);
        EXPECT_EQ(dw3_read32(c, row + 300), 90u);
        EXPECT_EQ(dw3_read32(c, stats + 0x54), 90u);
        dw3_write32(c, row + 232, 1);
        dw3_write32(c, row + 16, 20);
        c->r[4] = row;
        m.lookup(a.reportPartnerTick)(c);
        EXPECT_EQ(dw3_read32(c, stats + 0x54 + 20), 90u);
        dw3_write32(c, stats - 4, 0); // no form ON
        dw3_write32(c, row + 232, 2);
        dw3_write32(c, row + 16, 20);
        c->r[4] = row;
        m.lookup(a.reportPartnerTick)(c);
        EXPECT_EQ(dw3_read32(c, row + 300), 90u);
        EXPECT_EQ(dw3_read32(c, stats + 0x54 + 20), 90u);
        EXPECT_EQ(dw3_read32(c, stats + 0x54 + 40), 90u);
        EXPECT_EQ(dw3_read32(c, stats + 0x54 + 60), 0u);
        dw3_write32(c, row + 232, 0);
        EXPECT_EQ(dw3_read32(c, kTestReport + 112), 3u);
        EXPECT_EQ(dw3_read8(c, a.battleRewardId + 11), 1u);
        // A KO row must not get form XP even though its persisted HP is now 1.
        dw3_write32(c, row + 92, 2);
        dw3_write32(c, row + 16, 20);
        dw3_write8(c, a.battleRewardId + 15, 1);
        c->r[4] = row;
        m.lookup(a.reportPartnerTick)(c);
        EXPECT_EQ(dw3_read32(c, row + 300), 0u);
        EXPECT_EQ(dw3_read8(c, a.battleRewardId + 15), 1u);
        // Loading a state or entering a new battle discards the host snapshot.
        hooks.reset_xp_report();
        dw3_write32(c, kTestReport + 104, 0);
        dw3_write32(c, kTestReport + 108, 0);
        dw3_write32(c, kTestRow + 100, 0);
        dw3_write32(c, kTestRow + 1024 + 100, 0);
        dw3_write8(c, a.battleRewardId + 14, 0);
        c->r[4] = kTestReport;
        m.lookup(a.reportTick)(c);
        EXPECT_EQ(dw3_read32(c, kTestReport + 100), 60u);
        EXPECT_EQ(dw3_read32(c, kTestReport + 104), 0u);
    }
    select_game_addresses(false);
}

namespace {

Settings defaults() {
    LoadReport report;
    return settings_from_toml("", report);
}

const Entry& entry(std::string_view id) {
    for (const Entry& e : entries())
        if (e.kind == Kind::Setting && e.info->id == id) return e;
    ADD_FAILURE() << "no entry " << id;
    return entries().front();
}

void apply(Settings& s, const Entry& e, std::string_view value) {
    std::string error;
    ASSERT_TRUE(set_text(s, *e.info, value, error)) << error;
}

}  // namespace

TEST(IngameList, ListsExactlyTheLiveVisibleNonTextSettings) {
    std::set<std::string_view> expected;
    for (const SettingInfo& info : all_settings())
        if (!info.hidden && info.apply == Apply::Live && info.type != Type::String) expected.insert(info.id);
    std::set<std::string_view> listed;
    for (const Entry& e : entries())
        if (e.kind == Kind::Setting) listed.insert(e.info->id);
    EXPECT_EQ(listed, expected);
}

TEST(IngameList, PresetComesFirstAndNothingNeedsARestart) {
    ASSERT_FALSE(entries().empty());
    EXPECT_EQ(entries().front().info->id, "graphics.preset");
    for (const Entry& e : entries()) {
        if (e.kind != Kind::Setting) continue;
        EXPECT_FALSE(e.info->is_restart()) << e.info->id;
        EXPECT_FALSE(e.info->hidden) << e.info->id;
    }
}

TEST(IngameList, EveryRowFitsTheMenuWindow) {
    // The window holds about 20 characters of the game's proportional font.
    Settings s = defaults();
    for (const Entry& e : entries()) {
        EXPECT_LE(row_text(s, e).size(), 20u) << e.label;
        EXPECT_LE(e.label.size(), 14u) << e.label;
        if (e.kind == Kind::Setting && e.info->type == Type::Choice) {
            for (const std::string_view name : e.info->choices) {
                apply(s, e, name);
                EXPECT_LE(row_text(s, e).size(), 20u) << e.info->id << " " << name;
            }
        }
    }
}

TEST(IngameList, RowsReadLabelAndValue) {
    Settings s = defaults();
    EXPECT_EQ(row_text(s, entry("graphics.preset")), "Preset: Original");
    EXPECT_EQ(row_text(s, entry("graphics.true_color")), "True Color: Off");
    EXPECT_EQ(row_text(s, entry("graphics.internal_res")), "3D Scale: 1X");
    EXPECT_EQ(row_text(s, entry("graphics.texture_filter")), "Texture: Nearest");
    apply(s, entry("graphics.texture_filter"), "xbr");
    EXPECT_EQ(value_label(s, entry("graphics.texture_filter")), "xBR");
    EXPECT_EQ(value_label(s, entry("audio.volume")), "100");
    apply(s, entry("system.fast_forward_speed"), "unlimited");
    EXPECT_EQ(value_label(s, entry("system.fast_forward_speed")), "Max");
    apply(s, entry("system.fast_forward_speed"), "4x");
    EXPECT_EQ(value_label(s, entry("system.fast_forward_speed")), "4X");
}

TEST(IngameList, SwitchesFlipEitherWay) {
    Settings s = defaults();
    const Entry& e = entry("graphics.true_color");
    EXPECT_EQ(stepped_value(s, e, 1), "true");
    EXPECT_EQ(stepped_value(s, e, -1), "true");
    apply(s, e, "true");
    EXPECT_EQ(stepped_value(s, e, 1), "false");
}

TEST(IngameList, NumbersStopAtTheirLimits) {
    Settings s = defaults();
    const Entry& scale = entry("graphics.internal_res");
    EXPECT_EQ(stepped_value(s, scale, -1), "");  // already 1
    EXPECT_EQ(stepped_value(s, scale, 1), "2");
    apply(s, scale, "8");
    EXPECT_EQ(stepped_value(s, scale, 1), "");
    EXPECT_EQ(stepped_value(s, scale, -1), "7");

    const Entry& volume = entry("audio.volume");
    EXPECT_EQ(stepped_value(s, volume, 1), "");
    EXPECT_EQ(stepped_value(s, volume, -1), "90");
    apply(s, volume, "5");
    EXPECT_EQ(stepped_value(s, volume, -1), "0");
}

TEST(IngameList, ChoicesWrapAround) {
    Settings s = defaults();
    const Entry& filter = entry("graphics.scale_mode");
    EXPECT_EQ(stepped_value(s, filter, 1), "integer");
    EXPECT_EQ(stepped_value(s, filter, -1), "stretch");
    apply(s, filter, "stretch");
    EXPECT_EQ(stepped_value(s, filter, 1), "fit");
}

TEST(IngameList, ComparisonPresetOffersOnlyEnhancedAndRemaster) {
    Settings s = defaults();
    const Entry& e = entry("graphics.comparison_preset");
    EXPECT_EQ(value_label(s, e), "Enhanced");
    EXPECT_EQ(stepped_value(s, e, 1), "remaster");
    apply(s, e, "remaster");
    EXPECT_EQ(stepped_value(s, e, 1), "enhanced");
    EXPECT_EQ(stepped_value(s, e, -1), "enhanced");
}

TEST(IngameList, PresetCyclesThroughTheNamedPresetsAndNeverSelectsCustom) {
    Settings s = defaults();
    const Entry& e = entry("graphics.preset");
    EXPECT_EQ(stepped_value(s, e, 1), "enhanced");
    EXPECT_EQ(stepped_value(s, e, -1), "remaster");
    apply(s, e, "remaster");
    EXPECT_EQ(stepped_value(s, e, 1), "original");
    // Changing an option away from a preset makes it Custom; stepping then goes on from the preset it was based on.
    apply(s, e, "enhanced");
    apply(s, entry("graphics.internal_res"), "7");
    ASSERT_EQ(value_label(s, e), "Custom");
    EXPECT_EQ(stepped_value(s, e, 1), "remaster");
    EXPECT_EQ(stepped_value(s, e, -1), "original");
}

TEST(IngameText, EncodesDigitsAndLettersAsTheFontCodes) {
    const std::vector<uint8_t> text = encode_game_text("Items 10");
    const std::vector<uint8_t> expected = {0x16, 0x28 + 19, 0x28 + 4, 0x28 + 12, 0x28 + 18, 1, 1, 5, 4, 0};
    // I t e m s <space> 1 0 + terminator
    EXPECT_EQ(text, expected);
}

TEST(IngameText, SymbolsUseTheTwoByteRange) {
    EXPECT_EQ(encode_game_text(":"), (std::vector<uint8_t>{1, 7, 0}));
    EXPECT_EQ(encode_game_text("."), (std::vector<uint8_t>{1, 5, 0}));
    EXPECT_EQ(encode_game_text("-"), (std::vector<uint8_t>{1, 0x1A, 0}));
    EXPECT_EQ(encode_game_text("~"), (std::vector<uint8_t>{1, 1, 0}));  // unknown characters become spaces
    EXPECT_EQ(encode_game_text(""), (std::vector<uint8_t>{0}));
}

// ---- Display rows ----------------------------------------------------------------------------------------------

namespace {

MonitorList two_monitors() {
    MonitorList list;
    MonitorInfo a{"DP-1", {1920, 1080}, {1920, 1080, 14400}, {{1920, 1080, 14400}, {1920, 1080, 6000}, {1280, 720, 6000}, {640, 480, 6000}}};
    MonitorInfo b{"LG ULTRAGEAR 27GL850", {2560, 1440}, {2560, 1440, 6000}, {{2560, 1440, 6000}}};
    list.monitors = {a, b};
    return list;
}

const Entry& resolution_entry() {
    for (const Entry& e : entries())
        if (e.kind == Kind::Resolution) return e;
    ADD_FAILURE() << "no resolution row";
    return entries().front();
}

void change(Settings& s, const std::vector<std::pair<std::string, std::string>>& changes) {
    for (const auto& [id, value] : changes) {
        std::string error;
        ASSERT_TRUE(set_text(s, *find_setting(id), value, error)) << error;
    }
}

}  // namespace

TEST(IngameDisplay, RowsFollowTheGraphicsPageInOrder) {
    std::vector<std::string> labels;
    for (const Entry& e : entries())
        if (e.page == Page::Graphics) labels.push_back(e.label);
    const auto at = [&](const std::string& l) { return std::find(labels.begin(), labels.end(), l) - labels.begin(); };
    EXPECT_LT(at("Scaling"), at("Display"));
    EXPECT_EQ(at("Monitor"), at("Display") + 1);
    EXPECT_EQ(at("Res"), at("Monitor") + 1);
    EXPECT_EQ(at("VSync"), at("Res") + 1);
    EXPECT_LT(at("VSync"), at("Pacing"));
    EXPECT_LT(at("Pacing"), at("Show FPS"));
    EXPECT_LT(at("Show FPS"), at("Gamma"));
    EXPECT_LT(at("Gamma"), at("Bright"));
    EXPECT_EQ(std::count(labels.begin(), labels.end(), "Win Width"), 0);
    EXPECT_EQ(std::count(labels.begin(), labels.end(), "Fullscreen"), 0);
}

TEST(IngameDisplay, MonitorRowShowsAutoANameThatFitsOrItsNumber) {
    const MonitorList list = two_monitors();
    RowContext context;
    context.monitors = &list;
    Settings s = defaults();
    const Entry& monitor = entry("graphics.monitor");
    EXPECT_EQ(value_label(s, monitor, context), "Auto");
    apply(s, monitor, "1");
    EXPECT_EQ(value_label(s, monitor, context), "DP-1");
    apply(s, monitor, "2");
    EXPECT_EQ(value_label(s, monitor, context), "2");  // the name is too long for the row
    EXPECT_LE(row_text(s, monitor, context).size(), 20u);
    EXPECT_EQ(value_label(s, monitor), "2");           // no monitor list: the number
}

TEST(IngameDisplay, MonitorRowStopsAtTheLastMonitor) {
    const MonitorList list = two_monitors();
    RowContext context;
    context.monitors = &list;
    Settings s = defaults();
    const Entry& monitor = entry("graphics.monitor");
    EXPECT_EQ(stepped_value(s, monitor, 1, context), "1");
    apply(s, monitor, "2");
    EXPECT_EQ(stepped_value(s, monitor, 1, context), "");
    EXPECT_EQ(stepped_value(s, monitor, -1, context), "1");
    apply(s, monitor, "0");
    EXPECT_EQ(stepped_value(s, monitor, -1, context), "");
}

TEST(IngameDisplay, WindowedResolutionStepsThroughSizesThatFit) {
    const MonitorList list = two_monitors();
    RowContext context;
    context.monitors = &list;
    Settings s = defaults();
    apply(s, entry("graphics.monitor"), "1");
    EXPECT_EQ(value_label(s, resolution_entry(), context), "1280x960");
    const auto up = resolution_changes(s, context, 1);
    ASSERT_EQ(up.size(), 2u);
    EXPECT_EQ(up[0].first, "graphics.window_width");
    EXPECT_EQ(up[0].second, "1440");
    EXPECT_EQ(up[1].second, "900");
    change(s, up);
    EXPECT_EQ(value_label(s, resolution_entry(), context), "1440x900");
    const auto down = resolution_changes(s, context, -1);
    ASSERT_EQ(down.size(), 2u);
    EXPECT_EQ(down[0].second, "1280");
}

TEST(IngameDisplay, WindowedResolutionStopsAtBothEnds) {
    MonitorList list;
    list.monitors = {{"A", {1024, 768}, {1024, 768, 6000}, {}}};
    RowContext context;
    context.monitors = &list;
    Settings s = defaults();
    change(s, {{"graphics.window_width", "1024"}, {"graphics.window_height", "768"}});
    EXPECT_TRUE(resolution_changes(s, context, 1).empty());
    change(s, {{"graphics.window_width", "640"}, {"graphics.window_height", "480"}});
    EXPECT_TRUE(resolution_changes(s, context, -1).empty());
}

TEST(IngameDisplay, BorderlessUsesTheDesktopAndDoesNotStep) {
    const MonitorList list = two_monitors();
    RowContext context;
    context.monitors = &list;
    Settings s = defaults();
    apply(s, entry("graphics.display_mode"), "borderless");
    EXPECT_EQ(value_label(s, resolution_entry(), context), "Desktop");
    EXPECT_TRUE(resolution_changes(s, context, 1).empty());
}

TEST(IngameDisplay, ExclusiveResolutionListsTheMonitorsOwnModes) {
    const MonitorList list = two_monitors();
    RowContext context;
    context.monitors = &list;
    Settings s = defaults();
    apply(s, entry("graphics.display_mode"), "exclusive");
    apply(s, entry("graphics.monitor"), "1");
    EXPECT_EQ(value_label(s, resolution_entry(), context), "1920x1080 144Hz");  // the desktop mode until one is chosen
    EXPECT_EQ(row_text(s, resolution_entry(), context), "1920x1080 144Hz");  // too wide for a label
    EXPECT_TRUE(resolution_changes(s, context, 1).empty());                   // already the last mode
    const auto down = resolution_changes(s, context, -1);
    ASSERT_EQ(down.size(), 3u);
    EXPECT_EQ(down[0].second, "1920");
    EXPECT_EQ(down[1].second, "1080");
    EXPECT_EQ(down[2].second, "6000");
    change(s, down);
    EXPECT_EQ(value_label(s, resolution_entry(), context), "1920x1080 60Hz");
}

TEST(IngameDisplay, ExclusiveWithoutMonitorInformationReadsDesktop) {
    Settings s = defaults();
    apply(s, entry("graphics.display_mode"), "exclusive");
    EXPECT_EQ(value_label(s, resolution_entry()), "Desktop");
    EXPECT_TRUE(resolution_changes(s, {}, 1).empty());
}

TEST(IngameDisplay, AdaptiveVsyncIsOnlyOfferedWhereItWorks) {
    Settings s = defaults();
    const Entry& vsync = entry("graphics.vsync");
    EXPECT_EQ(stepped_value(s, vsync, 1), "off");  // on wraps past the missing adaptive
    RowContext adaptive;
    adaptive.adaptive_vsync = true;
    EXPECT_EQ(stepped_value(s, vsync, 1, adaptive), "adaptive");
    apply(s, vsync, "adaptive");
    EXPECT_EQ(value_label(s, vsync), "Adaptive");
    EXPECT_EQ(stepped_value(s, vsync, 1), "on");  // a saved adaptive on a path without it steps back to the list
}

TEST(IngameDisplay, GammaAndBrightnessReadAsValuesAndStep) {
    Settings s = defaults();
    const Entry& gamma = entry("graphics.gamma");
    const Entry& bright = entry("graphics.brightness");
    EXPECT_EQ(row_text(s, gamma), "Gamma: 1.00");
    EXPECT_EQ(stepped_value(s, gamma, 1), "105");
    apply(s, gamma, "105");
    EXPECT_EQ(value_label(s, gamma), "1.05");
    apply(s, gamma, "80");
    EXPECT_EQ(value_label(s, gamma), "0.80");
    EXPECT_EQ(stepped_value(s, gamma, -1), "");
    apply(s, gamma, "140");
    EXPECT_EQ(stepped_value(s, gamma, 1), "");
    EXPECT_EQ(value_label(s, bright), "0");
    apply(s, bright, "10");
    EXPECT_EQ(value_label(s, bright), "+10");
    apply(s, bright, "-20");
    EXPECT_EQ(value_label(s, bright), "-20");
}

TEST(IngameDisplay, EveryDisplayRowFitsWhateverTheChoice) {
    const MonitorList list = two_monitors();
    RowContext context;
    context.monitors = &list;
    context.adaptive_vsync = true;
    Settings s = defaults();
    for (const char* mode : {"windowed", "borderless", "exclusive"}) {
        apply(s, entry("graphics.display_mode"), mode);
        for (const char* monitor : {"0", "1", "2"}) {
            apply(s, entry("graphics.monitor"), monitor);
            for (const Entry& e : entries())
                if (e.page == Page::Graphics) EXPECT_LE(row_text(s, e, context).size(), 20u) << e.label << " " << mode << " " << monitor;
        }
    }
}

TEST(IngameList, HdrRowsReadNotAvailableWithoutAnHdrDisplay) {
    Settings s = defaults();
    RowContext none;
    for (const char* id : {"graphics.hdr", "graphics.hdr_peak_nits", "graphics.hdr_paper_white"}) {
        EXPECT_EQ(value_label(s, entry(id), none), "N/A") << id;
        EXPECT_EQ(stepped_value(s, entry(id), 1, none), "") << id;
        EXPECT_EQ(stepped_value(s, entry(id), -1, none), "") << id;
    }
    EXPECT_EQ(row_text(s, entry("graphics.hdr"), none), "HDR: N/A");
}

TEST(IngameList, HdrRowsWorkOnAnHdrDisplay) {
    Settings s = defaults();
    RowContext hdr;
    hdr.hdr_available = true;
    EXPECT_EQ(row_text(s, entry("graphics.hdr"), hdr), "HDR: Off");
    EXPECT_EQ(stepped_value(s, entry("graphics.hdr"), 1, hdr), "true");
    EXPECT_EQ(row_text(s, entry("graphics.hdr_peak_nits"), hdr), "HDR Peak: 1000");
    EXPECT_EQ(stepped_value(s, entry("graphics.hdr_peak_nits"), 1, hdr), "1050");
    EXPECT_EQ(stepped_value(s, entry("graphics.hdr_paper_white"), -1, hdr), "193");
    apply(s, entry("graphics.hdr_peak_nits"), "1500");
    EXPECT_EQ(stepped_value(s, entry("graphics.hdr_peak_nits"), 1, hdr), "");  // at the limit
    apply(s, entry("graphics.hdr_paper_white"), "300");
    EXPECT_EQ(stepped_value(s, entry("graphics.hdr_paper_white"), 1, hdr), "");
}

TEST(IngameList, WidescreenRowCyclesTheAspects) {
    Settings s = defaults();
    const Entry& e = entry("graphics.widescreen");
    EXPECT_EQ(row_text(s, e), "Widescreen: Off");
    apply(s, e, stepped_value(s, e, 1));
    EXPECT_EQ(row_text(s, e), "Widescreen: 16:9");
    apply(s, e, stepped_value(s, e, 1));
    EXPECT_EQ(value_label(s, e), "16:10");
    apply(s, e, "21:9");
    apply(s, e, stepped_value(s, e, 1));
    EXPECT_EQ(value_label(s, e), "Off");
}

TEST(ScreenLayout, CentresWidthOnTheScreen) {
    EXPECT_EQ(dw3app::ingame::centred_x(100), 110u);
    EXPECT_EQ(dw3app::ingame::centred_x(101), 109u);
    EXPECT_EQ(dw3app::ingame::centred_x(0), 160u);
}

TEST(ScreenLayout, WideTextStartsAtTheLeftEdge) {
    EXPECT_EQ(dw3app::ingame::centred_x(320), 0u);
    EXPECT_EQ(dw3app::ingame::centred_x(400), 0u);
}

TEST(ScreenLayout, CursorSitsLeftOfTheColumn) {
    EXPECT_EQ(dw3app::ingame::cursor_x_for(104), 91u);
    EXPECT_EQ(dw3app::ingame::cursor_x_for(5), 0u);
    EXPECT_EQ(dw3app::ingame::cursor_x_for(dw3app::ingame::column_x(200)), 47u);
}
