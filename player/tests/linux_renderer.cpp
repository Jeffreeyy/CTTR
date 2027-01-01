// Link only in the package test. Exercise the installed offline objects with
// a disc-free entry point and no game callbacks or generated code.
#include "window.hpp"
#include "gs/backend.hpp"
#include "gs/pcsx2/pcsx2_gs.hpp"
#include "platform/system.hpp"
#include <cstdio>
#include <cstdlib>

void register_generated_code() {}
void register_generated_vu() {}

extern "C" int __wrap_main() {
    using namespace cttr::machine;
    std::puts("CTTR offline link passed");
    if (!std::getenv("CTTR_TEST_VULKAN")) return 0;
    g_options.game_dir = ".";
    gs::offer(gs::pcsx2::backend());
    if (!open_window(false)) return 1;
    return run_window([] {
        const auto* renderer = gs::backend();
        if (!renderer) return 1;
        renderer->reset(true);
        renderer->vsync({});
        renderer->present_again();
        renderer->wait_idle();
        return 0;
    });
}
