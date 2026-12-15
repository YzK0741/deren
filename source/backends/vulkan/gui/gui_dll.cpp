// ============================================================================
// THE VULKAN GUI PLUGIN'S C ENTRY (source/promise/gui/gui_entry.hpp).
//
// WHAT THIS FILE IS: the adapter between the plugin BOUNDARY (an abstract `deren::gui::overlay` + the
// `deren_make_gui` C symbol) and the overlay this module has always had (`gui_content`, `debug_panel`, the
// widget classes). The port is deliberately a WRAP and not a rewrite: every class below this line is
// unchanged, and the host sees verbs instead of objects.
//
// The boundary carries a PLATFORM WINDOW, the RHI's opaque main-thread context (abi 39) and the
// overlay's recording targets (gui abi 5): two contract `mergeable_command_buffer` handles the HOST
// creates and hands over. The context is cast HERE, through the shared Vulkan layout
// (`denen.vulkan.main_context`), because the native handles and the presentation format are this API's
// vocabulary and must not cross the contract.
// abi 43 deleted the escape; gui abi 5 moved the recording the other way - the overlay no longer records into
// the host's buffer. `record()` starts the current target under the host's begin info, checks the target's
// concrete tag, casts it to the shared `denen.vulkan.mergeable_command_buffer` class and reads the native
// `VkCommandBuffer` ImGui records into through `get()`, then ends the segment and returns it for the host to
// execute.
// ============================================================================
module;

#include <GLFW/glfw3.h>
// gui_entry.hpp is included inside this module's purview and itself includes these two;
// they must be pre-included here so the textual header does not attach STL declarations
// to deren.vulkan.graphical_user_interface.
#include <cstdint>
#include <list>
#include <memory>
#include <vulkan/vulkan.h>

module deren.vulkan.graphical_user_interface;
import deren.vstd;
import deren.utility.shared;

import deren.promise.gui;

// THE SHARED CONCRETE LAYOUT of the contract's opaque main context (abi 39): the backend/plugin pair
// compiles the same interface unit, so the cast below is to the layout the backend actually filled.
import deren.vulkan.main_context;
import deren.vulkan.command_buffer;

import deren.utility;

#include "../../../promise/gui/gui_entry.hpp"
#include "panel_adapter_storage.hpp"

namespace deren::vulkan::gui {
    namespace {
        /// ONE PANEL, AS THE BOUNDARY SPEAKS IT: every verb forwards to the `debug_panel` the overlay already
        /// created, and each widget verb CONSTRUCTS the class this plugin already had.
        /// ONE WIDGET, AS THE BOUNDARY SPEAKS IT: it forwards to the class the plugin already had, so the only verb
        /// the host can call on it - a visibility predicate - writes the member that class already has.
        class widget_adapter final : public deren::gui::widget {
        public:
            /// THE PLUGIN'S widget CLASS, qualified: inside this adapter widget would name the BOUNDARY
            /// interface it derives from, and the member has to be the class that actually has `visible_when`.
            explicit widget_adapter(deren::vulkan::gui::widget& target) noexcept
                : item(&target) {
            }
            void set_visible_when(std::function<bool()> predicate) override {
                this->item->visible_when = std::move(predicate);
            }

        private:
            deren::vulkan::gui::widget* item = nullptr;
        };

        class panel_adapter final : public deren::gui::panel {
        public:
            explicit panel_adapter(debug_panel& target) noexcept
                : panel(&target) {
            }

            [[nodiscard]] debug_panel* target() const noexcept {
                return this->panel;
            }

