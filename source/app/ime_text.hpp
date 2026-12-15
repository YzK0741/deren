#pragma once

// Shared by the Win32 input module and its CPU test after windows.h and deren.vstd.
namespace deren::app::ime_text {
    inline std::string utf8_from_utf16(wchar_t const* text, int length) {
        if (text == nullptr || length <= 0) {
            return {};
        }
        int const needed = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
        if (needed <= 0) {
            return {};
        }
        std::string result(static_cast<std::size_t>(needed), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text, length, result.data(), needed, nullptr, nullptr);
        return result;
    }

    inline std::int32_t scalar_count(std::wstring_view text) noexcept {
        std::int32_t count = 0;
        for (wchar_t const unit : text) {
            // A surrogate pair is one scalar value; the low half does not count twice.
            if (unit >= 0xDC00 && unit <= 0xDFFF) {
                continue;
            }
            ++count;
        }
        return count;
    }

    /// Converts a caret offset Windows reports in UTF-16 units into a scalar count, so the UI's
    /// caret index matches its own decoding rather than the platform's.
    inline std::int32_t scalar_offset(std::wstring_view text, int utf16_offset) noexcept {
        int const limit = std::min<int>(utf16_offset, static_cast<int>(text.size()));
        return scalar_count(text.substr(0, static_cast<std::size_t>(std::max(0, limit))));
    }
}
