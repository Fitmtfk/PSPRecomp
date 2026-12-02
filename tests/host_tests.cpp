// Host-layer tests: exercise the shared-host building blocks in isolation
// (no profile, no FFmpeg, no MHP3 code), proving the third layer works on its
// own before any module is migrated onto it.

#include "psprecomp/common.hpp"
#include "psprecomp/host/hle_common.hpp"
#include "psprecomp/host/scheduler.hpp"
#include "psprecomp/host/utility_dialog.hpp"

#include "kernel.hpp" // concrete scheduler (src/host/kernel), via test include dir

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <type_traits>

namespace host = psprecomp::host;

static int failures = 0;
#define CHECK(cond, msg)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::cerr << "FAIL: " << msg << "\n";                                                                     \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

static void test_dialog_lifecycle() {
    host::DialogLifecycle d;
    CHECK(!d.active(), "fresh dialog is inactive");
    d.start();
    CHECK(d.status() == host::dialog_status::kInit, "start -> INIT");
    CHECK(d.poll() == host::dialog_status::kInit, "poll reports INIT");
    CHECK(d.poll() == host::dialog_status::kVisible, "poll reports VISIBLE");
    CHECK(d.poll() == host::dialog_status::kQuit, "poll reports QUIT");
    CHECK(d.shutdown(), "shutdown at QUIT returns true");
    CHECK(d.status() == host::dialog_status::kFinished, "shutdown -> FINISHED");
    CHECK(d.poll() == host::dialog_status::kFinished, "poll reports FINISHED");
    CHECK(d.poll() == host::dialog_status::kNone, "next poll reports NONE");
}

class StubScheduler : public host::Scheduler {
public:
    explicit StubScheduler(psprecomp::Runtime &rt) : rt_(rt) {}
    void finish(psprecomp::AllegrexContext &ctx, std::uint32_t result) override { ctx.set_gpr(2u, result); }
    void finish64(psprecomp::AllegrexContext &ctx, std::uint64_t result) override {
        ctx.set_gpr(3u, static_cast<std::uint32_t>(result >> 32u));
        ctx.set_gpr(2u, static_cast<std::uint32_t>(result));
    }
    [[nodiscard]] psprecomp::Runtime &runtime() override { return rt_; }
    void call_guest(psprecomp::AllegrexContext &ctx, std::uint32_t function,
        const std::array<std::uint32_t, 4> &arguments, host::GuestCallReturn on_return) override {
        for (unsigned i = 0; i < 4u; ++i) ctx.set_gpr(4u + i, arguments[i]);
        ctx.pc = function;
        if (on_return) on_return(ctx, ctx.gpr[2]);
    }

private:
    psprecomp::Runtime &rt_;
};

static void test_scheduler_accessor() {
    CHECK(host::scheduler() == nullptr, "no scheduler by default");
    psprecomp::Runtime rt;
    StubScheduler stub(rt);
    host::set_scheduler(&stub);
    CHECK(host::scheduler() == &stub, "set_scheduler installs");
    host::set_scheduler(nullptr);
    CHECK(host::scheduler() == nullptr, "reset to null");
}

namespace {
bool g_pace_called = false;
bool test_pacing_enabled() {
    g_pace_called = true;
    return true;
}
double test_emulated_time_speed() { return 2.0; }
} // namespace

static void test_kernel_scheduler() {
    // The migrated kernel must satisfy the minimal Scheduler contract that
    // shared-host HLE modules depend on.
    static_assert(std::is_base_of_v<host::Scheduler, host::Kernel>, "Kernel implements Scheduler");

    host::HostInterface iface;
    iface.config.thread_exit_stub = 0x08800000u;
    iface.config.interrupt_return_stub = 0x08800004u;
    iface.config.idle_stub = 0x08800008u;
    iface.config.guest_call_return_stub = 0x0880000Cu;
    iface.config.boot_argument_address = 0x08100000u;
    iface.config.vtimer_clock_scratch = 0x08180000u;
    iface.config.interrupt_stack_top = 0x08200000u;
    iface.config.volatile_memory_base = 0x08400000u;
    iface.pacing_enabled = &test_pacing_enabled;
    iface.emulated_time_speed = &test_emulated_time_speed;
    host::set_host_interface(&iface);
    CHECK(host::host_interface() == &iface, "host_interface installs");

    psprecomp::Runtime rt;
    host::Kernel &k = host::kernel();
    k.install(rt, 0x70000000u, 0x08400000u);
    CHECK(&k.runtime() == &rt, "kernel runtime matches");
    host::set_scheduler(&k);
    CHECK(host::scheduler() == &k, "kernel installed as scheduler");

    // The frame pacing callbacks are reachable through the interface.
    CHECK(iface.pacing_enabled(), "pacing_enabled callback runs");
    CHECK(g_pace_called, "pacing_enabled function invoked");
    CHECK(iface.emulated_time_speed() == 2.0, "emulated_time_speed callback runs");

    host::set_scheduler(nullptr);
    host::set_host_interface(nullptr);
}