            deren::gui::widget& add_label(deren::utility::vessel::string text) override {
                return this->keep(std::make_unique<label_widget>(std::move(text)));
            }
            deren::gui::widget& add_label(std::function<deren::utility::vessel::string()> text) override {
                return this->keep(std::make_unique<label_widget>(std::move(text)));
            }
            deren::gui::widget& add_checkbox(deren::utility::vessel::string label, bool* value,
                                             std::function<void(bool)> on_change) override {
                return this->keep(std::make_unique<checkbox_widget>(std::move(label), value, std::move(on_change)));
            }
            deren::gui::widget& add_slider(deren::utility::vessel::string label, float* value, float min, float max,
                                           std::function<void(float)> on_change) override {
                return this->keep(std::make_unique<slider_widget>(std::move(label), value, min, max, std::move(on_change)));
            }
            deren::gui::widget& add_vec3(deren::utility::vessel::string label, float* value, float speed,
                                         std::function<void()> on_change) override {
                return this->keep(std::make_unique<vec3_widget>(std::move(label), value, speed, std::move(on_change)));
            }
            deren::gui::widget& add_combo(deren::utility::vessel::string label,
                                          deren::utility::vessel::vector<deren::utility::vessel::string> items,
                                          std::int32_t* current_item, std::function<void(std::int32_t)> on_change) override {
                return this->keep(
                    std::make_unique<combo_widget>(std::move(label), std::move(items), current_item, std::move(on_change)));
            }
            deren::gui::widget& add_button(deren::utility::vessel::string label, std::function<void()> on_press) override {
                return this->keep(std::make_unique<button_widget>(std::move(label), std::move(on_press)));
            }

            void clear() override {
                this->panel->clear();
            }
            [[nodiscard]] bool empty() const noexcept override {
                return this->panel->empty();
            }
            [[nodiscard]] std::size_t size() const noexcept override {
                return this->panel->size();
            }

            [[nodiscard]] deren::utility::vessel::string const& title() const noexcept override {
                return this->panel->get_title();
            }
            void set_open(bool open) noexcept override {
                this->panel->set_open(open);
            }
            [[nodiscard]] bool open() const noexcept override {
                return this->panel->open();
            }
            void set_default_size(float width, float height) noexcept override {
                this->panel->set_default_size(width, height);
            }

        private:
            /// Append @p item to the panel and hand back a STABLE adapter for it: the adapters live in a deque
            /// because the host uses the returned reference across later `add_*` calls.
            deren::gui::widget& keep(std::unique_ptr<deren::vulkan::gui::widget> item) {
                widget* const raw = item.get();
                this->panel->push_back(std::move(item));
                this->widgets.emplace_back(*raw);
                return this->widgets.back();
            }

            debug_panel* panel = nullptr;
            deren::utility::vessel::deque<widget_adapter> widgets;
        };

        /// THE OVERLAY, AS THE BOUNDARY SPEAKS IT: one `gui_content` (unchanged) plus the panel adapters this
        /// plugin hands out. Each panel adapter lives in its own list node, so a
        /// `deren::gui::panel&` the host received stays valid when other panels are added or removed.
        class overlay_adapter final : public deren::gui::overlay {
        public:
            ~overlay_adapter() override {
                this->shutdown();
            }

