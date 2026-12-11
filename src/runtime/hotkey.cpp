// hotkey.cpp —— 快捷键文本解析与匹配（"Ctrl+Shift+O"、"F5"、"Esc"、"Plus"、"Num0"）。
#include "lg/runtime/Window.h"

#include <windows.h>

#include <cwctype>
#include <string>

namespace lg::rt {
namespace {

bool ParseKey(std::wstring_view key, uint32_t& vk) {
    if (key.empty()) return false;
    if (key.size() == 1) {
        const wchar_t ch = static_cast<wchar_t>(std::towupper(static_cast<wint_t>(key[0])));
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9')) {
            vk = static_cast<uint32_t>(ch);
            return true;
        }
        if (ch == L'+' || ch == L'=') { vk = VK_OEM_PLUS; return true; }
        if (ch == L'-') { vk = VK_OEM_MINUS; return true; }
        if (ch == L',') { vk = VK_OEM_COMMA; return true; }
        if (ch == L'.') { vk = VK_OEM_PERIOD; return true; }
        return false;
    }
    auto eq = [&](const wchar_t* name) {
        if (key.size() != std::char_traits<wchar_t>::length(name)) return false;
        for (size_t i = 0; i < key.size(); ++i) {
            if (std::towupper(static_cast<wint_t>(key[i])) != std::towupper(static_cast<wint_t>(name[i]))) return false;
        }
        return true;
    };
    if ((key[0] == L'F' || key[0] == L'f') && key.size() <= 3) {
        int n = 0;
        bool digits = true;
        for (size_t i = 1; i < key.size(); ++i) {
            if (key[i] < L'0' || key[i] > L'9') digits = false;
            else n = n * 10 + (key[i] - L'0');
        }
        if (digits && n >= 1 && n <= 24) {
            vk = static_cast<uint32_t>(VK_F1 + n - 1);
            return true;
        }
    }
    struct Named {
        const wchar_t* name;
        uint32_t vk;
    };
    static const Named kNames[] = {
        {L"Enter", VK_RETURN},     {L"Return", VK_RETURN},  {L"Space", VK_SPACE},     {L"Esc", VK_ESCAPE},
        {L"Escape", VK_ESCAPE},    {L"Tab", VK_TAB},        {L"Backspace", VK_BACK},  {L"Delete", VK_DELETE},
        {L"Del", VK_DELETE},       {L"Insert", VK_INSERT},  {L"Ins", VK_INSERT},      {L"Home", VK_HOME},
        {L"End", VK_END},          {L"PageUp", VK_PRIOR},   {L"PgUp", VK_PRIOR},      {L"PageDown", VK_NEXT},
        {L"PgDn", VK_NEXT},        {L"Left", VK_LEFT},      {L"Right", VK_RIGHT},     {L"Up", VK_UP},
        {L"Down", VK_DOWN},        {L"Plus", VK_OEM_PLUS},  {L"Minus", VK_OEM_MINUS}, {L"Comma", VK_OEM_COMMA},
        {L"Period", VK_OEM_PERIOD}, {L"Pause", VK_PAUSE},   {L"PrintScreen", VK_SNAPSHOT},
    };
    for (const Named& n : kNames) {
        if (eq(n.name)) {
            vk = n.vk;
            return true;
        }
    }
    if (key.size() == 4 && (key[0] == L'N' || key[0] == L'n') && (key[1] == L'u' || key[1] == L'U') &&
        (key[2] == L'm' || key[2] == L'M') && key[3] >= L'0' && key[3] <= L'9') {
        vk = static_cast<uint32_t>(VK_NUMPAD0 + (key[3] - L'0'));
        return true;
    }
    return false;
}

bool HasPrefix(std::wstring_view text, size_t at, std::wstring_view prefix) {
    if (text.size() - at < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::towlower(static_cast<wint_t>(text[at + i])) != std::towlower(static_cast<wint_t>(prefix[i]))) return false;
    }
    return true;
}

}  // namespace

bool ParseChord(std::wstring_view text, uint32_t& vk, bool& ctrl, bool& shift, bool& alt) {
    vk = 0;
    ctrl = shift = alt = false;
    if (text.empty()) return true;
    size_t i = 0;
    while (i < text.size()) {
        // 末尾单独的 "+"（"Ctrl++"）是按键本身，不当分隔符。
        if (HasPrefix(text, i, L"Ctrl+") && text.size() - i > 5) { ctrl = true; i += 5; continue; }
        if (HasPrefix(text, i, L"Shift+") && text.size() - i > 6) { shift = true; i += 6; continue; }
        if (HasPrefix(text, i, L"Alt+") && text.size() - i > 4) { alt = true; i += 4; continue; }
        break;
    }
    return ParseKey(text.substr(i), vk);
}

bool ChordMatches(std::wstring_view text, uint32_t vk) {
    uint32_t want = 0;
    bool ctrl = false, shift = false, alt = false;
    if (!ParseChord(text, want, ctrl, shift, alt) || want == 0) return false;
    if (want != vk) return false;
    const bool have_ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool have_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool have_alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    return have_ctrl == ctrl && have_shift == shift && have_alt == alt;
}

}  // namespace lg::rt
