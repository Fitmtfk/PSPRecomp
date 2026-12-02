#pragma once

#include "psprecomp/runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace psprecomp::host {

using HleFunction = std::function<void(Runtime &, AllegrexContext &)>;

// PSP EABI argument registers: a0-a3 then t0-t3.
[[nodiscard]] inline std::uint32_t arg(const AllegrexContext &ctx, unsigned index) noexcept {
    return index < 4u ? ctx.gpr[4u + index] : ctx.gpr[8u + (index - 4u)];
}

// 64-bit arguments occupy an even-aligned register pair, low word first.
[[nodiscard]] inline std::uint64_t arg64(const AllegrexContext &ctx, unsigned low_index) noexcept {
    return static_cast<std::uint64_t>(arg(ctx, low_index)) |
        (static_cast<std::uint64_t>(arg(ctx, low_index + 1u)) << 32u);
}

[[nodiscard]] std::string read_cstring(
    const GuestMemory &memory, std::uint32_t address, std::size_t max_length = 512u);
void write_cstring(GuestMemory &memory, std::uint32_t address, std::string_view text, std::size_t capacity);
void store64(GuestMemory &memory, std::uint32_t address, std::uint64_t value);

// Prints a message the first time `key` is seen (once per process).
void log_once(const std::string &key, const std::string &message);

// Registers HLE handlers by function name, resolving NIDs from the runtime's
// NID registry, and remembers what was bound so the profile can stub the rest.
class HleRegistrar {
public:
    explicit HleRegistrar(Runtime &runtime);

    void add(std::string_view library, std::string_view name, HleFunction function);
    // Binds `function` if the name is known; returns false otherwise.
    bool try_add(std::string_view library, std::string_view name, HleFunction function);
    [[nodiscard]] bool bound(const std::string &library, std::uint32_t nid) const;
    [[nodiscard]] std::size_t count() const noexcept { return bound_.size(); }

private:
    Runtime &runtime_;
    std::map<std::pair<std::string, std::string>, std::uint32_t> nids_by_name_;
    std::set<std::pair<std::string, std::uint32_t>> bound_;
};

// Module registration entry points, implemented by the migrated modules. The
// profile calls these from its install_profile to compose the shared host.
void register_savedata(HleRegistrar &, const std::filesystem::path &memory_stick);
void register_atrac(HleRegistrar &);
void register_mpeg(HleRegistrar &);

} // namespace psprecomp::host
