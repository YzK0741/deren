module;
#include <windows.h>
#include <imm.h>

module deren.app.window_ime;
import deren.vstd;
#include "ime_text.hpp"

namespace deren::app {
    namespace {
        // The previous procedure lives on the HWND, not in a global, so two windows can never
        // overwrite each other's chain and a stale handle cannot resurrect a dead procedure.
        WNDPROC previous_proc(HWND window) noexcept {
            return reinterpret_cast<WNDPROC>(GetPropW(window, L"deren.ime.previous_proc"));
        }

        std::wstring composition_string(HIMC context, DWORD kind) {
            if (context == nullptr) {
                return {};
            }
            LONG const bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
            if (bytes <= 0) {
                return {};
            }
            std::wstring text(static_cast<std::size_t>(bytes) / sizeof(wchar_t), L'\0');
            LONG const written = ImmGetCompositionStringW(context, kind, text.data(), bytes);
            if (written <= 0) {
                return {};
            }
            text.resize(static_cast<std::size_t>(written) / sizeof(wchar_t));
            return text;
        }

        window_ime* owner = nullptr;
    } // namespace

    window_ime::~window_ime() {
        uninstall();
    }

    bool window_ime::install(void* native_window) noexcept {
        if (native_window == nullptr || this->window_handle != nullptr) {
            return false;
        }
        HWND const window = static_cast<HWND>(native_window);
        if (previous_proc(window) != nullptr) {
            // Another seam already owns this window's chain: chaining two of our own procedures
            // would recurse, and the existing one already reports what this one would.
            return false;
        }
        auto const previous = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&window_ime::proc)));
        if (previous == nullptr) {
            return false;
        }
        SetPropW(window, L"deren.ime.previous_proc", reinterpret_cast<HANDLE>(previous));
        this->window_handle = native_window;
        this->previous_window_proc = reinterpret_cast<void*>(previous);
        owner = this;
        return true;
    }

    void window_ime::uninstall() noexcept {
        if (this->window_handle == nullptr) {
            return;
        }
        HWND const window = static_cast<HWND>(this->window_handle);
        WNDPROC const current = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(this->previous_window_proc)));
        // Only remove the marker when the procedure really went back: a failed restore leaves the
        // chain intact and the property is what proves it, so dropping it would strand the window.
        if (reinterpret_cast<std::intptr_t>(current) == reinterpret_cast<std::intptr_t>(&window_ime::proc)) {
            RemovePropW(window, L"deren.ime.previous_proc");
        }
        if (owner == this) {
            owner = nullptr;
        }
        this->window_handle = nullptr;
        this->previous_window_proc = nullptr;
    }

    bool window_ime::installed() const noexcept {
        return this->window_handle != nullptr;
    }

    void window_ime::set_sink(sink callback, void* opaque) noexcept {
        this->event_sink = callback;
        this->event_sink_context = opaque;
    }

    void window_ime::set_caret_rect(float x, float y, float width, float height) noexcept {
        this->caret_left = x;
        this->caret_top = y;
        this->caret_width_value = width > 0.0F ? width : 1.0F;
        this->caret_height_value = height > 0.0F ? height : 16.0F;
    }

    void window_ime::emit(ime_event const& event) const noexcept {
        if (this->event_sink != nullptr) {
            this->event_sink(this->event_sink_context, event);
        }
    }

    std::int32_t window_ime::candidate_count(void* native_window) noexcept {
        HWND const window = static_cast<HWND>(native_window);
        HIMC const context = ImmGetContext(window);
        if (context == nullptr) {
            return 0;
        }
        std::int32_t count = 0;
        DWORD const needed = ImmGetCandidateListW(context, 0, nullptr, 0);
        if (needed != 0) {
            std::vector<unsigned char> buffer(needed);
            auto* const list = reinterpret_cast<CANDIDATELIST*>(buffer.data());
            if (ImmGetCandidateListW(context, 0, list, needed) != 0) {
                count = static_cast<std::int32_t>(list->dwCount);
            }
        }
        ImmReleaseContext(window, context);
        return count;
    }

    void window_ime::place_candidate_window(void* native_window, void* native_context) noexcept {
        HWND const window = static_cast<HWND>(native_window);
        HIMC const context = static_cast<HIMC>(native_context);
        if (window == nullptr || context == nullptr) {
            return;
        }
        // The caller reports the caret in CLIENT pixels; the candidate window wants SCREEN pixels.
        POINT point{static_cast<LONG>(this->caret_left), static_cast<LONG>(this->caret_top)};
        if (ClientToScreen(window, &point) == 0) {
            return;
        }
        CANDIDATEFORM form;
        form.dwIndex = 0;
        form.dwStyle = CFS_CANDIDATEPOS;
        form.ptCurrentPos = point;
        // The excluded rectangle is the caret's own box, so the list never covers what is being typed.
        form.rcArea = RECT{point.x, point.y, point.x + static_cast<LONG>(this->caret_width_value),
                           point.y + static_cast<LONG>(this->caret_height_value)};
        ImmSetCandidateWindow(context, &form);
    }

    std::intptr_t window_ime::proc(void* native_window, unsigned message, std::uintptr_t wparam,
                                   std::intptr_t lparam) noexcept {
        HWND const window = static_cast<HWND>(native_window);
        WNDPROC const previous = previous_proc(window);
        if (previous == nullptr) {
            // DefWindowProcW is NOT the fallback: the seam was installed by replacing a real
            // procedure, and answering as a bare window would swallow what GLFW tracks.
            return 0;
        }
        if (owner == nullptr) {
            return static_cast<std::intptr_t>(
                CallWindowProcW(previous, window, message, static_cast<WPARAM>(wparam),
                                static_cast<LPARAM>(lparam)));
        }
        window_ime& seam = *owner;
        switch (message) {
        case WM_IME_STARTCOMPOSITION:
            seam.emit(ime_event{.type = ime_event_type::start, .text = {}});
            break;
        case WM_IME_COMPOSITION: {
            HIMC const context = ImmGetContext(window);
            if ((static_cast<std::size_t>(lparam) & GCS_RESULTSTR) != 0) {
                std::wstring const committed = composition_string(context, GCS_RESULTSTR);
                if (!committed.empty()) {
                    ime_event event{};
                    event.type = ime_event_type::commit;
                    event.text = ime_text::utf8_from_utf16(committed.data(), static_cast<int>(committed.size()));
                    seam.emit(event);
                }
            }
            if ((static_cast<std::size_t>(lparam) & GCS_COMPSTR) != 0) {
                std::wstring const preedit = composition_string(context, GCS_COMPSTR);
                LONG const caret = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
                ime_event update{};
                update.type = ime_event_type::update;
                update.text = ime_text::utf8_from_utf16(preedit.data(), static_cast<int>(preedit.size()));
                update.caret = ime_text::scalar_offset(preedit, caret < 0 ? 0 : static_cast<int>(caret));
                seam.emit(update);
                seam.place_candidate_window(native_window, context);
            }
            ImmReleaseContext(window, context);
            break;
        }
        case WM_IME_ENDCOMPOSITION:
            seam.emit(ime_event{.type = ime_event_type::end, .text = {}});
            break;
        case WM_IME_NOTIFY:
            if (wparam == IMN_OPENCANDIDATE) {
                ime_event candidates{};
                candidates.type = ime_event_type::candidates;
                candidates.candidate_count = seam.candidate_count(native_window);
                seam.emit(candidates);
            } else if (wparam == IMN_CLOSECANDIDATE) {
                ime_event closed{};
                closed.type = ime_event_type::candidates;
                seam.emit(closed);
            }
            break;
        default:
            break;
        }
        return static_cast<std::intptr_t>(CallWindowProcW(previous, window, message, static_cast<WPARAM>(wparam),
                                                          static_cast<LPARAM>(lparam)));
    }
}
