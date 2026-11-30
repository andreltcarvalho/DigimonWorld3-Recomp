# European quality-of-life lab

Based on [ArmDucks/DigimonWorld3-Recomp](https://github.com/ArmDucks/DigimonWorld3-Recomp) at `bc4340b2067e5a721f895d078db28d26d1891fba`.

## Run the Windows lab

1. Clone this branch into a folder named `ArmDucks-PAL-QoL`. Use your own SLES-03936 disc and place its CUE at `game/Digimon World 2003 (Europe).cue`, with the BIN where that CUE expects it. Disc images, generated game code, and memory cards stay local.
2. With Clang, CMake, Ninja, and the Windows build tools available, build the software-renderer executable from the checkout. See [Building](BUILDING.md) for toolchain and dependency details.

   ```powershell
   cmake -S . -B build/pal-check -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DDW3_HW_RENDERER=OFF -DDW3_FETCH_SDL=ON
   cmake --build build/pal-check --target dw3recomp
   ```

3. For automatic module preparation, put the Zig toolchain from the upstream Windows distribution beside the built executable in `build/pal-check/app/toolchain`. The lab also recognizes the toolchain staged by the converter's private EU runtime. If you supply a locally compiled `build/pal-check/dw3game.dll`, regenerate it from the branch's current PAL configuration after changes to the recompiler or its configuration.
4. Put a **copy** of your PAL memory card at `lab-data/profile/DW3Recomp/memcards/slot1.mcd`. To migrate a USA card instead, clone the [save converter](https://github.com/andreltcarvalho/dw3-save-converter) as a sibling named `dw3-save-converter`, install Node.js 20 or later, and create the `dw3-save-converter/lab-private` and `ArmDucks-PAL-QoL/lab-data/profile` directories. With Recomp closed, run `./tools/import-usa-save.ps1`. It reads the USA card from your Windows roaming profile and backs up the previous lab card when replacing it. See [converter validation](https://github.com/andreltcarvalho/dw3-save-converter/blob/master/docs/VALIDATION.md) for experimental migration limits.
5. Run `./tools/run-pal-lab.ps1`. The launcher enables Quick Battle Results by default. Pass `-QuickBattleResults:$false` to turn it off, and use `-XpShare`, `-BattleText instant`, `-FastMusic`, and `-FastTravel` to enable the other features. With `-PrepareOnly`, the script prepares the module and exits before gameplay. With `-SmokeTest`, it runs on a disposable profile.

The Windows executable enforces the lab profile. Use the launcher to set the profile paths and supply `--no-config`. The [settings guide](SETTINGS.md#gameplay-options) describes each in-game option.

## P0: save isolation and publication

- Windows lab builds refuse to start unless their default user-data directory is inside this checkout's lab-data directory. External card overrides, configuration files and setup are rejected before opening a card. Profile links and multiply-linked files are rejected.
- The launcher uses the isolated default cards; smoke tests create a unique profile and verify the persistent lab card's SHA-256 before and after the run. Smoke copies remain private under lab-data.
- The executable and importer hold the same exclusive profile lock during operation. A running game is never terminated by the scripts.
- Import publication stages a verified card beside the destination, flushes it, and uses File.Replace (with a backup) or File.Move for a first import. No fallback to an in-place overwrite is permitted.
- `tools/test-card-publication.ps1` exercises initial publication, replacement and backup collision on synthetic files. A filesystem that refuses atomic rename must fail closed; no original card is involved in this test.
- Initial Windows software build passed; direct launch with the default external profile was rejected, and a 3200-frame isolated smoke test completed with the persistent card unchanged. This is boot validation, not a won-battle or travel acceptance test.

## Phase 1: rendering compatibility

- Fixed the stage source shared by HD background generation and the seamless-background library: discover the hidden AAA directory rather than hardcoding USA sector 473. Europe uses sector 475.
- The setup wizard now labels both supported retail editions correctly.
- Fixed PAL bottom-edge VRAM leakage: the presentation paths use the programmed active vertical scanline range, rather than the nominal PAL framebuffer height. A real-disc audit reported 43..283 (240 active lines vs. 256 nominal) and the captured load screen no longer shows the bottom strip. The regression test also covers full-height and interlaced PAL modes.
- Regression tests cover synthetic discs at both offsets and parse every field map on either retail disc when present. They also verify map extents used by seamless backgrounds.
- Restored the software-only build path by excluding GPU-only code when Plume is disabled. This is a local test-build prerequisite, not a PAL rendering change.
- Visual acceptance is still pending on an actual GPU renderer build. The local CPU-only tests cannot establish that HD rendering, widescreen, or every PAL display mode looks correct.

Local validation: the Windows Release software build linked successfully; all 134 renderer tests passed, including both actual discs, and the European module booted for 600 frames with an isolated copy of the converted card. The card retained its original checksum. The startup logs did contain VSync/MDEC timeout messages; the run completed, but these are not certified fixed.

Run `tools/run-pal-lab.ps1` to test the isolated software build. That build does not support GPU-only HD effects. The next graphics gate requires a GPU-enabled build; the local toolchain does not currently expose glslang/Plume.

## Phase 2: optional gameplay improvements

- Battle Text: Inherit, Fast, Instant; uses the existing message-window path only in battle mode. Automatic skipping is not included yet; it needs a verified distinction between redundant messages and player decisions.
- XP Share: experimental full base **partner** XP for each occupied, living results row rather than the original participation-based share. The original grant, gear bonus and XP cap remain in place. The result task's form-growth substate now includes all equipped, owned forms of living partners, even when starting as a rookie, with a divisor of one. The original level and skill logic remains in control. `Form XP:` diagnostics report before/after XP and level. Default off. Needs actual won-battle/progression testing before release.
- Real PAL player test: partner rewards 224/224/224 and 225/0/225 were logged, but no form XP hooks ran. The generated results update called the partner substate dispatcher directly, bypassing host overrides. Added the regional dispatcher addresses to `exe.dynamic_calls`, regenerated the PAL module and verified its call now goes through `dw3_call`. Rebuilt both the DLL and application. The actual form reward still needs a repeat game test.
- FF Music: PAL wrapper 0x8002FABC, located by matching the USA wrapper's instructions and checking its single call from the PAL dispatcher at 0x8002F66C. Regenerated the module with the dynamic call, and built it locally using Clang/CMake after Zig failed a cache rename under the sandbox. An audit with the converted card reached the field, recorded 1554 music ticks at 2x of which exactly 777 were skipped, then exited normally. The original card and lab copy retained the same SHA-256. Audible quality still needs testing.

Test launcher: `tools/run-pal-lab.ps1 -FastMusic -XpShare -BattleText instant`. Add `-SmokeTest` for an unattended boot audit. GPU effects require a GPU-enabled build.

Follow-up XP policy: a player test confirmed form XP was granted to all nine equipped forms. Shared form XP now applies to every owned, equipped form (up to three per living partner, including bench members), regardless of ON status. Unequipped forms and defeated partners receive no shared form XP. The original report/grant path remains unchanged.

- **XP multiplier** adds 20×, 50× and 200×. Rookie XP retains the 999,999 cap. Form Skill EXP is multiplied after the original per-battle award cap, and the original growth routine processes level-ups and skills.
- **Quick Battle Results** confirms individual partner XP awards and standard rookie or form level-ups. Skill and form unlocks and the final reward screen still require input. The application setting defaults to off. The lab launcher enables it by default.

## Phase 3: experimental fast travel (PAL)

Stability update (P1): the earlier disconnected-region fallback is disabled.
A destination now requires a continuous route of visited maps through open
original doors, and a return route to the origin. Scripted transports are not
assumed available merely because both endpoints were visited. Consequently
some previously selectable destinations are unavailable; normal travel remains
unchanged. Static door parsing still cannot prove every dynamic story event is
safe, so broader actual-game acceptance is pending.

Shared-XP checkpoints (P3 precaution): keyboard/controller save-state creation
is blocked during battle/results while XP share is enabled or an active shared
report is in progress. Normal PS1 saves and field save states remain unchanged.
Old mid-battle states do not contain the host eligibility snapshot.

Current-card audit: `tools/run-pal-lab.ps1 -SmokeTest -CurrentUSA -XpShare -FastMusic -BattleText instant -FastTravel`
converts a private copy of the current USA card into a new disposable profile,
verifies the conversion, and checks both original and persistent lab card hashes.
The current USA card converted successfully and both hashes were unchanged
after repeated boot audits (3200 and 5000 frames). The timed menu inputs are
not a reliable load-game assertion: manual loading and actual gameplay remain
acceptance requirements. Startup VSync/MDEC timeout diagnostics remain upstream
observations, not certified fixes.

- Enabled independently via Settings > Gameplay > Fast Travel or `tools/run-pal-lab.ps1 -FastMusic -XpShare -BattleText instant -FastTravel`.
- Open the original world map, select a visited area, and press confirm twice. Selecting the current area, an unavailable area, or cancelling does not move the player. The original map's grouped areas can contain multiple field maps; the route selects a reachable visited entry through an original door.
- The route graph is built from original stage-overlay door tables on the player's PAL disc. Both door conditions are checked through the game's own flag function; uncertain slot tables and local predicates are rejected. All intermediate maps must already have been visited. Travel writes only the original arrival fields and uses the original mode-request function. No new save fields or progression flags.
- The rebuilt PAL module routes the original world-map update through the host override. All 49 in-game tests passed with the real disc, which yielded 466 accepted door records. An 8800-frame automated audit loaded a disposable copy of the current converted card, selected a different visited map area, confirmed twice and reached the destination without crashing. The card SHA-256 was unchanged. Broader route coverage and story-state testing remain pending; the feature stays off by default.
- The original global story-progress predicate (0x70) is evaluated when checking doors. Destinations in areas disconnected by the current door graph are unavailable through the map shortcut.

## Publication validation

The Windows software build completed. The in-game, settings, recompiler, renderer and runtime suites passed 3,752 tests with 10 skips. The in-game suite included the European disc's door graph. The Windows card publication script passed all three synthetic checks. The generated USA and European battle reports both dispatch the Skill EXP award through the existing function table, which reaches the runtime hook.

The 200× reward path and Quick Battle Results have automated coverage. This publication pass did not replay a won battle or test the GPU renderer. Earlier boot and gameplay observations above are tied to the builds described there.

## Roadmap and acceptance gates

1. PAL graphics: validate Original, Enhanced and Remaster presets; seamless maps and HD background generation; transitions, battle screens and menus with a copied European save. Record any reproducible visual differences separately.
2. Battle text: validate the new battle-specific rendering speeds in a battle. Add redundant-text skip only after tracing the message types and explicit confirmation/warning paths.
3. Fast-forward music: validate 4x and audible transitions between maps, menus and battles.
4. Fast travel: experimental PAL integration implemented and one real route verified; exercise more maps and progression states before enabling by default.
5. XP share and Quick Battle Results: retest won battles on the current European build with defeated and benched partners, multiple levels in one battle, and mixed level-up and unlock notices. The eligibility snapshot clears on state load or a new battle. Loading directly into an ongoing result report uses the original eligibility behavior.

Keep each feature independently switchable, avoid balance changes, preserve standard PS1 memory cards, and prepare separate reviewable changes.

## Reference implementation research

- [Definitive Edition travel](https://github.com/al4xdev/digimon-world-3-definitive-edition/blob/c3efcccbd265472acd5bfc41ffa1a1f938f3b263/port/game/definitive_travel.c): registers save terminals, uses the existing field transition, freezes field events while the menu is open, requires a second confirmation, and persists an extension mask. Do not adopt its extended card record or fixed spawn points for arbitrary map travel.
- [Feerdus map hook](https://github.com/Feerdus95/dw3-native-port/blob/7a44086381d910b55fc796d7240acc84129b6739/patches/src/menus/field_menu/map_screen.c.patch): tests original exit conditions and original visited flags, changes the destination on the map menu return, and requests the existing field transition after a fade. Our independent `travel_routes.h` implements a stricter graph policy: require a currently traversable route and a real destination door. `travel_disc.cpp` reads the original slot tables without executing their stage initialisers; `gameplay.cpp` integrates the map and original flag check. Tests cover blocked, unknown, current, and doorless targets.
- [Feerdus report](https://github.com/Feerdus95/dw3-native-port/blob/7a44086381d910b55fc796d7240acc84129b6739/patches/src/battle/report/report.c.patch) and [form growth](https://github.com/Feerdus95/dw3-native-port/blob/7a44086381d910b55fc796d7240acc84129b6739/patches/src/battle/report/partner.c.patch): take eligibility from HP at battle end, apply full partner XP to living members, and award form experience to forms used or selected. The ArmDucks battle-end hook captures the fighter HP before the original game gives defeated partners 1 HP on return to the field. The report hook includes eligible bench rows in the original reward sequence; the form hook uses the packed owned slots and selected entry. Seven focused experience/settings tests and 47 in-game tests passed; a 3200-frame boot audit completed with the music hook still retaining exactly half the ticks at 2x (800 of 1600 skipped). No actual won-battle acceptance test yet. The report logs `XP share: eligible=... awards=...` for manual validation.
