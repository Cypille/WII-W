# WII W [NO PUBLIC RELEASE YET]

A Linux PC launcher based on the recompiled Wii U System Menu (`rpxrecomp`), aiming to bring the full Wii U interface, applets, and HOME overlay to desktop.

## Roadmap

- [x] First image from the Wii U recomp
- [x] First interactions with the system
- [ ] Pass the system configuration *(in progress — initial setup bypassed, currently debugging `ErrEula: client version 3.` / account screen)*
- [ ] Launch Wii U Menu
- [ ] Interact with the Wii U Menu
- [ ] Working applets (Mii Maker, System Apps...)
- [ ] Computer's app integration on the menu (Games, Apps...)
- [ ] Apps launch inside the Wii U menu, with original features like the HOME overlay
- [ ] Adapted system apps (Settings have an impact, Wi-Fi working...)
- [ ] Dedicated apps for WII W (Themes, Miiverse, Discord integration...)

## Current Progress 

The project is being built in clear milestones:

### Milestone 1 — Displayed & Navigable Menu *(in progress)*
- [x] Booting the recompiled binary and initializing GX2 / Vulkan
- [x] Rendering initial frames (TV & DRC)
- [x] Fixed inverted `ACP` response vector & missing `app_type` offset (`+0x44` in `hle_mcp.cpp`)
- [x] Bypassed initial setup (`cafe.initial_launch = 2`, `eula_agree = 1`)
- [x] Implemented `MCP_GetOverlayAppInfo` (fixed error `157-9999`)
- [x] Fixed HOME button crash (`/dev/im`) and `GX2` per-core null-pointer crash (`SYS ProcUI Core 1`)
- [x] Basic Xbox controller input (`RECOMP_STICKS` / `RECOMP_PRESS`)
- [ ] Pass the account screen / resolve `ErrEula: client version 3.` (`seadAssertCafe.cpp:23`)
- [ ] Reach and interact with the main Wii U Menu grid

### Milestone 2 — Applets & Multi-Title *(in progress)*
- [x] Mii Maker (`00050010-1004a200`) boots as a standalone bundle
- [ ] Wire up `sysapp` / `MCP` / `iosu::launch_title` to launch applets from the menu
- [ ] Full support for system applets (Mii Maker, System Settings...)

### Milestone 3 — PC / Steam Integration *(planned)*
- [ ] Replace menu tiles with PC games and applications (custom icons and metadata)
- [ ] Reliable game launching (Steam, native executables) and clean return-to-menu flow

### Milestone 4 — The "2026" Polish *(planned)*
- [ ] Fast startup without obsolete services
- [ ] Clean Linux integration (HOME button overlay, session management)
- [ ] Dedicated WII W apps & features (Themes, Miiverse, Discord integration...)

### Completed
- **Stage B (ACP boot crash):** Fixed missing `app_type` (`0x9000002f`) at MCP title-info offset `+0x44` in `runtime/hle_mcp.cpp` (`e2ed35c`).
- **Stage C & D (Stability & Input):** Menu renders TV/DRC frames; Xbox stick/button inputs mapped via `RECOMP_STICKS` / `RECOMP_PRESS`.
- **Stage E (Setup Bypass & Overlay):**
  - Fixed `cafe.initial_launch` logic (`2` = setup complete, `eula_agree = 1`).
  - Implemented `MCP_GetOverlayAppInfo` in `runtime/hle_mcp.cpp` (resolved error `157-9999`, `c99ce13`).
  - Updated ACT stub (`5a4c154`) and fixed HOME button crash.
- **GX2 Per-Core Init:** Added per-core GX2 driver struct initialization in `runtime/gx2.cpp` to resolve the `write to guest address 00000000` crash on `SYS ProcUI Core 1`.
- **Mii Maker (`00050010-1004a200`):** Verified booting as a standalone bundle; `launch_title` path documented in `FORK-NOTES.md`.

### Current Blockers
- Menu stays on the **"Ajouter un utilisateur"** screen despite injected ACT / `FFL_ODB.dat` data.
- `ErrEula: client version 3.` (`seadAssertCafe.cpp:23`) triggered after the GX2 fix.
- Full multi-title / applet foreground switching (`ProcUI` / `sysapp` / `MCP`) not yet wired up.
