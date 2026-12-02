#pragma once

#include <cstdint>
#include <string>

// Layout and tuning constants that were previously hardcoded in a specific
// profile's kernel. A profile fills these in so the shared host contains no
// title-specific numbers. See src/host/RISK_ASSESSMENT.md.
namespace psprecomp::host {

struct SystemConfig {
    // Guest address regions. A profile picks values that do not collide with
    // its own load image (these were chosen to sit below MHP3's 0x08804000).
    std::uint32_t thread_exit_stub{};
    std::uint32_t interrupt_return_stub{};
    std::uint32_t idle_stub{};
    std::uint32_t guest_call_return_stub{};
    std::uint32_t boot_argument_address{};
    std::uint32_t vtimer_clock_scratch{};
    std::uint32_t interrupt_stack_top{};
    std::uint32_t volatile_memory_base{};

    // Audio tuning.
    std::uint32_t sas_voice_count{};

    // GE.
    std::uint32_t edram_base{};
    std::uint32_t edram_size{};

    // Boot convention.
    std::string boot_path{"disc0:/PSP_GAME/SYSDIR/EBOOT.BIN"};
};

} // namespace psprecomp::host
