module;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#endif

export module deren.app.application:startup_splash;

namespace deren::app {
    // Application startup decoration; failures never prevent the renderer from starting.
    export class startup_splash {
    public:
        explicit startup_splash(bool enabled) noexcept;
        ~startup_splash();
        startup_splash(startup_splash const&) = delete ("startup_splash is non-copyable: pass it by reference or construct a new instance");
        startup_splash& operator=(startup_splash const&) = delete ("startup_splash is non-copyable: modify the existing instance instead");

        void attach_window(GLFWwindow* window) const noexcept;
        void close() noexcept;

    private:
#ifdef _WIN32
        static unsigned long __stdcall run(void* context) noexcept;
        void* splash_thread = nullptr;
        void* ready_event = nullptr;
        void* stop_event = nullptr;
        unsigned long splash_thread_id = 0;
#endif
    };
} // namespace deren::app


#ifdef _WIN32

namespace {
    constexpr wchar_t splash_class[] = L"DerenStartupSplash";
    constexpr UINT attach_window_message = WM_APP + 1;

    LRESULT CALLBACK splash_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            auto const* creation = reinterpret_cast<CREATESTRUCTW const*>(lparam);  // NOLINT
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
        } else if (message == WM_ERASEBKGND || message == WM_CLOSE) {
            return 1; // Lifetime belongs to startup_splash, not an independent user-close action.
        } else if (message == WM_PAINT) {
            PAINTSTRUCT paint{};
            HDC const dc = BeginPaint(window, &paint);
            auto *const bitmap = reinterpret_cast<HBITMAP>(GetWindowLongPtrW(window, GWLP_USERDATA));  // NOLINT
            BITMAP dimensions{};
            RECT area{};
            GetClientRect(window, &area);
            GetObjectW(bitmap, sizeof(dimensions), &dimensions);
            if (HDC const source = CreateCompatibleDC(dc)) {
                HGDIOBJ const previous = SelectObject(source, bitmap);
                SetStretchBltMode(dc, HALFTONE);
                SetBrushOrgEx(dc, 0, 0, nullptr);
                StretchBlt(dc, 0, 0, area.right, area.bottom, source, 0, 0,
                           dimensions.bmWidth, dimensions.bmHeight, SRCCOPY);
                SelectObject(source, previous);
                DeleteDC(source);
            }
            EndPaint(window, &paint);
            return 0;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
} // namespace

namespace deren::app {
    startup_splash::startup_splash(bool const enabled) noexcept {
        if (!enabled) {
            return;
        }
        ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (ready_event && stop_event) {
            splash_thread = CreateThread(nullptr, 0, run, this, 0, &splash_thread_id);
        }
        if (splash_thread) {
            // Only wait for native window creation, never model/device loading.
            WaitForSingleObject(ready_event, INFINITE);
        } else {
            close();
        }
    }

    unsigned long __stdcall startup_splash::run(void* const context) noexcept {
        auto& self = *static_cast<startup_splash*>(context);
        HINSTANCE const instance = GetModuleHandleW(nullptr);
        auto *const bitmap = static_cast<HBITMAP>(LoadImageW(instance, MAKEINTRESOURCEW(102), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.hInstance = instance;
        description.lpfnWndProc = splash_proc;
        description.lpszClassName = splash_class;
        description.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW, independent of UNICODE
        ATOM const registered = bitmap ? RegisterClassExW(&description) : 0;
        HWND window = nullptr;
        if (registered) {
            RECT work{};
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            BITMAP dimensions{};
            GetObjectW(bitmap, sizeof(dimensions), &dimensions);
            int const available = work.right - work.left - 32;
            int const width = available > 0 && available < 720 ? available : 720;
            int const height = dimensions.bmHeight * width / dimensions.bmWidth;
            window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, splash_class, L"deren — starting",
                                     WS_POPUP, work.left + (work.right - work.left - width) / 2,
                                     work.top + (work.bottom - work.top - height) / 2, width, height,
                                     nullptr, nullptr, instance, bitmap);
        }
        if (window) {
            ShowWindow(window, SW_SHOWNOACTIVATE);
            UpdateWindow(window);
        }
        // CreateWindow created the message queue before the caller may post to it.
        SetEvent(self.ready_event);
        if (window) {
            HANDLE const stop = self.stop_event;
            for (;;) {
                DWORD const wake = MsgWaitForMultipleObjects(1, &stop, FALSE, INFINITE, QS_ALLINPUT);
                if (wake != WAIT_OBJECT_0 + 1) {
                    break;
                }
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    if (message.message == attach_window_message && message.hwnd == nullptr) {
                        SetWindowLongPtrW(window, GWLP_HWNDPARENT, static_cast<LONG_PTR>(message.wParam));
                        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    } else {
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                }
            }
            DestroyWindow(window);
        }
        if (registered) {
            UnregisterClassW(splash_class, instance);
        }
        if (bitmap) {
            DeleteObject(bitmap);
        }
        return 0;
    }

    void startup_splash::attach_window(GLFWwindow* const window) const noexcept {
        if (splash_thread && window) {
            PostThreadMessageW(splash_thread_id, attach_window_message, reinterpret_cast<WPARAM>(glfwGetWin32Window(window)), 0);
        }
    }

    void startup_splash::close() noexcept {
        if (splash_thread) {
            SetEvent(stop_event);
            WaitForSingleObject(splash_thread, INFINITE);
            CloseHandle(splash_thread);
            splash_thread = nullptr;
        }
        if (ready_event) {
            CloseHandle(ready_event);
            ready_event = nullptr;
        }
        if (stop_event) {
            CloseHandle(stop_event);
            stop_event = nullptr;
        }
    }

    startup_splash::~startup_splash() {
        close();
    }
} // namespace deren::app
#else
namespace deren::app {
    startup_splash::startup_splash(bool) noexcept {
    }
    startup_splash::~startup_splash() = default;
    void startup_splash::attach_window(GLFWwindow*) noexcept {
    }
    void startup_splash::close() noexcept {
    }
} // namespace deren::app
#endif

