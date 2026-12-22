# Overnight run log (branch `fork`)

## Morning summary- **Done and verified:** English UI on `build/nand-clean` (language 1); regional title lookup
  (EUR `hbm`/system IDs); Xbox Guide mapped to HOME; universal setup script with dry-run;
  system bundles rebuilt (browser, eshop, miiverse pending at 03:00); all five unit tests pass.
- **Audited apps:** menu, mii, set, pcl, usersettings, activitylog, notif, safe, frd, dlmgr,
  eshop all launch and render (1008-3348 frames each). Wii U Chat traps at `0x021241B4`;
  the Internet Browser stops on an unknown-function call (`0616DA80`).
- **Still open:** the HOME button (`H`) does not open `hbm` - the denial comes from real
  coreinit, not the IM HLE stubs; `102-2402` boot dialog cannot be skipped (the Menu asserts on
  a "no configuration" AC result) but is dismissible; System Settings `/dev/usr_cfg` launch
  deferred.
- **Not attempted:** the custom "Test" tile (Phase 6) - time went to the above.

Started 2026-12-22. Working NAND: `build/nand-clean` (copy). Original dump
`~/.local/share/rpxrecomp/nand` is never modified.

## Assumptions
- No console hardware and no live Nintendo Network, so online-only paths are audited, not fixed.
- Per-title launches use `RECOMP_COLDBOOT_TITLE` with the same kernel path the Menu uses to launch
  titles; driving the Menu's touch UI to each icon is not repeatable enough to automate reliably.
  This is a documented proxy for "launched from the Menu", plus one real Menu round trip.
- Each test is bounded with `timeout -s KILL` and logs are polled, never slept on blindly.
- 25-minute timebox per bug; anything that stalls is recorded here and left.

## Timeline

- **Phase 1.3 (Xbox Guide → HOME):** added `SDL_GAMEPAD_BUTTON_GUIDE` alongside `MISC1` in the HOME
  mapping of `runtime/display_gamepad.h` (`translate()`). Keyboard `H` stays in
  `runtime/display_controls.h`. `display_test` rebuilt and passes. Desktop caveat: Steam/SteamOS and
  some desktops capture Guide for their own overlay, so the existing stick-click chord stays as the
  fallback.
- **Build environment caveat:** a full host rebuild in this shell needs
  `CPLUS_INCLUDE_PATH=/home/cypille/wiiu-work/vma` because `vk_mem_alloc.h` is not on the default
  include path outside the Nix dev shell. Not a repo change.
- **Phase 2.4 (rebuild browser/eshop/miiverse):** first attempt used the old bundle build's host
  target and failed on `vk_mem_alloc.h`; rerun in the background with the include path and fresh
  output directories, `timeout -s KILL 3600` each. `browser` and `eshop` finished (rc=0) after
  ~18 and ~16 minutes; `miiverse` still building at the time of writing.
- **Phase 1.1 (Quitter → Menu round trip):** a second full round trip on Mii Maker with the HOME
  bundle present: at frame ~756 `sMasterTitleSwitchedToExit` → `ROOT: Issuing reboot.` →
  `Root Invoking Recycle` → `ROOT IS STARTING MASTER TITLE`; frames continue to 89,096 with no
  stall or crash. The earlier verified round trip is in `ARCHITECTURE.md`.
- **Phase 4 (universal setup script):** wrote `scripts/setup-universal.sh`: detects titles by RPX
  name, prefers the revision matching the OS region suffix, distinguishes eShop/Miiverse wave.rpx
  by title-ID family with the 0xF00 region nibble masked, checks prerequisites, supports
  `--mode minimal|full` and `--dry-run`. Dry run passes for both modes: 4/4 and 15/15 detected.
- **Phase 3.7 (English UI):** `build/nand-clean/slc/proc/prefs/cafe.xml` language 2 → 1. Screenshot
  shows English UI and error dialog.
- **Phase 3.6 (skip 102-2402):** Option C tested (`ac_connect` returns `kResultNoConfig`) and the
  Menu asserts in `seadAssertCafe.cpp:23`; reverted. Dialog stays, is dismissible with A.
- **Phase 1.2 (HOME button):** IM HLE stubs are never called by recompiled-coreinit titles; the
  `CCC0FFEE` denial comes from real coreinit. No fix found inside the 25-minute box; details in
  `ARCHITECTURE.md`.
- **Phase 1.2 follow-up:** traced further: the denial is local to the title's coreinit (no IM
  requests from it), `__OSEnableHomeButtonMenuInternal` only ever logs FALSE, and forcing the real
  `OSEnableHomeButtonMenu(1)` export at press time still produced the denial. Experiment reverted;
  the six unit tests pass again.
- **Phase 5 (tests):** `process_test`, `kernel_test`, `threads_test`, `contexts_test` and
  `ucdb_test` all pass after the Guide mapping; `git diff --check` is clean.
- **Phase 2.5 (per-app launch audit, coldboot proxy):** each built bundle coldbooted as master on
  `build/nand-clean`'s sibling NAND copy for 60 s, `timeout -s KILL`, no fatal unless noted:

  | App | Title | Frames | Result |
  |---|---|---|---|
  | menu | 0005001010040200 | 2782 | ok |
  | mii | 000500101004A200 | 3348 | ok |
  | set | 0005001010047200 | 1327 | ok |
  | pcl | 0005001010048200 | 1604 | ok |
  | usersettings | 0005001010049200 | 3233 | ok |
  | activitylog | 000500101004C200 | 1596 | ok |
  | notif | 000500101004D200 | 1618 | ok |
  | safe | 000500101004E200 | 1008 | ok |
  | chat | 000500101005A200 | 1 | **trap at 0x021241B4** (`r3=0`), no frames |
  | frd | 000500301001520A | 1634 | ok |
  | dlmgr | 000500301001820A | 1671 | ok |
  | browser | 000500301001220A | 22 | **fatal: call to 0616DA80, which is not a known function** |
  | eshop | 000500301001420A | 2019 | ok |
  | miiverse | 000500301001620A | 1877 | ok |

  Every app logs the same missing IOSU/host devices (`/dev/network`, `/dev/nsec`, `/dev/fs`
  variants such as `wfs`/`isfs`, USB, etc.); they do not stop a launch. `chat` is the only
  priority-1-style crash, and Wii U Chat is documented as needing the Menu anyway.
