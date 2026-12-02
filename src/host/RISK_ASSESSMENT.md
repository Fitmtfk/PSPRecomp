# Shared PSP system host — risk assessment and migration plan

Status: **skeleton**. `include/psprecomp/host/` holds `SystemConfig` and
`HostInterface`; no HLE implementation has moved here yet. This document is
the working底稿 that de-risks the migration and defines the feedback loop.

## 1. The safety criterion

A shared host function is safe to reuse across titles **iff it faithfully
reproduces PSP system behavior** (API semantics, state machines, error codes,
timing) and carries **no title-specific decision**. Two caveats bound this:

- We have no complete PSP HLE spec to check against. "Faithful" is currently
  proven only as **"validated against MHP3"**, not against ground truth.
- Some of the MHP3 code is **deliberately unfaithful** — a compatibility policy
  (auto-answer, movie skip), not a reproduction. Those parts are *not* safe to
  assume generic and must be pushed into `HostInterface` before moving.

The migration therefore enforces a hard split: **reproduction stays in the
host; policy goes to `HostInterface`/`SystemConfig`.**

## 2. Risk register

| # | Risk | Severity | Mitigation |
|---|---|---|---|
| R1 | "Generic" is really "MHP3-validated"; no spec to prove title-independence | Medium | Document per module; expect per-game tuning, not breakage; test new games against behavior |
| R2 | Unfaithful policies baked into code (movie skip, auto-yes, name whitelist) travel with the move | **High** | Reproduction-vs-policy底稿 below; every policy → `HostInterface`/config before migration |
| R3 | Hidden tuning constants (SAS voices, EDRAM size, layout regions) chosen for MHP3 | Medium | All constants → `SystemConfig`; host contains no hardcoded numbers |
| R4 | Refactor regression: namespace change + kernel parameterization may introduce subtle bugs | Medium | Each step gated on MHP3 `kernel_hle_tests` + `media_hle_tests` + boot staying green |
| R5 | `adhoc` is GPL + Classpath exception 2.0 | Low (manageable) | Keep in its own subdir with license + boundary doc; rest stays MIT |

Only **R2** is a real blocker; the rest are "handle carefully", not "cannot do".

## 3. Reproduction-vs-policy底稿

Pure reproduction (moves to host as-is, modulo namespace):

- kernel/scheduler logic: thread lifecycle, semaphores, event flags, mutexes,
  callbacks, VTimers, deterministic virtual clock, interrupts, VBlank
- `ThreadManForUser` (43), `UtilsForUser` (10), `SysMemUserForUser` (9),
  `ModuleMgrForUser` (7), `Kernel_Library` (4), `InterruptManager` (3),
  `LoadExecForUser` (2), `StdioForUser` (3), `sceSuspendForUser` (3)
- `IoFileMgrForUser` open/read/write/lseek/rename **semantics**
- `sceAtrac3plus` (12), `sceMpeg` decode path (28), `sceJpeg` (1)
- `sceLibFont` glyph rasterization (9)
- `sceUtilitySavedata` (4) + PSP save format/crypto
- MsgDialog / OSK / Netconf **state machines**
- `sceNetAdhoc*` (30) aemu protocol
- `sceCtrl`, `scePower`, `sceDisplay`, `sceDmac`, `sceRtc`, `sceImpose`,
  `sceOpenPSID`, `sceUmdUser`

MHP3 policy / native integration (→ `HostInterface` or stays in profile):

| Item | Where it goes |
|---|---|
| Layout regions (thread exit stub, interrupt stack top, volatile mem base, boot arg address) | `SystemConfig` |
| SAS voice count, EDRAM base/size | `SystemConfig` |
| `sceMpeg` "report no data" when built without FFmpeg | profile opt-in behavior |
| MsgDialog always answers "yes" | `TextPolicy::msg_dialog` |
| OSK character whitelist (`ui::hunter_name_character`) | `TextPolicy::osk_allowed` |
| OSK host-keyboard vs auto-fill | `TextPolicy::osk_use_host_keyboard` |
| `sceLibFont` `kCharacterClass` hook | `HostInterface` callback |
| Disc archive / DATA.BIN assumptions in `io` | profile |
| Mod file replacement | `HostInterface::file_replace` |
| Overlay revalidation on I-cache flush | `HostInterface::code_loaded` |
| GE→Vulkan translation, camera/lock-on/HUD | **stays in profile** |
| `sceAudio`/`sceSasCore` channel layout/tuning | `SystemConfig` + profile |

## 4. Dependency insight → migration order

Every HLE function ends in `kernel().finish(ctx, result)`. The scheduler is
the hub: you cannot move an HLE module cleanly until the thing it calls back
into is also in the host layer. Therefore the kernel migrates **first**, and
with it the `ThreadManForUser` module that drives it. Media/I/O/font/etc.
follow, because they then only need `scheduler.finish()`.

## 5. Migration sequence (each step regression-gated)

1. **Skeleton** (done): dirs, `SystemConfig`, `HostInterface`, CMake option.
   Empty-profile framework build unaffected.
2. **Kernel + ThreadManForUser**: move to `src/host/kernel/`, namespace
   `psprecomp::host`, layout constants read from `SystemConfig`. Gate: MHP3
   `kernel_hle_tests` + boot green.
3. **Media** (`atrac`/`mpeg`/`jpeg` + decoders): move to `src/host/media/`.
   Gate: MHP3 `media_hle_tests` green.
4. **I/O + font**: move to `src/host/io/`, `src/host/font/`; mod + text hooks
   become `HostInterface` callbacks. Gate: MHP3 path/text tests green.
5. **Savedata**: move to `src/host/savedata/`. Gate: MHP3 savedata tests green.
6. **Ad hoc** (GPL): move to `src/host/adhoc/` with license + boundary doc.
   Gate: MHP3 adhoc tests green.
7. **Slim the MHP3 profile** to corpus + `HostInterface` impl + GE/overlay/boot.
   Full MHP3 test suite + boot must pass — this is the proof the composition is
   correct and becomes the starter template for the next title.

## 6. Feedback-to-framework criterion

A per-game fix is promoted out of the profile only when it is shown to be
title-independent:

- **To the host layer**: the same fix applies to ≥2 games, or it is provably a
  PSP spec behavior (not a game quirk). Document the evidence in this file.
- **To the pure framework (`src/runtime`)**: only if it concerns the
  recompiler/runtime mechanism, not HLE semantics.
- **Default**: fixes live in the profile. Promotion is deliberate, documented,
  and regression-gated. Never promote a one-game workaround.

## 7. License boundaries

- `src/host/adhoc/` — GNU GPL v3+ with Classpath exception 2.0, kept separate
  with its notice and a boundary doc (mirrors the existing provenance pattern).
- Everything else in the host layer — MIT.
- New ad-hoc networking code goes in `src/host/adhoc/`; code from there does not
  move into MIT files.
