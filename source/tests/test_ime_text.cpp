#include <windows.h>

import deren.vstd;
#include "../app/ime_text.hpp"

int main() {
    using namespace deren::app::ime_text;
    static constexpr wchar_t text[] = {L'\u3042', L'\xD83D', L'\xDE00', L'\u597D'};
    constexpr std::wstring_view units{text, std::size(text)};
    if (utf8_from_utf16(text, 4) != "\xE3\x81\x82\xF0\x9F\x98\x80\xE5\xA5\xBD") {
        return 1;
    }
    if (!utf8_from_utf16(nullptr, 0).empty() || scalar_offset({}, 1) != 0) {
        return 2;
    }
    // UTF-16 offsets after the first character, the surrogate pair, and the last character.
    if (scalar_offset(units, 1) != 1 || scalar_offset(units, 3) != 2 || scalar_offset(units, 4) != 3) {
        return 3;
    }
    if (scalar_offset(units, -1) != 0 || scalar_offset(units, 9) != 3) {
        return 4;
    }
    return 0;
}