            [[nodiscard]] bool init(deren::gui::create_info const& info) override {
                if (info.struct_size < sizeof(info)) {
                    deren::utility::log("gui plugin: the create_info prefix is too short for GUI ABI5");
                    return false;
                }
                if (this->content.is_active()) {
                    return true;
                }
                if (info.api != deren::gui::api_type::vulkan) {
                    deren::utility::log(
                        "gui plugin: this is the VULKAN gui plugin and it was asked for api_type {} - refusing BY NAME",
                        static_cast<std::uint32_t>(info.api));
                    return false;
                }
                if (info.window == nullptr) {
                    deren::utility::log("gui plugin: create_info carried no window");
                    return false;
                }
                namespace rhi = deren::promise::rhi;
                // THE OPAQUE CONTEXT IS THE DEVICE ROOT NOW (abi 39): this plugin is the VULKAN one, so it
                // knows its concrete layout and casts - the contract only carries the tag. A context this
                // plugin does not recognise is refused by name, exactly like a wrong api_type.
                if (info.main_context == nullptr || !deren::vulkan::is_main_context(*info.main_context)) {
                    deren::utility::log("gui plugin: the create_info carried no main context this Vulkan plugin serves");
                    return false;
                }
                auto const* const context =
                    rhi::do_concrete<deren::vulkan::main_context_view>(*info.main_context, deren::vulkan::main_context_name);
                if (context->core == nullptr || context->core->api_version() != rhi::abi_version) {
                    deren::utility::log("gui plugin: no compatible RHI device root in the main context");
                    return false;
                }
                // THE OVERLAY'S RECORDING TARGETS (abi 5): the host created these through the contract and
                // handed them over; the plugin alternates them for the session and records into them.
                for (std::size_t index = 0; index < 2; ++index) {
                    this->recording_targets[index] = info.recording_targets[index];
                    if (!this->recording_targets[index]) {
                        deren::utility::log("gui plugin: create_info did not carry two recording targets");
                        return false;
                    }
                }
                gui_create_info translated = {};
                this->engine_heap = rhi::query_extension<rhi::descriptor_heap>(*context->core);
                translated.window = info.window;
                translated.instance = context->instance;
                translated.physical_device = context->physical_device;
                translated.device = context->device;
                translated.graphics_queue_family = context->graphics_queue_family;
                translated.graphics_queue = context->graphics_queue;
                translated.color_format = static_cast<VkFormat>(context->color_format);
                translated.depth_format = VK_FORMAT_UNDEFINED;
                translated.frames_in_flight = context->frames_in_flight;
                // GLFW is linked statically into each image. The host's glfwInit() does not
                // initialize this plugin's copy, whose queries otherwise return zero sizes/scale.
                if (!glfwInit()) {
                    deren::utility::log("gui plugin: GLFW initialization failed");
                    return false;
                }
                this->platform_ready = true;
                if (!this->content.init(translated)) {
                    this->shutdown();
                    return false;
                }
                return true;
            }

            void shutdown() override {
                this->panels.clear();
                this->content.shutdown();
                if (this->platform_ready) {
                    glfwTerminate();
                    this->platform_ready = false;
                }
            }
            [[nodiscard]] bool is_active() const noexcept override {
                return this->content.is_active();
            }
            [[nodiscard]] bool wants_mouse() const noexcept override {
                return this->content.wants_mouse();
            }

            deren::gui::panel& add_panel(deren::utility::vessel::string title) override {
                this->panels.emplace_back(this->content.add_panel(std::move(title)));
                return this->panels.back();
            }
            void remove_panel(deren::gui::panel const& target) override {
                for (auto it = this->panels.begin(); it != this->panels.end(); ++it) {
                    if (static_cast<deren::gui::panel const*>(&*it) == &target) {
                        if (debug_panel* const panel = it->target(); panel != nullptr) {
                            this->content.remove_panel(*panel);
                        }
                        this->panels.erase(it);
                        return;
                    }
                }
            }
            void set_panel_visible(deren::gui::panel const& target, bool visible) override {
                for (panel_adapter const& adapter : this->panels) {
                    if (static_cast<deren::gui::panel const*>(&adapter) == &target) {
                        if (debug_panel* const panel = adapter.target(); panel != nullptr) {
                            this->content.set_panel_visible(*panel, visible);
                        }
                        return;
                    }
                }
            }
            [[nodiscard]] std::size_t panel_count() const noexcept override {
                return this->content.panel_count();
            }

