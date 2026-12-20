# WII W

> **A modern Wii U experience, running natively on Linux.**  
> Static recompilation of the original Wii U System Menu using `rpxrecomp`, adapted to act as a PC/Steam game and application launcher.

![Status](https://img.shields.io/badge/Status-Work%20in%20Progress-orange)
![Platform](https://img.shields.io/badge/Platform-Linux%20(Vulkan)-blue)
![License](https://img.shields.io/badge/License-MIT-green)

## What is that

This project aims to run the **actual Wii U System Menu natively on Linux** (rendered via Vulkan), not through a traditional emulator like Cemu, but through static recompilation (`rpxrecomp`).

The goal is to capture the charm, animations, and feel of 2010s Nintendo hardware while replacing the console's backend with a modern bridge capable of launching Steam games, native Linux apps, and emulators—powered by modern PC hardware, and maybe even to create an entire DE based on it! (but hey, one thing at a time lol)

## Current Progress

The project is being built in clear milestones:

- **Milestone 1 — Displayed & Navigable Menu** *(in progress)*
  - [x] Booting the recompiled binary and initializing GX2 / Vulkan
  - [x] Rendering initial frames
  - [x] Fixed inverted `ACP` response vector
  - [ ] Unblock `ACP` polling (`0x12d` / `0x12e`)
  - [ ] Implement the minimal required subset of system services (`ACP`, `ACT`, `MCP`, `nn_save`, `sysapp`)
  - [ ] Full controller navigation support
- **Milestone 2 — PC / Steam Integration** *(planned)*
  - [ ] Replace menu tiles with PC games and applications (custom icons and metadata)
  - [ ] Reliable game launching (Steam, native executables) and clean return-to-menu flow
- **Milestone 3 — The "2026" Polish** *(planned)*
  - [ ] Fast startup without obsolete services (eShop, Miiverse, etc.)
  - [ ] Clean Linux integration (HOME button overlay, session management)

## Prerequisites

To build and run this project, you will need:
- A **Linux** system with a **Vulkan**-compatible GPU
- **`rpxrecomp`** and its build dependencies
- **Your own Wii U system files**, legally dumped from your console (see the disclaimer below)

## ⚖️ Legal Disclaimer

This repository **does not contain any proprietary Nintendo files**: no `.rpx` binaries, no encryption keys, no NAND dumps, and no graphical or audio assets.

To use this project, you must supply the files extracted from your **own Wii U console**. This project is developed purely for preservation, technical research, and nostalgia, and is not affiliated with or endorsed by Nintendo.

## Installation & Usage *(WIP)*

```bash
git clone [https://github.com/Cypille/WII-W.git](https://github.com/Cypille/WII-W.git)
cd WII-W
# Place your Wii U dumps in ./nand/ (ignored by Git)
# Build instructions coming soon...
```
