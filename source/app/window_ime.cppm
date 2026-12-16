// module version: 0.1.0
// The Win32 subclass forwards composition and commit events to game input.
// Keep the previous procedure in the chain for GLFW and the borderless frame.
module;
export module deren.app.window_ime;

export import deren.vstd;

export namespace deren::app {
    enum class ime_event_type {
        /// A composition began: `text` is empty and `caret` is 0.
        start,
        /// The composition text changed: `text` is the UTF-8 preedit and `caret` the caret in
        /// Unicode scalar values from its start.
        update,
        /// The user committed: `text` is the UTF-8 result. The system already removed the preedit.
        commit,
        /// The composition ended after a commit or cancellation.
        end,
        /// The candidate list opened, closed or moved: `candidate_count` is the count reported, 0
        /// after it closed.
        candidates,
    };

    struct ime_event {
        ime_event_type type = ime_event_type::start;
        /// UTF-8. Empty for `start` and `end`.
        std::string text;
        /// Caret offset of the composition in Unicode scalar values.
        std::int32_t caret = 0;
        /// Candidates reported by the last WM_IME_NOTIFY, for `candidates`.
        std::int32_t candidate_count = 0;
        /// The candidate list's first page selection is not tracked yet: the prototype only counts.
        std::int32_t first_candidate = 0;
    };

    /// One IME seam per window. Install it once the window exists; it does nothing on other platforms.
    class window_ime {
    public:
        using sink = void (*)(void* opaque, ime_event const& event);

        window_ime() = default;
        window_ime(window_ime const&) = delete;
        window_ime& operator=(window_ime const&) = delete;
        ~window_ime();

        /// Installs the subclass on a native Win32 window handle. Returns false when the window is
        /// not Win32, when it already carries this seam, or when the subclass did not take.
        bool install(void* native_window) noexcept;
        void uninstall() noexcept;
        bool installed() const noexcept;

        void set_sink(sink callback, void* opaque) noexcept;

        /// Position the candidate window using the caret rectangle in client pixels.
        void set_caret_rect(float x, float y, float width, float height) noexcept;

    private:
        // THE WINDOW PROCEDURE IS A STATIC MEMBER so it can reach the seam state without a friend
        // declaration or another global. Its parameter widths match Win32 exactly on Windows
        // (LRESULT/LPARAM are pointer-sized, WPARAM unsigned pointer-sized), so installing it is a
        // reinterpret_cast of the address; the module interface stays free of <windows.h> so every
        // importer does not inherit it.
        static std::intptr_t proc(void* window, unsigned message, std::uintptr_t wparam,
                                  std::intptr_t lparam) noexcept;
        void emit(ime_event const& event) const noexcept;
        void place_candidate_window(void* window, void* context) noexcept;
        static std::int32_t candidate_count(void* window) noexcept;

        void* window_handle = nullptr;
        void* previous_window_proc = nullptr;
        sink event_sink = nullptr;
        void* event_sink_context = nullptr;
        float caret_left = 0.0F;
        float caret_top = 0.0F;
        float caret_width_value = 1.0F;
        float caret_height_value = 16.0F;
    };
}
