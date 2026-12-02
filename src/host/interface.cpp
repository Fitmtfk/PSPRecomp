#include "psprecomp/host/interface.hpp"

namespace psprecomp::host {

namespace {
const HostInterface *active_interface = nullptr;
} // namespace

[[nodiscard]] const HostInterface *host_interface() noexcept { return active_interface; }

void set_host_interface(const HostInterface *interface) noexcept { active_interface = interface; }

} // namespace psprecomp::host
