# Unit tests for wacki-src

Custom minimal header-only test framework + 66 suites. They link most
of the engine as it is: both script VMs, scene logic, actors, inventory,
mixer, menus, saves, parsers and decoders. Designed as a **safety net for
refactoring** — every test pins a contract that's load-bearing for the
port, so if a refactor accidentally changes byte layout, opcode
constants, depack output, RNG sequence, VM dispatch, or PE-loader
behavior, the test that owns that contract fails immediately with a
precise diff.

The production sources compile against a stub `SDL.h` (`tests/sdl_stub/`).
What is left out — SDL itself, the main loop, room presentation — is
replaced in `tests/test_engine_stubs.c` and `tests/fake_audio.c`. The VM
tests build tiny hand-crafted bytecode programs, run them through the REAL
dispatcher (`src/vm/main.c`), and verify what they changed.

## Quick start

```
make test
```

Builds `dist/run-tests` (no SDL — uses `tests/sdl_stub/SDL.h`) and
runs all 66 suites. Exit code 0 if every test passes. Output:

```
[wacki-tests] running 66 suites

[suite 1/65] entity_layout
  PASS  entity_size_at_least_e0
…
[wacki-tests] 692 passed, 0 failed
```

`make test-asan` builds and runs the same suite under AddressSanitizer +
UBSan (memory checking for the file-format parsers and raw-byte entity
paths). It needs neither SDL2 nor WACKI.EXE, so CI runs it on every push
and PR — see [CI integration](#ci-integration).

## Coverage map

| Suite | Cases | What it locks | Production code |
|---|---:|---|---|
| `entity_layout` | 3 + 36 SA | Byte offsets of `Entity`, `WackiSlot`, `WackiSaveFile`, magic constants (compile-time `_Static_assert`) | `include/wacki/types.h` |
| `rng` | 8 | `WackiRand` determinism + golden-vector first 6 outputs for seed=1 | `src/util/rng.c` |
| `pkv2` | 14 | PKv2 depack: header parse, literal mode, one hand-made compressed stream and damaged variants of it (each must be rejected without writing output) | `src/depack.c` |
| `archive` | 11 | DTA mount + name lookup (case-fold) + miss/bad-magic handling + damaged entries and index (bad magic, stream past EOF, absurd sizes and offsets) | `src/archive.c` |
| `save` | 9 | `.sav` wire format constants + struct sizes + field offsets | `include/wacki/types.h` |
| `save_io` | 14 | Wacki.sav file I/O — defaults, roundtrip, atomic write, corrupt magic, full disk and failed replace (old save survives), refused save kept as `Wacki.sav.bad`, saves of older versions never mute the game | `src/save.c`, `src/platform/sdl/save_host.c` |
| `assets` | 16 | ANIM/MASK/FILD header parse + bbox + flag_22/kind logic + rejection of damaged frame counts, tables and offsets | `src/assets.c` |
| `font` | 8 | `FindKeyInTaggedTable` (tagged-table walker) + `ParseFutFontFile` 1bpp | `src/font.c` |
| `walker` | 12 | Production walk opcode 0x15 through `EntityWalkerTick`: 16.16 accumulator, exact path, no overshoot at any speed | `src/actor/vm.c` |
| `graphics` | 23 | `DepackRleFrame` (RLE decode + marker_A==marker_B collision) + `InstallPalette` (full/partial/out-of-range/first=255 boundary) + `SetAlphaTint` + **BlitSpriteToBackbuffer** (color-key mode 0, opaque mode 1, right-edge clip, negative dx left-clip, negative dy top-clip, NULL src safety) + **PaintImageToBackbuffer** + `FadeOutToBlack` with transitions on and off | `src/graphics.c` |
| `pe_loader` | 7 | Minimal PE32 build + section map + VA range check | `src/pe_loader.c` |
| `binary_data` | 4 | `xlat_binary_ptr` / `xlat_asset_name` — NULL guard + PE integration | `src/binary_data.c` |
| `timer` | 3 | Multimedia timer stub semantics (rc=1/0, no callback fired) | `src/timer.c` |
| `script_vm` | 13 | Opcode constants + bytecode operand layout, run by a mock interpreter inside the test (characterization) | `docs/script-vm.md` |
| `real_vm` | 17 | **PRODUCTION** `RunScriptInterpreter`: VAR_SET/ADD/SUB/OR/ANDNOT, this/that remap on a0=0x27/0x28, GET_CUR_ROOM, GET_ACTOR_ID, IS_ITEM, GET_HELD_ITEM, InventoryHasItem, ABORT vs EOF vs END_FORCE semantics | `src/vm/main.c` |
| `inventory` | 21 | Inventory state machine: add/remove/has, 60-slot limit, no duplicates, page next/prev/collapse, `InventorySetPageForItem` | `src/hud/inventory.c` |
| `sound_queue` | 9 | Light sources of op 0x41/0x42 (the "sound" name is legacy): empty queue = identity, falloff, accumulation, clamping, R in the low byte | `src/audio/sound_queue.c` |
| `vm_control_flow` | 16 | **PRODUCTION** IF/ELSE/GOTO/LABEL/LOOP including round-31 regression: `skip_to_endif` and `find_label` step over op 0x55 END_FORCE (only 0x56 terminates scan). Nested IF skip depth balancing. Signed `IF_GT` (op 0x02). Six IF variants taken/skipped. | `src/vm/main.c` |
| `vm_script_parser` | 12 | `LoadScriptFile`, `FindScriptByStageAndRoom` (stays inside its stage, ignores case), `ScriptObjFindSection` with/without altparam terminator, last-section extends to EOF, accessors with NULL self | `src/vm/script_obj.c`, `src/vm/parser.c` |
| `vm_call_stack` | 6 | CALL_SUB (0x25) + TAILCALL (0x24) via minimal PE fixture w `/tmp` — callee runs, control returns post-call, propagate this/that, sequential calls, unresolved VA falls through, stack overflow recovery contract | `src/vm/main.c`, `src/pe_loader.c` |
| `vm_more_ops` | 24 | Pozostałe opcodes: SET_CURSOR_SPEED (0x40), SET_VERB / g_held_item (0x2B), FLAG_CLEAR/SET (0x43/0x44), op 0x2A (RAND), PRELOAD_LIST_A/B (0x2E/0x2F), SPAWN_ENTITY (0x30), rejestracja i niszczenie po id branym dosłownie, NUDGE_ENT (0x47), GET_ENT_X/Y (0x4B/0x4C), SET_ENT_POS (0x28), TIMER_SET (0x0B), WAIT_FRAME (0x13), DEBUG_LOG (0x57) | `src/vm/main.c` |
| `vm_walk_anim` | 8 | Smoke: ANIM_ACTOR1/2 (0x10/0x11), ANIM_BOTH (0x12), WALK_MODE1 (0x35), WALKTO (0x38), ATTACH_PROP (0x3B) przechodzą bez crasha; RESET_ACTORS (0x33) czyści pola walkera na g_actor[0/1] | `src/vm/main.c` |
| `vm_dialog` | 2 | Smoke: QUEUE_DIALOG (0x19) i DROP (0x1F) przechodzą bez crasha. Zachowanie dialogów pokrywa `dialog_stack`, ekwipunku `inventory` | `src/vm/main.c` |
| `vm_misc_ops` | 17 | SET_ENTITY_SCRIPT (0x0E) — reset stanu, bohater ukryty i widoczny, SET_ENTITY_ANIM (0x0F), WAIT_MS (0x14), WAIT_ENT_IDLE (0x15), WAIT_ANIM_FRAME (0x26 + 0x3D), SET_OBJ_PROP (0x27) unresolved VA safe, 0x50/0x51 bez assetu, SHOW_PICTURE (0x54) NULL name path | `src/vm/main.c` |
| `vm_safety` | 9 | **PRODUCTION safety net**: op > 0x57 → END, len > 32 → END, boundary at op exactly 0x57 (valid), boundary at len 32 (valid), var index masking 0x1FF, this/that remap z dużymi this_id, **bogus op inside CALL_SUB callee pops stack** (regression test) | `src/vm/main.c` |
| `vm_game_over` | 9 | **CRITICAL Bug 2 fix**: VAR_SET var[14] (=1/3/4 death/chapter/stage-end) musi być widoczne via `g_game_over_code` macro (alias do `*(int *)&g_script_vars[14]`), VAR_ADD/VAR_OR na var[14] propagują, neighbour spill nie zachodzi (vars[13]/[15] safe), g_return_reg alias do low word var[4], op 0x29 GET_CUR_ROOM zapisuje tylko low 16 bits | `include/wacki/globals.h`, `src/vm/main.c` |
| `per_entity_vm` | 9 | **Characterization** z mockiem: opcode constants (END=0x21, LABEL=0x0A), stride contract `dlt * 2` bytes (vs main VM `len * 4`), END terminator, dlt=0 defensive break, scan_for_label by exact id + wildcard 0xFFFF, scan stops at END | `docs/per-entity-vm.md` |
| `archive_extended` | 5 | Multi-entry DTA (5 files, all findable), repeated lookups (no state leak), mixed-case query matches uppercase entry, zero-entry terminator NIE matchuje empty query | `src/archive.c` |
| `pe_loader_malformed` | 9 | File < 0x200 rejected, e_lfanew past EOF rejected, missing PE signature rejected, optional header < 0x60 rejected, too many sections rejected, virtual extent > 0x10000000 rejected, virtual extent < 0x1000 rejected, **section rptr past EOF SKIPS but load succeeds** (calloc-zero default), NULL path rejected | `src/pe_loader.c` |
| `assets_rle` | 3 | **ANIM kind=3 integration**: flag_22 != 0 → kind=3, pixel_ptrs[N] punkt na RLE block (3-byte header + stream), DepackRleFrame integration decoduje frame poprawnie, flag_22 raw bits preserved (alpha-plane marker bit 0) | `src/assets.c` + `src/graphics.c` |
| `font_color` | 10 | **Futura.30 color font** (sub-magic 0x3EA + raw[0x70] bit 0x40): plane_count from raw[0x90], plane[i] offsets at +0x9A + i*4 (BE32), zero-offset plane skipped (NULL), gating purely na flag byte; uszkodzone nagłówki, tablice i glyphy odrzucane | `src/font.c` |
| `save_slot` | 13 | LoadSaveSlot: script_vars / entity_state / scene_snapshot field-copy z slot do live globals, g_cur_etap + g_cur_komnata set, out-of-range, empty slot, zły etap i nieznana komnata odrzucone, QuickSaveToSlot refuses gdy nie-in-game, QuickLoadFromSlot empty slot rejected | `src/save.c` |
| `vm_with_pe` | 7 | **VM ops z PE fixture**: op 0x0E SET_ENTITY_SCRIPT z resolvable VA → bytecode bound do entity[+0x2C] przez ent_ptr_intern; op 0x28 SET_ENT_POS **foot-anchor compensation** (atlas + flag bit 1 → drawn_x = raw + atlas.off_drawX[fid]), no-atlas path, flag-not-set path, frame >= frame_count safety; op 0x27 SET_OBJ_PROP — tagged-table write (idx != 0), idx == 0 first-record skip | `src/vm/main.c`, `src/pe_loader.c` |
| `vm_show_text_bind` | 4 | **Op 0x09 speech-bind path**: QUEUE_DIALOG (0x19) push, SHOW_TEXT (0x09) match → FindEntityByVerbId, xlat_binary_ptr bytecode → reset state + ent_ptr_intern bind, walker state cleared, g_speech_unbind_speaker/data stash gated by `if (sp)` (NOT `if (new_bc)`), no-queue / no-entity / unresolved-ptr-but-sp-found permutations | `src/vm/main.c` |
| `graphics_alpha` | 9 | **BlitAlphaScaled** modes 0/1/2: mode 0 (nearest) 1:1 passthrough, 2× upscale/downscale x i y axes, mode 1 (1D box + RGB12 quant) z grayscale palette roundtrips close-to-source, mode 2 (2D box) smoke, safety bails (dst > 0x400, NULL src, zero dims) | `src/anim/alpha_blit.c` |
| `vm_wait_break` | 9 | **Wait-loop break conditions** (op 0x14/0x15/0x26/0x3D): PlatformShouldQuit settable stub → wait loops exit after 1 iter; g_game_over_code (= var[14]) → same; WAIT_MS continues normalnie bez break; **safety cap 2000** w op 0x26/0x3D verified (program nie hanguje gdy żadne break nie firuje) | `src/vm/main.c` |
| `vm_corner_cases` | 8 | VAR_SET imm=0 (explicit zero), VAR_OR imm=0 (no-op), **IF_AND imm=0 always-taken** ((v & 0) == 0), LOOP limit=1 (exactly 1 iter), **chained TAILCALL** (A → B → END_FORCE via 2 PE blocks), GOTO to LABEL at offset 0, 25-VAR_SET long program smoke, ELSE-after-taken-IF skips entire ELSE body to ENDIF | `src/vm/main.c` |
| `archive_lifecycle` | 4 | OpenDtaArchiveFile dwa razy z różnymi archives → second replaces first (lookup miss/hit flip), same path twice idempotent, **case-fold basename retry** (lowercase path → fopen fail → uppercase retry succeeds), no-uppercase fallback path | `src/archive.c` |
| `pe_loader_lifecycle` | 6 | Free clears Loaded/Read/ContainsVA state, multiple Free safe (no double-free), **second Init replaces first** (VA range flips), Init without Free works (visible state replaced), **failed Init keeps previous mapping** (conservative), 3-cycle Free/Init alternation | `src/pe_loader.c` |
| `save_io_extended` | 6 | All 10 slots writable independently + readable, **all WackiSettings fields** persist (light, transitions, sound, speakers, stereo, rate, dialogues, format), settings+slots roundtrip together, repeated Writes preserve last-written, entity_state + scene_snapshot per-slot, file size remains WACKI_SAVE_SIZE across writes | `src/save.c` |
| `heap_cygio` | 8 | xmalloc/xfree/xcalloc (zero-init flag), fopen_cyg roundtrip read/write/seek SEEK_SET/SEEK_END/tell, fclose_cyg NULL safety | `src/heap.c` + `src/platform/sdl/file_host.c` |
| `panel_hit_test` | 25 | PanelHitTest: 6 cells, exact pixel edges, hidden panel, NULL asset, panel origin | `src/hud/panel.c` |
| `click_hit_test` | 27 | ClickHitTest: masks and sprites as targets, per-pixel test on raw and RLE frames, winner by foot_y, verb chosen by frame, part hidden by scenery is not clickable | `src/scene/hit_test.c` |
| `per_entity_vm_real` | 31 | **PRODUCTION** per-entity VM through `EntityWalkerTick`: anchors, frames, delays, flags, loop counters, fade depth, atlas swap, scale clamp, PC kept between ticks | `src/actor/vm.c` |
| `click_queue` | 9 | Deferred clicks of per-entity op 0x22: FIFO drain, 10-slot cap, nested flush | `src/scene/click_queue.c` |
| `update_registration` | 15 | (kind, id) table: LIFO lookup, skip list, unregister one / all of a kind (0xFFFF) | `src/actor/registration.c` |
| `ent_ptr_intern` | 12 | Pointer slots for 4-byte entity fields on 64-bit hosts: roundtrip, deduplication, slot 0 = NULL, bad slots | `src/actor/intern.c` |
| `sampl_parser` | 18 | `[sampl]` tuples (`(N,)`, `(N,M)`, `(,M)`), random pools, section boundaries, room music tracks | `src/audio/sfx.c` |
| `mixer` | 34 | Real mixer on a fake device: loops from the `smpl` chunk, stop frames, channel stealing, music, sounds of an off-screen or freed asset, panning by screen position, the Solund options (mute, mono, 11 kHz, swapped speakers) | `src/audio.c`, `src/audio/sfx.c` |
| `komnata_load` | 4 | LoadKomnata always runs two settling ticks after the enter script; a room with a panel drops the held item | `src/scene/komnata.c` |
| `flic_decoder` | 8 | FLIC frames: valid COPY/BLACK chunks, oversized frames, short bodies, lying chunk sizes, garbage BRUN/DELTA stay in bounds | `src/flic/decoder.c` |
| `menu` | 9 | RunMenuScene input (ESC, hotkeys, latches do not leak out) + save/load slot picker, failed save is reported | `src/menu/menu_loop.c`, `src/menu/slot_picker.c` |
| `save_pair` | 8 | PS2 two-copy save on a simulated card whose power can be cut after any byte | `src/platform/ps2/save_pair.c` |
| `touch_layout` | 3 | Android picture + button geometry on many screen shapes | `src/platform/android/touch_layout.c` |
| `config` | 4 | `WACKI_*` display variables over `wacki.cfg` | `src/config.c` |
| `virtual_cursor` | 6 | Hand-over between mouse and keys / pad, screen edges, speed ramp | `src/platform/sdl/virtual_cursor.c` |
| `flic_stream` | 9 | AVI walk of the cutscene player on clips in memory: damaged sizes end the clip, absurd frame time falls back; pacing on a fake clock: late wakeups do not add up, a short stall is made up for, a long one moves the clock | `src/flic.c` |
| `viewer_vflic` | 5 | AVI demuxer of the Assets Explorer: damaged sizes, audio chunk past the end | `assets-explorer/src/vflic.c` |
| `viewer_assets` | 11 | Pictures of the Assets Explorer: background palette, light tables, frames on one canvas, sheets, masks; a bare WAV as a catalog | `assets-explorer/src/render.c`, `catalog.c` |
| `actor_walk` | 15 | Waypoint walks around a wall, frozen/held heroes, which walks a click cuts short, perspective scale | `src/actor/walker.c`, `src/scene/actor_walk.c` |
| `dialog_stack` | 8 | Op 0x52/0x53: speakers get their old look back, also with nested scripts and a room load | `src/text/dialog.c`, `src/vm/main.c` |
| `scene_input` | 4 | HandleSceneInput waits for running scripts and room loads | `src/scene/scene_input.c` |
| `walkbehind_masks` | 10 | Scenery masks hide sprites that stand behind them; op 0x50/0x51 | `src/actor/render.c`, `src/scene/mask_list.c` |
| `room_release` | 7 | Leaving a room frees its assets and entities once, the heroes stay; assets dropped by op 0x31 while still shown | `src/actor/release.c`, `src/actor/list.c` |
| `sprite_light` | 5 | Op 0x41 light on heroes and LIT sprites, seen through EntityRenderAll | `src/actor/render.c` |
| `options` | 8 | Solund and Grafika buttons: each flips its own settings byte and picture, settings survive a restart, sound changes when the window closes | `src/menu/options.c` |

### What's NOT covered

These sources are not linked into the test binary, because they need a
window, the real game data or the whole loop:

- **Game loop and stage flow** — `src/game.c`, `src/scene/play_loop.c`,
  `src/scene/frame_tick.c`, `src/scene/komnata_scene.c`,
  `src/scene/dispatch.c`. Tests replace `ProcessGameFrameTick`,
  `LoadStage`, `LoadKomnataScene` and `DispatchClickEvent` with stubs.
- **HUD and cursor painting** — `src/scene/hud_paint.c`, `src/hud/cursor.c`.
- **Title menu, chapter map** — `src/menu/main_menu.c`,
  `chapter_select.c`. The menu loop, the slot picker and the option
  screens are tested.
- **Platform layer** — window, input events, SDL audio device, PS2 and
  Android back-ends, except `save_host.c`, `file_host.c`,
  `virtual_cursor.c`, `save_pair.c` and `touch_layout.c`.

Linked, but only partly exercised: `RenderTextLineToBuffer` /
`MeasureTextLine` in `font.c` and the speech balloon in
`src/text/balloon.c`.

For end-to-end coverage of the above, use:

```
make test-asan                             # full suite under ASan + UBSan
make tools && ./tools/dta-validate.sh      # PKv2 byte-perfect (1782 files)
make debug && ./tools/smoke-runner.sh -b debug   # ASan/UBSan headless smoke
```

The last two need the original game data. `smoke-runner.sh` exits with 0
when all assertions passed, 1 when the binary is missing or an argument is
unknown, 2 when the game found no data or did not load the stages, and 3 on
a crash or a sanitizer finding.

## Framework reference

`tests/test.h` (~170 LOC, zero deps):

```c
#include "test.h"

TEST(name_of_test) {
    ASSERT_EQ(2 + 2, 4);
    ASSERT_TRUE(predicate);
    ASSERT_FALSE(predicate);
    ASSERT_STREQ(actual_str, expected_str);
    ASSERT_MEMEQ(actual_buf, expected_buf, size);
    ASSERT_NULL(ptr);
    ASSERT_NOT_NULL(ptr);
    ASSERT_NE(a, b);
}

SUITE(name_of_suite) {
    RUN_TEST(name_of_test);
    RUN_TEST(another_test);
}
```

Assertion failures call `longjmp` back to the runner. A single failing
assertion aborts ONLY that test; the rest of the suite (and all
remaining suites) still execute. Failure messages include file, line,
test name, expression, and actual vs expected values.

## Adding a new suite

1. Write `tests/test_<name>.c` with one or more `TEST(...)` blocks and
   a `SUITE(<name>) { RUN_TEST(...); }` at the bottom.
2. In `tests/test_main.c`:
   - Add `extern void run_suite_<name>(int *, int *);`
   - Add an entry to `kSuites[]`.
3. In `Makefile`:
   - Add `tests/test_<name>.c` to `TEST_SRCS`.
   - If the suite needs a new engine TU, add it to `TEST_ENGINE_SRCS`.
     If it calls SDL, extend `tests/sdl_stub/SDL.h` and
     `tests/test_engine_stubs.c`.
4. Run `make test`. New PASS lines appear.

## Why custom framework

C unit-test ecosystems are pretty inconsistent:

- **Unity** (ThrowTheSwitch) — solid, but vendor-ed ~2 KLOC and
  conventions that don't match this codebase's minimal-stdlib aesthetic.
- **cmocka** — system dependency (libcmocka); install-skew across hosts.
- **Criterion** — heavier still, requires its own runner / setup.
- **CMake + GoogleTest** — wrong stack (this is a plain Makefile +
  gnu99 codebase, no C++).

`tests/test.h` is about 170 lines, zero deps, survives `-Wpedantic` cleanly
under gnu11, and one whole-program TU per test file = predictable build.
For a codebase whose engine has zero external deps besides SDL2, the
tests should too.

## How tests handle engine globals

`TEST_ENGINE_SRCS` in the `Makefile` lists the production sources that go
into the test binary; they bring their own globals (`g_script_vars`,
`g_actor`, `g_save`, the inventory, …). `tests/embedded_wacki_pe_stub.c`
stands in for the embedded WACKI.EXE data, with no slices, so tests that
need PE data build a small PE file and load it with `PeLoaderInit`.

The symbols that live in unlinked sources come from two files:

- `tests/test_engine_stubs.c` — SDL functions, input state, stage and room
  globals (`g_cur_etap`, `g_cur_komnata`, `g_stats`, …) and stubs of
  `PlatformPresent`, `LoadStage`, `LoadKomnataScene`,
  `ProcessGameFrameTick`, `DispatchClickEvent`.
- `tests/fake_audio.c` — an audio device that plays nothing: a test pulls
  the samples itself.

Three suites include their source instead of linking it: `flic_stream` to
rename the hooks it calls, `viewer_vflic` and `viewer_assets` because the
explorer is not part of the engine.

### Test hooks

`tests/test_engine_stubs.h` lets a test steer the stubs, for example:

- `g_stub_process_frame_calls` — how many frame ticks a script pumped
- `g_stub_should_quit` — what `PlatformShouldQuit` returns
- `test_set_click_list(...)` — entities for `FindEntityByVerbId`

```c
TEST(op_14_wait_ms_breaks_on_should_quit) {
    reset_vm();                  /* zeroes g_script_vars + vm_stubs_reset() */
    g_stub_should_quit = 1;
    /* ... emit WAIT_MS and op 0x55 ... */
    RunScriptInterpreter(0, 0, (uint8_t *)prog);

    ASSERT_EQ(g_stub_process_frame_calls, 1);
}
```

Call `vm_stubs_reset()` first in every test that uses them. The `g_stub.*`
and `g_stub_last.*` fields in the same header are a leftover: the production
functions they used to replace are linked now, so nothing counts them.

## CI integration

Wired in `.github/workflows/build.yml`:

- A dedicated **`test` job** (ubuntu) runs `make test` then
  `make test-asan` (ASan + UBSan). It links the SDL + PE stubs, so it
  needs no SDL2 and no WACKI.EXE secret — which is why it's the one check
  that runs on fork PRs.
- The **build matrix** additionally runs `make test` on macOS, Linux and
  Windows as part of each artifact build, so the suite is exercised on
  all three host toolchains.
- A **boot-only smoke** (`tools/smoke-runner.sh --boot-only`) confirms
  the release binary starts cleanly.

`make test` / `make test-asan` exit non-zero on any failure.
