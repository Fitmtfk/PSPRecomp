#include "psprecomp/host/scheduler.hpp"

namespace psprecomp::host {
namespace {
Scheduler *g_scheduler = nullptr;
} // namespace

Scheduler *scheduler() noexcept { return g_scheduler; }
void set_scheduler(Scheduler *s) noexcept { g_scheduler = s; }

} // namespace psprecomp::host
