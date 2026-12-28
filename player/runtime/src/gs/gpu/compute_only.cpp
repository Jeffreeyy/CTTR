// The CTTR compute renderer uses the portable path and omits the experimental hardware benchmark.
#include "hwdraw.hpp"

namespace cttr::machine::gs::gpu::hw {

bool g_memlog = false;
void read_switches() {}
bool enabled() { return false; }
bool match() { return false; }
bool left_out(const std::uint32_t *, const std::uint32_t *, std::uint32_t) { return false; }
bool class_enabled() { return false; }
int class_count() { return 0; }
const char *class_name(int) { return ""; }
bool class_is_hardware(int) { return false; }
int shape_class(const std::uint32_t *, const std::uint32_t *) { return 0; }
void capture_begin() {}
bool capturing() { return false; }
void capture_batch(std::uint32_t, std::uint32_t, const std::uint32_t *, std::uint32_t, const std::uint32_t *, std::uint32_t) {}
void capture_pre(std::uint32_t, std::uint32_t, bool, std::uint64_t, std::uint64_t) {}
void survey_print() {}
bool diff_enabled() { return false; }
DiffResult &diff_result() {
    static DiffResult r;
    return r;
}
void run(Context &, std::vector<Sub> &, unsigned, void (*)(), void (*)(const char *)) {}
bool live_init(Context &) { return false; }
bool live_on() { return false; }
void live_position(std::uint32_t) {}
int live_route(const std::uint32_t *) { return 0; }
int live_look() { return -1; }
bool live_waits() { return false; }
bool live_ready_changed(std::uint64_t &) { return false; }
void live_shape(int, const std::uint32_t *, const std::uint32_t *, bool) {}
bool live_batch(const LiveBatch &) { return false; }
void live_painter(const LiveBatch &) {}
void live_reader(std::uint64_t, std::uint64_t) {}
void live_writer(std::uint64_t, std::uint64_t) {}
bool live_display(const LiveDisplay &, const std::uint32_t *, std::uint32_t) { return false; }
void live_state_loaded() {}
void pal_upload(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, const void *, std::size_t, std::uint64_t, std::uint64_t) {}
void pal_write(std::uint32_t, std::uint32_t, std::uint32_t, int, int, int, int) {}
void pal_clut(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, bool) {}
void pal_state(const std::uint32_t *, std::size_t) {}
bool live_pending() { return false; }
bool live_before(std::uint32_t) { return false; }
void live_prepare() {}
void live_encode_stage(WGPUCommandEncoder) {}
WGPUComputePassEncoder live_encode(WGPUCommandEncoder, std::uint32_t, WGPUComputePassEncoder pass) { return pass; }
void live_submitted() {}
void live_stats() {}
std::uint64_t live_clock() { return 0; }
void live_wgpu_time(bool, std::uint64_t, std::uint64_t, std::uint64_t) {}
void memlog_report(void *, void *, std::uint64_t) {}

}
