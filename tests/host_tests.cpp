// Host-layer tests: exercise the shared-host building blocks in isolation
// (no profile, no FFmpeg, no MHP3 code), proving the third layer works on its
// own before any module is migrated onto it.

#include "psprecomp/common.hpp"
#include "psprecomp/host/hle_common.hpp"
#include "psprecomp/host/scheduler.hpp"
#include "psprecomp/host/utility_dialog.hpp"

#include <cstdint>
#include <filesystem>
#include <iostream>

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
    void finish(psprecomp::AllegrexContext &ctx, std::uint32_t result) override { ctx.set_gpr(2u, result); }
    void finish64(psprecomp::AllegrexContext &ctx, std::uint64_t result) override {
        ctx.set_gpr(3u, static_cast<std::uint32_t>(result >> 32u));
        ctx.set_gpr(2u, static_cast<std::uint32_t>(result));
    }
};

static void test_scheduler_accessor() {
    CHECK(host::scheduler() == nullptr, "no scheduler by default");
    StubScheduler stub;
    host::set_scheduler(&stub);
    CHECK(host::scheduler() == &stub, "set_scheduler installs");
    host::set_scheduler(nullptr);
    CHECK(host::scheduler() == nullptr, "reset to null");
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
    StubScheduler stub;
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

int main(int argc, char **argv) {
    test_dialog_lifecycle();
    test_scheduler_accessor();
    std::filesystem::path nids_csv = "configs/nids.csv";
    if (argc > 1) nids_csv = argv[1];
    test_hle_registrar(nids_csv);
    test_savedata(nids_csv);
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "host tests passed\n";
    return 0;
}
