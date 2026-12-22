# Architecture notes for agents

Short, factual notes for working on rpxrecomp. The full design is in
[docs/architecture.md](docs/architecture.md), [docs/system.md](docs/system.md) and
[docs/threading.md](docs/threading.md). Repo rules are in [AGENTS.md](AGENTS.md) and
[CONTRIBUTING.md](CONTRIBUTING.md).

## 1. Build and test

Run everything from the repo root.

**Host program (`build/recomp/host/cafe`)**

```sh
make -f runtime/host.mk HOST=$PWD/build/recomp/host -j$(nproc)
```

The `host` target also runs the Qt CMake step. If you copy a host directory elsewhere, delete its
copied `qt/` directory first, or CMake refuses the cache ("binaries being created in the wrong
place").

**Mii Maker bundle**

```sh
cd build/recomp/bundles/mii-maker/build && make ../ffl_app.so
```

**IOSU bundle (`build/recomp/iosu/iosu.so`)**

The input is the decrypted `fw.img` body. `fw.img` is an Ancast image: the first
0x200 bytes are its header, and the payload is AES-128-CBC encrypted. The Starbuck
Ancast key is the 16 bytes at `otp.bin[0x90]` (the Wii U common key is at
`otp.bin[0xE0]`). Decrypt with an all-zero IV and drop the 0x200-byte header: the
big-endian ARM ELF then starts at 0x604 of the body. Only the first 16 payload
bytes are wrong with a zero IV, and the ELF is far past them.

```sh
cd /home/cypille/wiiu-work
tail -c +513 rpxrecomp/build/dumps/console/system/title/00050010/1000400a/code/fw.img |
  openssl enc -d -aes-128-cbc -K $(xxd -p -s 0x90 -l 16 slc-work/otp.bin) \
    -iv 00000000000000000000000000000000 -nopad > rpxrecomp/build/dumps/fw/fw-body.bin
cd rpxrecomp
target/release/rpxrecomp iosu build/dumps/fw/fw-body.bin -o build/recomp/iosu
```

`build/dumps/fw/fw-body.bin` is local input, not a repo file.

**HOME Menu bundle (`hbm`)**

The kernel asks for the HOME Menu by its USA ID (`000500301001010A`); the EUR
dump is `00050030/1001020a`. The regional lookup below finds it.

```sh
target/release/rpxrecomp build/dumps/console/storage_mlc01/sys/title/00050030/1001020a \
  -o build/recomp/bundles/hbm --nand --coreinit all --gx2 real --slot hbm \
  --system-libs build/dumps/console/system/title/00050010/1000400a/code
```

**Universal setup script**

`scripts/setup-universal.sh` builds the system bundles by RPX name, so it works for any region.
It detects the title directories in the dump, prefers the revision matching the OS title's region
suffix, and tells eShop and Miiverse apart by their title-ID family (the `0xF00` region nibble
masked). `--mode minimal` builds Menu, HOME Menu, Mii Maker and Settings; the default `full` mode
adds the other system titles. `--dry-run` only prints the commands.

```sh
scripts/setup-universal.sh --mode minimal --dry-run
scripts/setup-universal.sh --mode full
```

**Unit tests** (each one compiles the runtime `.cpp` files it needs)

```sh
make -C tests -j$(nproc) ../build/recomp/tests/process_test ../build/recomp/tests/kernel_test \
    ../build/recomp/tests/threads_test ../build/recomp/tests/contexts_test
for t in process_test kernel_test threads_test contexts_test; do build/recomp/tests/$t; done
```

`make test-core` at the root runs the core checks (see CONTRIBUTING.md).

**Running a title**

Common environment for a run:

| Variable | Use |
|---|---|
| `SDL_VIDEODRIVER=offscreen` | No window. |
| `RECOMP_FRAME_CLOCK=1` | Frame-locked guest clock, so runs are repeatable. |
| `RECOMP_BUNDLES=<dir>` | Directory of bundles (`menu`, `mii-maker`, ...). |
| `RECOMP_COLDBOOT_TITLE=000500101004A200` | System mode: root starts Mii Maker as the master title. |
| `RECOMP_TAP='x,y,frame;...'` | Touch on the GamePad (854x480 coordinates) at renderer frame `frame`, held 8 frames. |
| `RECOMP_PRESS=mask,frame;...` | Button press at a renderer frame. |
| `RECOMP_GX2_SHOT=f1,f2,...` + `RECOMP_SHOT_DIR=<dir>` | Writes `shot_<f>_tv.png` and `shot_<f>_drc.png`. |
| `RECOMP_NAND=<dir>` | Use another NAND. See below. |
| `RECOMP_KERNEL_LOG=1` | Logs kernel decisions and every syscall. Very large in system mode (tens of MB per minute). Filter it (below). |

Example system round trip:

```sh
env SDL_VIDEODRIVER=offscreen RECOMP_FRAME_CLOCK=1 RECOMP_BUNDLES=/tmp/opencode/bundles \
    RECOMP_COLDBOOT_TITLE=000500101004A200 RECOMP_TAP='75,440,700' \
    build/recomp/host/cafe > /tmp/opencode/run.log 2>&1
```

Standalone Mii Maker (no root, no HOME Menu, faster to reach a frame):

```sh
build/recomp/host/cafe build/recomp/bundles/mii-maker/ffl_app.so
```

**NAND lock.** The NAND takes an exclusive lock (`runtime/nand.cpp`). A second run on the same
NAND fails with `fatal [host]: NAND ... in use by another process`. Before a run, check with
`pgrep -x cafe` and read `/proc/<pid>/exe`. Do not kill a `cafe` process you did not start. For a
parallel run, copy the NAND (about 900 MB at `~/.local/share/rpxrecomp/nand`) and point
`RECOMP_NAND` at the copy. Copying is safer than hard links, which would write through to the
real NAND.

**Polling logs.** Do not use long blind sleeps. Poll a bounded loop for the keyword you need:

```sh
for i in $(seq 1 58); do grep -aq "GX2: Shutdown" run.log && break; sleep 10; done
grep -anE "ROOT IS STARTING|Release Foreground|Received Acquire|GX2: Shutdown" run.log | tail
```

When a pipe feeds `grep`, use `grep --line-buffered` or the file stays empty until the buffer fills.

**Filtering the kernel log.** `RECOMP_KERNEL_LOG=1 ... 2>&1 | grep --line-buffered -av "sc 600("`
drops the repeated poll calls and keeps the rest (rendezvous, switch, stand-in and post lines).

**Stopping a run.**
- SIGTERM is handled by SDL as a window quit. That calls `request_power_off` (`runtime/threads.cpp`),
  which makes the title exit through ProcUI and prints `GX2: Shutdown.`. This is not Quitter. Do not
  read it as the title's own exit.
- To bound a run by time, use `timeout -s KILL` (no cleanup, but no fake exit either).
- To see what is stuck, send `kill -QUIT <pid>`. The process keeps running, and the runtime writes
  host call stacks and guest thread states to `build/run-output/recomp-dump-*.txt`.
- `gdb -p` fails here: `ptrace_scope=1` (Yama) blocks attaching to a running process. Use the dump.

**Executable paths.** `cafe` finds the root bundle at `<exe dir>/../root`. A binary copied outside
`build/recomp/host` needs a symlink `root` (and `iosu`) next to it.

**Harmless messages.** `no IOSU bundle at build/recomp/iosu/iosu.so` and `no device for path
"/dev/im"` appear when IOSU is not built. Nothing else depends on them here.

**Speed.** On this machine a system round trip runs at about 2 to 3 fps. Reaching frame 650 takes
10 to 20 minutes. Standalone Mii Maker reaches the same point in under 10 minutes.

## 2. System-mode lifecycle

Source: `runtime/kernel.cpp` (kernel and switching), `runtime/coreinit_proc.cpp` (ProcUI driver
dispatch), `runtime/threads.cpp` (guest threads, exit), `runtime/hle_coreinit.cpp` (rendezvous).

**Processes and UPIDs** (`runtime/kernel.h`)

| UPID | Process | Notes |
|---|---|---|
| 1 | root | Starts the HOME Menu and the master title. Never exits. |
| 2 | Wii U Menu (`0005001010040xxx`) | Master title. |
| 5 | HOME Menu (`000500301001010A`) | Resident. Its bundle `hbm` is built from the EUR dump `00050030/1001020a`. |
| 3, 4, 7 to 12 | Applets (`kApplets`) | Overlay slot; one at a time. |
| 15 | Games and other system titles (e.g. Mii Maker `000500101004A200`) | Master title. |

Switch targets: `kTargetMaster` 0, `kTargetRoot` 1, `kTargetMenu` 2, `kTargetHomeMenu` 5,
`kTargetErrorDisplay` 6.

**Foreground switch.** A title calls `OSSendAppSwitchRequest`, which reaches `request_switch`:

1. The kernel posts a release to the current foreground. On the console each of the three cores
   calls `OSReleaseForeground` (syscall `0x28`).
2. After all three cores release, `complete_release` runs `take_copy_data` on the outgoing title,
   then `give_foreground` to the acquirer.
3. `give_foreground` posts an acquire message to the acquirer. Its ProcUI handler runs the driver
   acquire callbacks (GX2, AX, ...), then the host drivers.
4. The acquire handler reports done with syscall `0x6A` (`AcquireDone`). That completes the switch
   for a kernel-aware title. The requester reads the result with `0x61`. Host-coreinit titles are
   completed immediately in `give_foreground`.

**Master title and root.** `prepare` (kernel.cpp) records the next title and asks the master to
exit (`kExit`). Root asked for a recycle (`0x73`, `sc_recycle`). Once the master is gone, the
kernel sends root `kRecycle`, and root starts the prepared title. Root prints
`ROOT IS STARTING MASTER TITLE` at that point.

**Title exit.** `exit_process()` (kernel.cpp):
- A title that exits while it owns the foreground hands the foreground to root (acquire, no
  shutdown release), unless an applet or switch target is pending.
- A background master exit calls `request_switch(root, shutdown=true)`, so the foreground goes
  through a shutdown release.
- Root then starts the default title (`docs/system.md`, "Returning to the Menu").

**Stand-in.** A target with no program (no bundle, or HOME `hbm` not built) normally has
`to == nullptr`. `request_switch` goes ahead with the title ID, so `complete_release` gives the
foreground back to the requester (`Switch::acquirer()` is `from` when `to` is null). The requester
gets release and acquire on its own process, and `AcquireDone` completes the switch. `kernel_test`
checks that result ordering, so do not finish the switch earlier.

Exception: a non-root requester switching to HOME with no HOME process routes to root instead
(`request_switch`). The requester releases on all cores, then root acquires and starts the
Menu/default title. This avoids handing the foreground back to a process that has already left its
frame loop and is waiting for ProcUI to exit. The requester also gets `kExit` when its release
completes (`Switch::exit_from`), which is the message its deferred-EXIT ProcUI handler needs to
leave `ProcUIProcessMessages`. Root's own HOME request still uses the stand-in.

**Error display.** The same stand-in path, with target 6.

**ProcUI (`runtime/coreinit_proc.cpp`).** `system_message_received` handles the system queue:
acquire runs `run_drivers(kOnAcquiredForeground)`, then `kernel::run_host_drivers(true)`.
`run_drivers` runs each registered OSDriver callback in registration order.

**GX2.** Each core has its own command and gather pipe. Release tears down all three; acquire must
re-initialize them. The acquire callback runs on the main core (`kMainCore` = 1) so that the core
used by ProcUI and FFL has its pipe.

**AX (`runtime/audio.cpp`).** Streams are SDL3 audio streams. Exit calls `audio_close_stream()`,
which releases `ax.stream_lock` before `SDL_DestroyAudioStream()` (the audio thread and the pause
hook take the same lock).

**Copy data.** Region 7 of the foreground bucket. The byte count is the 4-byte word at
`kBucketBase + kBucketFreeAreaSize` (`coreinit_proc.cpp` `kCopyDataSize`), and the data follows at
`+4`. It moves between titles with `take_copy_data`/`give_copy_data` (kernel.cpp). The heap header
at the bucket start stays with the incoming title.

**Rendezvous.** `OSWaitRendezvous` and `OSInitRendezvous` are host HLE (`runtime/hle_coreinit.cpp`).
Each core sets its own mark and waits until every core in the mask has set theirs.

## 3. Fixed bugs

| Bug | Fix | Files |
|---|---|---|
| Copy data handoff dropped the byte count. `kernel_test` line 393 failed. | Take and give copy data from `kBucketBase + kBucketFreeAreaSize`, 4 MiB limit. The byte count is included. | `runtime/kernel.cpp` (`take_copy_data`, `give_copy_data`) |
| Write through NULL in GX2 `fn_02E08838` on Quitter. Acquire re-initialized only the core it ran on. | `run_drivers` runs the GX2 acquire callback on `kMainCore` (`in_gx2` checks the callback address). | `runtime/coreinit_proc.cpp` |
| Audio teardown could deadlock: `SDL_DestroyAudioStream` waits for the SDL callback while the lock is held. | Release `ax.stream_lock` before destroying the stream. | `runtime/audio.cpp` (`audio_close_stream`) |
| `in_gx2` used `module_by_name`, which the test build did not link. | Scan `bundle.modules` directly. | `runtime/coreinit_proc.cpp` |
| A title asking for HOME with no `hbm` bundle got the foreground back. Main left its frame loop, waited for ProcUI's EXIT status and never drew again. | When a non-root process requests HOME and no HOME process exists, route the switch to root and post EXIT to the requester when its release completes. Root starts the Menu/default title. Root's own HOME request keeps the stand-in. | `runtime/kernel.cpp` (`request_switch`, `complete_release`) |
| The UCDB parser rejected console-written XML such as `length="16"/>` and irregular whitespace, so `default_title()` returned 0 and root could not launch a Menu to return to. | Accept arbitrary whitespace in start tags and both `/>` and ` />`; preserve compact self-closing form on write. | `runtime/ucdb.cpp`, `runtime/ucdb.h`, `tests/ucdb_test.cpp` |
| The kernel asked for USA system title IDs (`...1001010A` for HOME), while an EUR NAND has `...1001020A`. HOME never loaded, and MCP was asked for a title the NAND does not have (`MCP refuses to launch ...: -6`). | `find_title` matches a system title's regional variant when the exact ID is not loaded and the match is unique (region nibble 0xF00). `create_resident` uses the loaded bundle's ID for MCP. | `runtime/core.cpp`, `runtime/kernel.cpp` |
| The Xbox Guide button did nothing; only `MISC1` was mapped to HOME. | Map `SDL_GAMEPAD_BUTTON_GUIDE` to `kHome` too. Keyboard `H` stays mapped in `display_controls.h`. Steam/SteamOS may capture Guide for its overlay; the stick-click chord remains the fallback. | `runtime/display_gamepad.h` |

Still uncommitted. Changes live on branch `fork`, and the working tree is not clean.

## 4. Current status and next step

**Passing:** `kernel_test`, `process_test`, `threads_test`, `contexts_test`, `ucdb_test`.
`kernel_test` covers both stand-in ordering for root's HOME request and the no-HOME-bundle fallback
for a non-root requester (root acquire plus EXIT to the requester).

**Observed (standalone):** Mii Maker presents 737 frames, then its frame loop exits (`fn_0218AB78`
leaves through `0x0218ADEC`, see below) and its main thread enters the ProcUI wait `fn_0218C4A4`.
It requests `target 5` (HOME). HOME has no bundle here, so the stand-in returned the foreground to
Mii Maker. The acquire was delivered; the three ProcUI cores finished their rendezvous and then
blocked on event `0x101A09EC`. The main thread kept polling `ProcUIProcessMessages`, got status `0`,
and no frames were presented again. The kernel log shows `post FACEBACC` then `post FACEF000` to
process 15.

**Fix:** route a non-root HOME request with no HOME process to root (`request_switch`), and post EXIT
to the requester when its release completes (`complete_release`). The standalone bundle has no root,
so the old stand-in path stays there. In system mode the requester now retrieves that EXIT from its
system queue and leaves `ProcUIProcessMessages`; root acquires, reboots, prepares the Menu title and
starts it.

**ProcUI state machine (measured, standalone trace).** Addresses are guest, in the `proc_ui`
module (`build/recomp/bundles/mii-maker/build/code_099.c`):

- State word `0x101A0974`: `0` = foreground, `1` = released, `6` = exit. Written by the
  message handlers, not by the per-core loops.
- Per-core thread `fn_028003F0` (one per core, names `{SYS ProcUI Core N}`) loops on
  `OSWaitEvent(0x101A09EC)` at `0x02800418`. Each wake re-checks the state and goes straight back to
  the wait when the state is `0`. Nothing in the loop does the acquire work.
- Acquire is handled on the main thread (core 1, `ProcUIProcessMessages` = `fn_028013B4`). The
  `state = 0` branch at `0x02801024` does: reset `0x101A0A34`, signal `0x101A09EC`, wait
  `0x101A0A34` (core 0 acks it from `0x0280061C`), signal `0x101A09C8`, return. This is the only
  `09EC` signal after the acquire.
- The rendezvous calls `OSWaitRendezvous`/`OSInitRendezvous` (host HLE, mask `7`) happen before
  this branch, and all three cores pass them.

**App frame and wait loops.** The real frame loop is `fn_0218AB78` (`code_023.c`). It calls
`fn_0218A8C8` each pass; that draws and presents through `fn_0218A578`. Temporary instrumentation
showed 737 calls to `fn_0204DEA4` (GX2 swap), all with return address `0x0218A710`. The frame loop
then left through `0x0218ADEC`, and only after that did the release message arrive. The main thread
continued into `fn_0218C4A4`, a loop that calls `ProcUIProcessMessages` (`imp_305`) and
`OSSleepTicks`; it stayed there after the acquire. Its status handling is in `fn_0218C3D8`:

- `0`: in foreground, no action.
- `2`: release. Calls `ProcUIDrawDoneRelease` (`imp_302`) and returns.
- `3`: exit. Sets the byte at `obj+0x10`, which ends the loop.

After the acquire, `ProcUIProcessMessages` returned `0` (about 470 calls a second, 284,000 in 10
minutes), and no GX2 work happened. That is expected: `ProcUIInForeground` (`imp_303`, guest
`fn_02800224`) reads `0x101A0440`, and the acquire branch writes `1` there at `0x02801054`. The
status `0` is correct. The app had already left its frame loop, so returning its foreground was the
problem.

**`AcquireDone` (`0x6A`).** The recompiler emits `sc` (opcode 17) as
`ppc_syscall(c, <instruction address>)` (`src/ppc.rs`), and the runtime reads the call number from
`(r0 >> 8) & 0xFF` (`runtime/kernel.cpp`, `syscall`). `0x6A` therefore needs `r0 == 0x6A00`. The
Mii Maker bundle contains only four `ppc_syscall` sites (`code_107.c`): gather-pipe calls with
`r0 = 0x13/0x14/0x15/0x17`. None is `0x6A`, and the bundle has no `CoreinitEntry` link; its
coreinit is host HLE. So the stale `0x0201DD24` comment is unrelated to this standalone bundle, and
`AcquireDone` is not the missing event. Host-coreinit titles finish the switch in
`give_foreground` (`kernel.cpp`, `!p.kernel_aware || starting`).

**Verified system round trip.** With `RECOMP_BUNDLES=/tmp/opencode/bundles`,
`RECOMP_COLDBOOT_TITLE=000500101004A200` and `RECOMP_TAP='75,440,700'`, the Quitter/HOME tap now
produces this sequence: `post FACEBACC` to the master, `EXIT message retrieved from system queue`,
`process 15 exits`, `post FACEF000 to process 1` (root acquire), `ROOT: Issuing reboot.`, root
prepares `0005001010040200`, `ROOT IS STARTING MASTER TITLE`, then `process 2` starts. `Latte frame`
statistics resume immediately (63 frames in the first check; frames 792 onward show the Menu's
larger draw counts). `RECOMP_GX2_SHOT=800` captured both outputs: a 1280x720 TV PNG and an 854x480
GamePad PNG, both non-uniform (5983 and 21938 distinct colors respectively). This completes the
Quitter/HOME → root → Menu path.

**Menu → System Settings → Quit → Menu (measured).** From the timestamped
`build/menu-roundtrip.log`: at 12:54:40 the Menu prepares `0005001010047200`, 12:54:41
`sMasterTitleSwitchedToExit` and root reboots, 12:54:45 process 15 for System Settings,
12:54:46 `ROOT IS STARTING MASTER TITLE`. Quit at 12:55:31 switches process 15 to HOME
(target 5), 12:55:32 the master switches to exit, 12:55:34 process 2 and the Menu start again.
So a launch takes about 6 s and the return about 3 s; the bulk is bundle load and process init,
not a sleep or a ProcUI wait. On return the Menu creates ErrEula again at 12:55:35 and shows
`102-2402` at 12:55:53 (about 19 s later), so the dialog repeats after every return.

**Auto-acknowledging the return dialogs.** The exact in-log signal for the dialog is the guest
print `ErrEula :ErrorCode = <code>`, which reaches the runtime through the `OSReport` HLE. The
kernel sets `returning_from_title()` when root recycles the master, and `OSReport` arms a
one-time A pulse only for the Menu process after a return. `VPADRead` injects two short A pulses
(focus, then activate). Verified both ways: on coldboot `returning` is false and the `102-2402`
dialog still appears; with the flag forced true the dialog was dismissed with no input and the
plaza appeared. The auto power-down notice is not an ErrEula error and is not covered yet.

**UCDB fix.** Console `system.xml` uses `/>` and irregular whitespace. The old parser rejected
`length="16"/>` at offset 1316, so `default_title()` returned 0 and root could not launch a Menu
after the return. The parser now accepts those files and round-trips their exact text; the real-file
check parses 43 files / 722 items. The remaining `syshax` text failure is pre-existing (its root is
`<system>`, not `<syshax>`).

**IOSU and HOME Menu bundles.** Built this session (commands in section 1).

- `iosu.so` from the decrypted `fw.img` body starts MCP, FPD, ACP and AUXIL. The log shows
  `iosu: MCP registers /dev/mcp`, `iosu: AUXIL registers /dev/im` and `/dev/usr_cfg`, and no
  `no device for path "/dev/im"`.
- `hbm.so` loads. At boot root starts the HOME Menu as process 5
  (`process 5 for 000500301001020A`), it acquires, draws, and hands the foreground back to root,
  which prints `ROOT IS STARTING MASTER TITLE` and starts the master. That matches
  `docs/system.md`: "Root draws its splash, starts the error display and the HOME Menu, then waits
  for the master title."
- With IOSU, System Settings (`0005001010047200`) boots to its UI (230 Latte frames, no OSPanic)
  and Parental Controls (`0005001010048200`) boots too (88 frames). Before, every system app
  except Menu and Mii Maker panicked on the missing `/dev/mcp`.
**System app launches (with `iosu.so`).** Each built system bundle, coldbooted as the master title for
60 s on a NAND copy, reaches its UI without a fatal: Menu 2782 frames, Mii Maker 3348, System
Settings 1327, Parental Controls 1604, User Settings 3233, Daily Log 1596, Notifications 1618,
Health and Safety 1008, Friend List 1634, Download Management 1671. Wii U Chat traps at
`0x021241B4` after one frame, and the Internet Browser stops after 22 frames with
`call to 0616DA80, which is not a known function` (a recompiler gap, not an online dependency).
The eShop bundle runs 2019 frames and Miiverse 1877. The same harmless missing devices
(`/dev/network`, `/dev/nsec`, `/dev/wfs`, USB, ...) appear in every run.

**Second Quitter/HOME round trip.** Re-ran Mii Maker (`RECOMP_COLDBOOT_TITLE=000500101004A200`)
with `RECOMP_TAP='75,440,700'` and the HOME bundle present. At frame ~756 the log shows
`sMasterTitleSwitchedToExit`, `ROOT: Issuing reboot.`, `---Root Invoking Recycle---` and another
`ROOT IS STARTING MASTER TITLE`, and frame statistics continue to 89,096 frames until the
timeout. No stall, no crash.

- **H does not open the HOME Menu yet.** `VPADRead` reports the HOME bit and
  `press_home_button` sends state 3 to `/dev/im`; AUXIL answers the ioctlv with result 0. The
  title's coreinit then posts ProcUI message `CCC0FFEE` ("Home Button Denied") and never calls
  `OSSendAppSwitchRequest`, so no switch to process 5 happens.
  - The denial is local to the title's coreinit. No `/dev/im` request comes from coreinit in the
    kernel log; the only IM traffic is the runtime's pad driver.
  - `IM_GetEventNotify` is not imported by these bundles, and `IM_SetDeviceState[Ex]` HLE stubs
    are never called, so implementing them cannot change the result.
  - `__OSEnableHomeButtonMenuInternal` prints `changing to FALSE` for root, HOME Menu and System
    Settings, and never `changing to TRUE`, in any run.
  - Forcing a call to the real `OSEnableHomeButtonMenu(1)` export (`0x0451E194` in the EUR
    System Settings bundle) from the pad path at press time did not open HOME; the denial still
    followed. So the enable flag alone is not the gate, or coreinit refuses the change in that
    state. Experiment reverted.

**Ruled out:**
- Core switch in `run_drivers`: the stall is the same with it disabled.
- Finishing the switch at stand-in return: it breaks the `kernel_test` ordering check, so it was
  reverted.
- Guest `AcquireDone` (`0x6A`): Mii Maker has no such guest syscall site; host-coreinit titles finish
  the switch in `give_foreground`.

Method that worked: add a temporary `fprintf` to a copy of a generated `code_*.c`, rebuild with
`make ../ffl_app.so` (about 10 seconds), and run the standalone `ffl_app.so` with the rebuilt
runtime. Restore the generated file afterwards. The bundle directory was restored to the original
generated source at the end of this session. `kill -QUIT <pid>` dumps guest thread stacks, which
showed the main thread in `fn_0218C4A4` and all three ProcUI cores on `0x101A09EC`.

Standalone repro: usually about 10 minutes to reach frame 650, but with a warm shader cache the
instrumented runs reached it in under a minute. `RECOMP_GX2_SHOT` still produced a frame-650 shot.

**Custom "Test" Menu tile (not implemented).** A Menu tile is an installed title: MCP's title list,
`meta/meta.xml` for its name, and a ticket under `slc/rights/ticket/apps`, so a tile is not a
runtime-only addition. The dialog text lives in the launched title's content
(`content/saferes/barista-safe.bfma`, a SARC of U8 `.arc` text sets, and
`content/message/pc/EU_English/recipe.msbt`) or would need a Menu hook at the tile/launch code.
Either route needs tooling (SARC/U8/MSBT) or more `men.rpx` RE than was available; it is parked
with the plan in `OVERNIGHT_LOG.md`.

**Real Menu launches in automation (not reproduced).** Driving the EUR Menu with `RECOMP_PRESS`
and `RECOMP_TAP` reaches the GamePad app grid and moves the D-pad selection (screenshot-verified),
but A presses and touch taps on a tile produce no `SendAppSwitchRequest` or `process N for` line,
so a Menu-initiated launch cannot be reproduced from the kernel log yet. Coldboot remains the
working launch proxy. The boot network dialog and the auto power-down notice must be dismissed
first; `im_cfg.xml`'s `power_off_enable` does not stop the notice.
