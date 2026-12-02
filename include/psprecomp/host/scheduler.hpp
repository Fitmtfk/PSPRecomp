#pragma once

#include "psprecomp/allegrex_context.hpp"

#include <array>
#include <cstdint>
#include <functional>

namespace psprecomp {
class Runtime;
} // namespace psprecomp

// The minimal contract that shared-host HLE modules depend on. An HLE module
// translates a guest sce* call into guest-memory/register work and ends by
// calling finish()/finish64(), which hands control to the scheduler (the
// preemption/interrupt/blocking point). Modules never touch any other part of
// the kernel, so they stay title-independent even though the full scheduler
// implementation carries host integrations.
//
// The profile provides a concrete Scheduler (the migrated kernel) and installs
// it via set_scheduler(). See src/host/RISK_ASSESSMENT.md.
namespace psprecomp::host {

// Runs after a guest function returns; receives the guest's $v0.
using GuestCallReturn = std::function<void(AllegrexContext &, std::uint32_t)>;

class Scheduler {
public:
    virtual ~Scheduler() = default;

    // Set $v0 = result and run the scheduler boundary (may preempt, dispatch
    // a pending interrupt, or block).
    virtual void finish(AllegrexContext &ctx, std::uint32_t result) = 0;
    // 64-bit result: $v1 = high, $v0 = low.
    virtual void finish64(AllegrexContext &ctx, std::uint64_t result) = 0;
    // The runtime this scheduler is installed into.
    [[nodiscard]] virtual Runtime &runtime() = 0;
    // Call a guest function with up to four arguments; on_return runs when it
    // returns (before the scheduler boundary).
    virtual void call_guest(AllegrexContext &ctx, std::uint32_t function,
        const std::array<std::uint32_t, 4> &arguments, GuestCallReturn on_return) = 0;
};

// The active scheduler for the process. Null until a profile installs one.
[[nodiscard]] Scheduler *scheduler() noexcept;
void set_scheduler(Scheduler *) noexcept;

} // namespace psprecomp::host