            void new_frame() const override {
                this->content.new_frame();
            }
            [[nodiscard]] deren::promise::rhi::mergeable_command_buffer_ref
            record(deren::promise::rhi::command_buffer_begin_info const& begin) override {
                // abi 5: the overlay records into targets the host created. The host created the two mergeable
                // segments, this plugin alternates them; each frame it starts the CURRENT one under the
                // host's instance inheritance, asks the shared Vulkan class for the native target (`get()`),
                // records ImGui, ends the segment and hands it back for the host to execute in-place.
                auto& target = this->recording_targets[this->recording_index];
                if (!target) {
                    deren::utility::log("gui plugin: no recording target was handed over");
                    return {};
                }
                if (!deren::vulkan::is_mergeable_command_buffer(*target)) {
                    deren::utility::log("gui plugin: the recording target does not belong to this device");
                    return {};
                }
                if (target->begin_recording(begin) != deren::promise::rhi::error::ok) {
                    deren::utility::log(
                        "gui plugin: the recording target is still in flight - the overlay is skipped this frame");
                    return {};
                }
                auto const native = static_cast<deren::vulkan::mergeable_command_buffer const&>(*target).get();
                if (native == VK_NULL_HANDLE) {
                    (void)target->end_recording();
                    deren::utility::log("gui plugin: the recording target names no native command buffer");
                    return {};
                }
                // Start from explicit heap state before ImGui replaces it with its descriptor sets.
                // This keeps GUI texture sampling reliable on static/empty scene command streams.
                // The segment must not inherit heaps: the following legacy binds invalidate them.
                if (this->engine_heap) {
                    if (this->engine_heap->bind({.commands = target.get()}) != deren::promise::rhi::error::ok) {
                        (void)target->end_recording();
                        deren::utility::log("gui plugin: preparing the overlay's descriptor state failed");
                        return {};
                    }
                }
                auto& native_target = static_cast<deren::vulkan::mergeable_command_buffer&>(*target);
                if (native_target.prepare_native() != deren::promise::rhi::error::ok) {
                    (void)target->end_recording();
                    deren::utility::log("gui plugin: preparing the overlay's native recording state failed");
                    return {};
                }
                this->content.record(native);
                native_target.finish_native();
                if (target->end_recording() != deren::promise::rhi::error::ok) {
                    deren::utility::log("gui plugin: ending the overlay's recording segment failed");
                    return {};
                }
                this->recording_index = (this->recording_index + 1u) % 2u;
                return target;
            }
            void on_swapchain_recreated() const override {
                this->content.on_swapchain_recreated();
            }

        private:
            gui_content content;
            deren::promise::rhi::descriptor_heap const* engine_heap = nullptr; // points into the GUI device's core; not a copy
            bool platform_ready = false;
            /// THE OVERLAY'S RECORDING TARGETS (abi 5): two mergeable segments the host created and the
            /// overlay alternates between - the frame's slot ring makes alternating reuse safe.
            deren::promise::rhi::mergeable_command_buffer_ref recording_targets[2] = {};
            std::uint32_t recording_index = 0;
            /// One stable node per panel; erasure destroys only the removed adapter.
            detail::panel_adapter_storage<panel_adapter> panels;
        };
    } // namespace
} // namespace deren::vulkan::gui

extern "C" DEREN_API_EXPORT std::shared_ptr<deren::gui::overlay> deren_make_gui(std::uint32_t const abi_version,
                                                                                deren::gui::create_info const* const info) {
    if (abi_version != deren::gui::gui_abi_version) {
        deren::utility::log("gui plugin: abi mismatch - the caller compiled {} and this plugin is {}", abi_version,
                            deren::gui::gui_abi_version);
        return {};
    }
    if (info == nullptr) {
        deren::utility::log("gui plugin: the create_info was null");
        return {};
    }
    if (info->struct_size < sizeof(deren::gui::create_info)) {
        deren::utility::log("gui plugin: the create_info prefix is too short for GUI ABI5");
        return {};
    }
    std::shared_ptr<deren::gui::overlay> overlay = std::make_shared<deren::vulkan::gui::overlay_adapter>();
    if (!overlay->init(*info)) {
        return {};
    }
    deren::utility::log("gui plugin: deren_gui_vulkan is up (api_type {})", static_cast<std::uint32_t>(info->api));
    return overlay;
}
