#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

import deren.vstd;
import deren.input_actions;
import deren.app.glfw;

int main() {
    using namespace deren::app;
    glfw_window window(160, 120, "Input routing", false);
    auto* handle = window.native_handle();
    if (!handle) {
        return 1;
    }

    // Represent the camera callbacks installed before the input router.
    static int moves = 0, buttons = 0, scrolls = 0, delivered = 0;
    glfwSetCursorPosCallback(handle, [](GLFWwindow*, double, double) { ++moves; });
    glfwSetMouseButtonCallback(handle, [](GLFWwindow*, int, int, int) { ++buttons; });
    glfwSetScrollCallback(handle, [](GLFWwindow*, double, double) { ++scrolls; });

    deren::input::action_state actions{std::span<deren::input::action_binding const>{}};
    glfw_action_input input(&window, actions);
    bool consumed = false;
    input.set_event_filter([](void* p, window_event const&) { return *static_cast<bool*>(p); }, &consumed);
    input.set_event_sink([](void const*, window_event const&) { ++delivered; }, nullptr);

    // Exercise the installed handlers without moving the desktop cursor.
    auto move = glfwSetCursorPosCallback(handle, nullptr);
    auto button = glfwSetMouseButtonCallback(handle, nullptr);
    auto scroll = glfwSetScrollCallback(handle, nullptr);
    auto focus = glfwSetWindowFocusCallback(handle, nullptr);
    if (!move || !button || !scroll || !focus) {
        return 2;
    }
    move(handle, 10, 10);
    scroll(handle, 0, 1);
    button(handle, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    if (moves != 1 || buttons != 1 || scrolls != 1 || delivered != 3) {
        return 3;
    }

    // A scene drag continues over UI. The release reaches both camera and game.
    consumed = true;
    move(handle, 30, 10);
    scroll(handle, 0, 1);
    button(handle, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
    move(handle, 40, 10);
    if (moves != 2 || buttons != 2 || scrolls != 1 || delivered != 4) {
        return 4;
    }

    // A UI press never starts a camera drag.
    button(handle, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    move(handle, 50, 10);
    button(handle, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
    if (moves != 2 || buttons != 3 || delivered != 5) {
        return 5;
    }

    consumed = false;
    button(handle, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    consumed = true;
    focus(handle, GLFW_FALSE);
    move(handle, 60, 10);
    if (moves != 2 || buttons != 4 || delivered != 7) {
        return 6;
    }
    return 0;
}