- **Phase 6 (custom "Test" tile):** timeboxed investigation, not implemented.
  - A Menu tile is driven by an installed title (MCP title list, `meta/meta.xml` name, ticket in
    `slc/rights/ticket/apps`). Adding a new title means crafting a ticket and title metadata, not
    just copying a directory.
  - The requested dialog text needs either a Menu hook at the tile/launch code (deep RE of
    `men.rpx`) or patching the Health & Safety manual: `content/saferes/barista-safe.bfma` is a SARC
    of U8 `.arc` text sets (`EUR_en_textset.arc`, ...) and `content/message/pc/EU_English/recipe.msbt`
    holds the UI labels. Both are editable with a SARC/U8/ MSBT tool, which the repo does not have.
  - Stopped under the 25-minute anti-loop rule. Concrete next step: extract the SARC, patch the
    English text set, rename the tile in `meta.xml`, then drive the Menu by touch coordinates.
  - All six unit tests still pass; original NAND untouched.
- **Real Menu → App launch (set first):** five bounded runs driving the Wii U Menu with
  `RECOMP_PRESS`/`RECOMP_TAP` and screenshots. The GamePad app grid is reached (~frame 610),
  D-pad selection was verified to move (screenshots), but A presses and touch taps on System
  Settings produced no launch request in the kernel log (`SendAppSwitchRequest`/`process N for`
  never appear after the Menu starts). The boot network dialog and the auto power-down notice
  had to be dismissed first; `im_cfg.xml power_off_enable=0` did not stop the notice.
  Coldboot is the only launch path reproducible in automation; the user's Menu-click failure
  could not be reproduced from the log side. Next step: a manual run with
  `RECOMP_KERNEL_LOG=1` and the log around the click.
- **Menu → System Settings profiling:** `/tmp/menu-launch.log` (4.0 GB, 63M lines, from the
  interactive run) contains no System Settings launch: only the boot switches
  (`SendAppSwitchRequest` 6, 5, 1, 0), one `ROOT IS STARTING MASTER TITLE`, and an `ErrEula
  102-2402`. There is no `10047200`, no `sMasterTitleSwitchedToExit` and no second master start,
  so the working round trip the user saw is not in this log and its timing cannot be measured
  from it. No code change made; the six unit tests pass.
- **Menu → System Settings → Quit → Menu (real, timestamped):** verified from
  `build/menu-roundtrip.log`: prepare 12:54:40 → System Settings starts 12:54:46 (~6 s); Quit
  12:55:31 → Menu starts 12:55:34 (~3 s). No slow transition to optimize: the time is bundle
  load/process init. On return `102-2402` reappears ~19 s later (ErrEula created 12:55:35, error
  12:55:53).
- **Repeat-dialog auto-ack:** attempted (arm an A pulse when the Menu names its ErrEulaDraw
  thread after a return). It did not dismiss the dialog in a forced-flag coldboot test, so it was
  reverted. Six unit tests pass after the revert.
- **Repeat-dialog suppression (implemented):** `kernel::returning_from_title()` is set on root's
  recycle; `OSReport` arms a one-time A pulse when the Menu prints `ErrEula :ErrorCode`;
  `VPADRead` injects two short A pulses. Coldboot still shows the dialog (flag false); with the
  flag forced true the dialog was auto-dismissed and the plaza appeared at frame 420. The
  power-down notice is not an ErrEula error and is still not suppressed. Full round-trip
  re-verification needs an interactive Menu click (not automatable here). Six unit tests pass.
- **First-run setup wizard:** added `scripts/wiiw-setup.py` (zenity dialogs with a terminal
  fallback). It validates a dump, detects the region from the OS title ID, decrypts `fw.img` with
  `otp.bin[0x90]` when no fw body exists, copies the NAND once into the working directory (never
  writing the dump), runs `scripts/setup-universal.sh`, saves
  `~/.config/wiiw/config.json` and boots the Menu. Verified in dry run with a temporary
  XDG_CONFIG_HOME/XDG_DATA_HOME: first run (no config) enters the wizard; a saved config boots
  directly; `--setup` reopens it. Documented in README.md.
- **New-user smoke test (v0.1.0-alpha):** `git status`/`git ls-files` show no tracked build
  artifacts, logs, NAND or firmware files; `.gitignore` covers them. README Quick start updated.
  Isolated first-run under `build/fresh-test/{config,data}` (on /home, not tmpfs) built the four
  minimal bundles and saved the config, then failed to boot: the wizard assumed a host binary, and
  the runtime also needs `root` and `iosu` beside it. Fixed in `scripts/wiiw-setup.py`
  (`ensure_program`): it now builds the host with `runtime/host.mk` and the missing `root`/`iosu`
  bundles with `rpxrecomp` before booting. Re-ran with the saved config: direct boot worked
  (12,087 Latte frames in 240 s, killed by `timeout -s KILL`). `build/fresh-test/` removed.
  Original NAND was only read (copied), never written.
