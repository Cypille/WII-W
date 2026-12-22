<div align="center">

# Wii W

**A Linux runtime and guided setup workflow for running the Wii U system environment from your own console dump.**

![Status](https://img.shields.io/badge/status-alpha%200.8-orange)
![Platform](https://img.shields.io/badge/platform-Linux%20x86__64-blue)
![License](https://img.shields.io/badge/license-GPL--2.0--or--later-green)

</div>

> **Disclaimer:** This repository contains **no Nintendo files, firmware, keys, or NAND dumps**. You must provide your own console dump to use Wii W.

---

## Overview

**Wii W** builds on top of `rpxrecomp` to provide a complete, guided Linux experience for running the Wii U Menu and system applications locally using your own NAND dump.

## What's Working (Alpha 0.8)

* **Guided first-run setup (`scripts/wiiw-setup.py`)**
  * Uses `zenity` dialogs when available, with a `--cli` terminal fallback.
  * Automatically detects your console region from the OS title ID, validates found/missing titles, `fw.img`, and `otp.bin`.
  * Safely copies your NAND into `~/.local/share/wiiw/nand` (your original dump is only read, never modified) and saves settings to `~/.config/wiiw/config.json`.
  * Subsequent launches skip the wizard and boot straight into the Wii U Menu (use `--setup` to reopen it anytime).
* **Universal backend setup (`scripts/setup-universal.sh`)**
  * Region-agnostic title detection by RPX name.
  * Supports `minimal` (Menu, System Settings, Mii Maker) and `full` (all 12 working system apps) modes.
* **Full `Menu → System Settings → Quit (B) → Menu` round-trip**
  * Verified on Linux (~6 s launch, ~3 s return).
* **Repeat `102-2402` dialog suppression on return**
  * Initial coldboot keeps standard boot dialogs intact; returning from a title to the Menu automatically dismisses the `102-2402` ErrEula dialog.
* **12 / 14 system apps booting**
  * Working: `menu`, `mii`, `set`, `pci`, `usersettings`, `activitylog`, `notif`, `safe`, `frd`, `dlmgr`, `eshop`, `milverse`.

## Quick Start

1. **Clone the repository**
   ```bash
   git clone [https://github.com/Cypille/WII-W.git](https://github.com/Cypille/WII-W.git)
   cd WII-W

## Project Roadmap & Progress

### Completed
- [x] Base runtime setup & PowerPC-to-C recompilation via `rpxrecomp`
- [x] Region-agnostic title detection and universal setup script (`scripts/setup-universal.sh`)
- [x] Guided first-run wizard (`scripts/wiiw-setup.py`) with `zenity` GUI and `--cli` fallback
- [x] Safe NAND copy to `~/.local/share/wiiw/nand` (read-only on original dump)
- [x] Full `Menu → System Settings → Quit (B) → Menu` round-trip
- [x] Automatic dismissal of repeat `102-2402` ErrEula dialog on return to Menu
- [x] 12 / 14 system apps booting
- [x] First public pre-release (**Alpha 0.8**)

### Next Steps
- [ ] Boot the remaining 2 / 14 system apps
- [ ] Improve performance, compatibility, and stability across setups
- [ ] Add more configuration options to the setup wizard
- [ ] Package prebuilt binaries / easier Linux distribution
