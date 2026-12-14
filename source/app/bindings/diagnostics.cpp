module deren.app.application;

import :bindings;
import deren.vstd;
import deren.app.scripting;
import deren.utility;
import deren.utility.shared;
import deren.engine.runtime;
import deren.scripting.managed_host;

namespace deren::app::bindings {
    namespace {
        auto query_counters(void* opaque, deren::scripting::diagnostic_counters& counters) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            auto const& runtime = *context->services.runtime;
            auto const diagnostics = runtime.query_frame_diagnostics();
            counters = {};
            counters.render_width = diagnostics.render.width;
            counters.render_height = diagnostics.render.height;
            counters.output_width = diagnostics.output.width;
            counters.output_height = diagnostics.output.height;
            counters.gpu_interval_count = diagnostics.gpu_intervals;
            counters.gpu_timings_available = diagnostics.gpu_timings ? std::uint8_t{1} : std::uint8_t{0};
            return true;
        }

        auto query_gpu_timing_summary(void* opaque, std::string_view& text) -> bool {
            auto* context = static_cast<managed_bind_context*>(opaque);
            if (context == nullptr || context->services.runtime == nullptr) {
                return false;
            }
            // Borrowed into a thread-local buffer: the ABI hands the module a view, so the bytes it points
            // at must outlive the call. Valid until the next query on this thread.
            thread_local deren::utility::vessel::string summary;
            summary = context->services.runtime->gpu_timing_summary();
            text = summary;
            return true;
        }

        // ABI 37: the managed side's fault. This callback has no way back - the call writes the same
        // report deren::utility::panic writes and terminates the process - so the bool it returns
        // only ever answers a host that records the report instead of dying, which is the test host.
        auto report_managed_panic(void*, std::uint32_t line, std::string_view message, std::string_view source_file,
                                  std::string_view managed_stack) -> bool {
            deren::utility::panic_managed(message, source_file, line, managed_stack);
        }
    } // namespace

    void bind_diagnostics(managed_scene_host& host) {
        host.panic = report_managed_panic;
        host.counters = query_counters;
        host.gpu_timing_summary = query_gpu_timing_summary;
    }
} // namespace deren::app::bindings
