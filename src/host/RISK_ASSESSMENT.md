# Shared PSP system host — risk assessment and migration plan

Status: **current deliverable complete**. `include/psprecomp/host/` holds
`SystemConfig`, `HostInterface`, the `Scheduler` contract (finish, finish64,
runtime, call_guest), `DialogLifecycle`, `HleRegistrar`, `log_once`, and
`utf8_path`. The **savedata** module (`src/host/savedata/`, with tiny-AES-c)
and the **media** module (`src/host/media/`: atrac + mpeg + jpeg, with the
FFmpeg decoders and `cmake/FFmpeg.cmake`) have moved here. All of it is covered
by `tests/host_tests.cpp` (green under MSVC, no profile, no FFmpeg): the dialog
state machine, the scheduler accessor, HLE binding, a live savedata
GetStatus/ShutdownStart round-trip, and a live mpeg RingbufferDestruct
round-trip through the skip path.

**Scope decision**: **io** and **font** are *deliberately deferred*, not
pending. Their generic logic is woven through MHP3 engines (io: the IsoImage
disc backend + mods/DATA.BIN + fast_loading + translation; font: the game_font
rasterizer + its constants/types). Extracting them needs real engine
abstraction (backend → interface, policy → `HostInterface`), which is best done
regression-gated against MHP3 when a new title actually needs them. The
**kernel core** (`src/host/kernel/`: `Kernel` + `load_trace`) has moved here as
a `Scheduler` implementation — layout constants read from `SystemConfig`, and
its MHP3 integrations (fast forward/loading, unthrottled setting, pacing perf)
abstracted behind `HostInterface` callbacks. What remains in the profile are the
gameplay auxiliaries those callbacks drive (`fast_forward`, `fast_loading`,
`settings`, `perf`) plus `ThreadManForUser`. Remaining to migrate: utility
dialogs, adhoc, then slim the profile. This document is the working 底稿 that
de-risks the migration and defines the feedback loop.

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

Every HLE function ends in `kernel().finish(ctx, result)`, so the scheduler is
the hub. Two findings reshape the order:

- **The kernel is not cleanly separable.** Its in-directory auxiliaries
  (`fast_forward`, `fast_loading`, `load_trace`) pull in `adhoc`, `ui`,
  `settings`, and `hle_common`. Ripping the whole kernel out drags those host
  integrations with it — exactly the R2 risk made concrete.
- **Even "clean" modules have a dependency closure.** `savedata` only calls
  `kernel().finish`, but its translation units also need `HleRegistrar`,
  `DialogLifecycle`, and platform path helpers.

So instead of migrating the entangled kernel first, we **decouple at the
`Scheduler` contract**: modules depend only on the `Scheduler` surface
(finish, finish64, runtime, call_guest) plus `DialogLifecycle`/`HleRegistrar`
(already in the host), never on the rest of the kernel. The full kernel becomes
*one* `Scheduler` implementation, moved on its own terms with its MHP3
integrations abstracted. This lets each module migrate independently and be
tested in isolation.

## 5. Migration sequence (each step regression-gated)

1. **Skeleton** (done): dirs, `SystemConfig`, `HostInterface`, CMake option.
   Empty-profile framework build unaffected.
2. **Foundations** (done): `Scheduler` contract, `DialogLifecycle`,
   `HleRegistrar` moved to the host; `tests/host_tests.cpp` green in isolation.
   This proves the layer works before any game code lands on it.
3. **Modules against `Scheduler`** (one at a time, each gated by its own host
   test plus the MHP3 suite). **Savedata: done** (`src/host/savedata/`) and
   **media: done** (`src/host/media/`, FFmpeg decoders + `cmake/FFmpeg.cmake`)
   — both exercised by `tests/host_tests.cpp`. **I/O and font: deferred** —
   their generic logic is woven through MHP3 engines (io: IsoImage disc backend
   + mods/DATA.BIN + fast_loading + translation; font: game_font rasterizer), so
   they need engine abstraction best done regression-gated when a new title needs
   them. The small singletons (`sceCtrl`, `scePower`, `sceDisplay`, `sceDmac`,
   `sceRtc`, `sceImpose`, `sceOpenPSID`, `sceUmdUser`) follow the same pattern.
