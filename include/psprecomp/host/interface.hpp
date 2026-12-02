#pragma once

#include "psprecomp/host/config.hpp"

#include <cstdint>
#include <functional>
#include <string_view>

namespace psprecomp {
class Runtime;
struct AllegrexContext;
} // namespace psprecomp

// The boundary between the shared PSP system host (title-independent) and a
// game profile (title-specific). The host implements faithful PSP system
// behavior and calls back through this interface only for the parts that are
// a policy choice or a native integration, never for game addresses.
//
// Anything not covered here stays in the profile. See
// src/host/RISK_ASSESSMENT.md for the reproduction-vs-policy split.
namespace psprecomp::host {

// How the host answers a message dialog when no dialog UI is shown.
enum class DialogAnswerPolicy {
    AutoConfirm, // answer as if the player pressed confirm (MHP3 default)
    AskPlayer,   // route to a host UI / leave unanswered
};

struct TextPolicy {
    DialogAnswerPolicy msg_dialog{DialogAnswerPolicy::AutoConfirm};
    bool osk_use_host_keyboard{false};
    // Character whitelist for on-screen keyboard entry, provided by the
    // profile (was ui::hunter_name_character for MHP3).
    std::function<bool(char32_t)> osk_allowed{};
};

// A read callback over guest memory, used by file-replacement hooks.
using GuestRead = std::function<bool(std::uint32_t address, std::uint8_t *out,
                                     std::size_t count)>;

struct HostInterface {
    SystemConfig config;
    TextPolicy text;

    // Native integrations the profile implements. Null when the profile does
    // not provide one; the host must check before calling.
    // Enqueue a guest GE render list into the host renderer (was Vulkan).
    void (*ge_enqueue)(Runtime &, std::uint32_t list_address){nullptr};
    // A code overlay finished loading; re-identify active overlays (was
    // triggered by sceKernelIcacheInvalidateAll).
    void (*code_loaded)(Runtime &){nullptr};
    // Replace/serve a disc file (mod loading). Return true when handled.
    bool (*file_replace)(std::string_view path, GuestRead read_guest){nullptr};
};

} // namespace psprecomp::host