static void test_hle_registrar(const std::filesystem::path &nids_csv) {
    psprecomp::Runtime rt;
    rt.nids().load_csv(nids_csv);
    host::HleRegistrar hle(rt);
    CHECK(hle.count() == 0u, "nothing bound initially");
    hle.add("sceUtility", "sceUtilityGetSystemParamInt", [](psprecomp::Runtime &, psprecomp::AllegrexContext &) {});
    CHECK(hle.count() == 1u, "one bound after add");
    CHECK(hle.bound("sceUtility", 0xA5DA2406u), "bound by resolved NID");
    CHECK(!hle.try_add("sceUtility", "doesNotExist", [](psprecomp::Runtime &, psprecomp::AllegrexContext &) {}),
          "unknown name not bound");
    bool threw = false;
    try {
        hle.add("sceUtility", "doesNotExist", [](psprecomp::Runtime &, psprecomp::AllegrexContext &) {});
    } catch (const psprecomp::Error &) {
        threw = true;
    }
    CHECK(threw, "add of unknown name throws");
}

static void test_savedata(const std::filesystem::path &nids_csv) {
    psprecomp::Runtime rt;
    rt.nids().load_csv(nids_csv);
    StubScheduler stub(rt);
    host::set_scheduler(&stub);

    host::HleRegistrar hle(rt);
    const std::filesystem::path stick = std::filesystem::temp_directory_path() / "psp_host_test_stick";
    host::register_savedata(hle, stick);
    CHECK(hle.count() == 4u, "savedata binds four functions");

    // GetStatus on a fresh (inactive) dialog reports NONE (0).
    psprecomp::AllegrexContext ctx;
    rt.invoke_import("sceUtility", 0x8874DBE0u, ctx);
    CHECK(ctx.gpr[2] == 0u, "GetStatus inactive -> 0");

    // ShutdownStart while inactive fails with kErrorUtilityInvalidStatus.
    ctx = psprecomp::AllegrexContext{};
    rt.invoke_import("sceUtility", 0x9790B33Cu, ctx);
    CHECK(ctx.gpr[2] == 0x80110001u, "ShutdownStart inactive -> invalid status");

    host::set_scheduler(nullptr);
}

static void test_media(const std::filesystem::path &nids_csv) {
    psprecomp::Runtime rt;
    rt.nids().load_csv(nids_csv);
    StubScheduler stub(rt);
    host::set_scheduler(&stub);

    host::HleRegistrar hle(rt);
    host::register_atrac(hle);
    host::register_mpeg(hle);
    CHECK(hle.count() > 0u, "media registers at least one function");

    // sceMpegRingbufferDestruct finishes with 0 in both the FFmpeg and skip paths.
    psprecomp::AllegrexContext ctx;
    rt.invoke_import("sceMpeg", 0x13407F13u, ctx);
    CHECK(ctx.gpr[2] == 0u, "RingbufferDestruct -> 0");

    host::set_scheduler(nullptr);
}

int main(int argc, char **argv) {
    test_dialog_lifecycle();
    test_scheduler_accessor();
    test_kernel_scheduler();
    std::filesystem::path nids_csv = "configs/nids.csv";
    if (argc > 1) nids_csv = argv[1];
    test_hle_registrar(nids_csv);
    test_savedata(nids_csv);
    test_media(nids_csv);
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "host tests passed\n";
    return 0;
}