4. **Kernel** (the big one): move to `src/host/kernel/` as a `Scheduler`
   implementation, namespace `psprecomp::host`, layout constants read from
   `SystemConfig`, and its MHP3 integrations (fast forward/loading, settings,
   perf, ui, adhoc) abstracted behind `HostInterface` or left as clearly marked
   extension points. **Host side done**: `Kernel` + `load_trace` live in
   `src/host/kernel/`, all layout addresses (incl. VTimer scratch) come from
   `SystemConfig`, and pacing (enabled/speed/tick/perf) are `HostInterface`
   callbacks; `tests/host_tests.cpp` proves `Kernel` satisfies the `Scheduler`
   contract and installs into a bare runtime. **Pending**: rewire the mhp3rd
   profile to use the shared kernel and provide the pacing callbacks (its
   `fast_forward`/`fast_loading`/`settings`/`perf`), then gate on MHP3
   `kernel_hle_tests` + boot green.
5. **Ad hoc** (GPL): move to `src/host/adhoc/` with license + boundary doc.
   Gate: MHP3 adhoc tests green.
6. **Slim the MHP3 profile** to corpus + `HostInterface` impl + GE/overlay/boot.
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

## 8. Coverage gaps against the PPSSPP reference

PPSSPP (`Core/HLE/`, ~100 modules registered by `RegisterAllModules()`) is the
most complete PSP system emulation and our behavioral reference. Comparing what
our ecosystem (shared host + the mhp3rd profile) implements against that list.
Note the scope: this is **ecosystem-level coverage** — an item may be covered in
mhp3rd yet not yet migrated to the reusable shared host (true of io, font,
utility dialogs, and adhoc). That is a different question from the gaps below,
which are absent from **both**.

**Covered** (title-independent reproduction, in the shared host or mhp3rd):
core kernel/threading/semaphores/event flags/mutexes/callbacks/VTimers/interrupts/
VBlank; `IoFileMgrForUser` (disc + memory stick via IsoImage); `sceLibFont`;
audio (`sceAtrac3plus`, `sceMpeg`, `sceJpeg`, `sceAudio`/`sceSasCore`); GE/display
(Vulkan); input (`sceCtrl`); utility dialogs (MsgDialog/OSK/Netconf);
`sceUtilitySavedata`; `sceNetAdhoc*`; small singletons (`scePower`, `sceRtc`,
`sceImpose`, `sceOpenPSID`); `LoadExec`/`ModuleMgr`/`Stdio`/`Utils` (within
kernel/system).

**Not implemented anywhere** — build only when a title actually needs them
(reference PPSSPP's behavior + the PSP spec; write our own MIT code, never copy
the GPL source):

| Group | Modules |
|---|---|
| Internet / networking (beyond ad hoc) | `sceHttp`, `sceNet`, `sceNetInet`, `sceNetResolver`, `sceNetApctl`, `sceParseUri`, `sceParseHttp`, `sceWlanDrv` |
| PlayStation Network & services | `sceNp` (+Commerce2/Service/Auth/Matching2), `sceNpDrm`, `scePauth`, `sceGameUpdate`, `sceDeflt` |
| USB devices | `sceUsb` (+Gps/Cam/Acc/Mic) |
| Crypto / random utils | `sceMd5`, `sceSha256`, `sceMt19937`, `sceAdler`, `sceSfmt19937`, `sceG729`, `sceAudiocodec` |
| Extra media codecs | `sceMp4`, `sceAac`, `sceMp3`, `scePsmf` (+Player), `sceVideocodec`, `mp4msv` |
| Misc system services | `sceHeap`, `sceVaudio`, `sceChnnlsv`, `sceResmgr`, `sceSircs`, `sceReg`, `sceChkreg`, `sceCcc`, `sceHprm`, `sceIdStorage` |
| UMD (named module) | `sceUmdUser` — disc access already works through io/IsoImage; no explicit `sceUmd*` API |

**Do we have anything PPSSPP lacks?** At the PSP-system-module level, essentially
no — PPSSPP is a (near-)superset. The differences run the other way at two levels:
(a) **title-specific integration** — mhp3rd's overlays, mod/DATA.BIN loading,
translation, camera/lock-on/HUD, movie skip and auto-answer policies are game
behavior PPSSPP does not carry built-in (it would need its own per-game
replacement-table entry); and (b) **execution technology** — the static AOT
recompiler itself is something PPSSPP (interpreter/JIT) does not have. Both are
differentiators, not missing system calls.
