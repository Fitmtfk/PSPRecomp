# PSPRecomp profile guide

A profile contains everything that is specific to one PSP title. The framework root contains only reusable Allegrex, ELF/PRX, memory, runtime and code-generation infrastructure.

## Recommended layout

```text
profiles/<id>/
  CMakeLists.txt
  README.md
  config/          Profile configuration and analysis inputs
  data/            Redistributable profile data generated from compatible sources
  generated/       AOT C++ corpus, generated locally from the user's executable; ignored by Git
  host/            HLE, bootstrap, renderer/audio/input integration and patches
  scripts/         Current build, run and benchmark entry points
  tests/           Profile-specific regression tests
  tools/           Profile-specific generation or conversion helpers
  third_party/     Dependencies and their license notices
  progress/        Local notes and scratch output; ignored by Git
```

Do not put commercial executables, disc images, game assets, decrypted EBOOTs, captures made from copyrighted assets, or local analysis dumps in the repository.

## 1. Start from a game executable you are allowed to analyze

Keep local inputs under `profiles/<id>/game` or another ignored directory. PSPRecomp expects an ELF/PRX input that the generic analyzer can read. Decryption/extraction is deliberately outside the framework.

## 2. Analyze the executable

Build the framework tools and run `psp_analyze` against the local executable. Keep function maps and temporary analysis output under the profile's ignored `analysis` directory until they are ready to become stable profile inputs.

## 3. Generate AOT code

Use the root `psp_recomp` when ordinary PSPRecomp lowering is sufficient. If a title needs verified, address-specific lowering, keep that code in a profile tool rather than hardcoding the address in `tools/codegen_main.cpp` or `src/runtime.cpp`.

## 4. Implement the host profile

Profile host code owns title-specific HLE behavior, bootstrap rules, display/audio/input integration and compatibility patches. Register guest replacements through `Runtime::register_function()` and PSP imports through `Runtime::register_hle()`.

Title-independent PSP system behavior (the scheduler contract and its concrete kernel, dialog life cycle, HLE registrar, savedata, media decoders) can instead be composed from the optional shared host layer: build with `-DPSPRECOMP_BUILD_HOST=ON` and link `psprecomp_host`. In the profile bootstrap, fill a `SystemConfig` (your layout regions and tuning), set the policy callbacks on a `HostInterface`, install both, then hand the shared kernel to the runtime as the active scheduler:

```cpp
#include "psprecomp/host/interface.hpp"
#include "kernel.hpp" // shared-host kernel (src/host/kernel)

namespace host = psprecomp::host;

void install_shared_host(psprecomp::Runtime &rt, std::uint32_t gp, std::uint32_t image_end) {
    host::HostInterface iface;
    iface.config = my_system_config;          // layout regions, SAS/EDRAM tuning, boot path
    iface.pacing_enabled      = &my_pacing_enabled;      // headless / unthrottled
    iface.emulated_time_speed = &my_emulated_time_speed; // fast-loading + fast-forward factor
    iface.frame_pacing_tick   = &my_frame_pacing_tick;   // re-evaluate pacing each vblank
    iface.note_pacing_sleep   = &my_note_pacing_sleep;   // perf accounting
    // plus text policy, file_replace, code_loaded, ge_enqueue as the title needs
    host::set_host_interface(&iface);
    host::kernel().install(rt, gp, image_end);
    host::set_scheduler(&host::kernel());
}
```

See `docs/ARCHITECTURE.md` for the layer split and `src/host/RISK_ASSESSMENT.md` for what has moved there and the migration plan.

For heavily measured guest leaves, a profile may register a native implementation with `Runtime::register_native_fast_path()`. Generated profile code can enter it through `Runtime::invoke_native_fast_path()`. The native implementation stays in the profile; the reusable runtime contains no game address.

## 5. Add CMake integration

Each profile supplies `profiles/<id>/CMakeLists.txt`. The root build adds only the profile selected through `-DPSPRECOMP_PROFILE=<id>`. A profile may define its own executable, generators, tests, renderer dependencies and post-build packaging.

A clean framework build must continue to work with:

```bash
cmake -S . -B out/framework -DPSPRECOMP_PROFILE=""
cmake --build out/framework
```

## 6. Keep generated code reproducible, and out of the repository

Recompiled code is a translation of the game's own executable, so it is derived from copyrighted material and must not be committed. Every user generates it from their own copy. Make that reproducible by documenting:

- the executable identity and hash the profile expects;
- stable function-map and configuration inputs;
- the exact generator command;
- any deterministic post-generation passes.

Generated C++ may contain game addresses because it belongs to the profile. Reusable root code should not.

## 7. Keep progress material out of the public tree

Use `profiles/<id>/progress` for local notes and one-off benchmark results. The root `.gitignore` excludes every profile's `progress` directory. Build and run scripts should have stable names.

## 8. License boundaries

Keep third-party notices with the profile component that needs them. Do not copy source from a project whose license is incompatible with the intended distribution model. Behavioral observations, hardware specifications and independently written implementations should be documented separately from copied third-party source.
