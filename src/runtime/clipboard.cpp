// clipboard.cpp —— Win32 剪贴板。OpenClipboard 偶发被别的进程占用：短暂重试。
#include "lg/runtime/Clipboard.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstring>

namespace lg::rt::clipboard {
namespace {

class Open {
public:
    Open() {
        for (int i = 0; i < 10 && !ok_; ++i) {
            ok_ = OpenClipboard(nullptr) != FALSE;
            if (!ok_) Sleep(10);
        }
    }
    ~Open() {
        if (ok_) CloseClipboard();
    }
    explicit operator bool() const noexcept { return ok_; }

private:
    bool ok_ = false;
};

HGLOBAL Alloc(size_t bytes, const void* src = nullptr) {
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!h) return nullptr;
    if (src) {
        void* p = GlobalLock(h);
        std::memcpy(p, src, bytes);
        GlobalUnlock(h);
    }
    return h;
}

bool Put(UINT format, HGLOBAL h) {
    if (!h) return false;
    if (!SetClipboardData(format, h)) {
        GlobalFree(h);
        return false;
    }
    return true;
}

}  // namespace

bool Text(std::wstring_view text) {
    Open open;
    if (!open || !EmptyClipboard()) return false;
    std::wstring copy(text);
    return Put(CF_UNICODETEXT, Alloc((copy.size() + 1) * sizeof(wchar_t), copy.c_str()));
}

std::wstring Text() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return {};
    Open open;
    if (!open) return {};
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (!h) return {};
    std::wstring out;
    if (auto p = static_cast<const wchar_t*>(GlobalLock(h))) {
        out = p;
        GlobalUnlock(h);
    }
    return out;
}

bool HasText() { return IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE; }

bool Files(std::span<const std::wstring> paths) {
    if (paths.empty()) return false;
    size_t chars = 1;   // 结尾双 NUL
    for (const std::wstring& p : paths) chars += p.size() + 1;
    const size_t bytes = sizeof(DROPFILES) + chars * sizeof(wchar_t);
    HGLOBAL h = Alloc(bytes);
    if (!h) return false;
    auto* df = static_cast<DROPFILES*>(GlobalLock(h));
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    auto* dst = reinterpret_cast<wchar_t*>(reinterpret_cast<char*>(df) + sizeof(DROPFILES));
    for (const std::wstring& p : paths) {
        std::memcpy(dst, p.c_str(), (p.size() + 1) * sizeof(wchar_t));
        dst += p.size() + 1;
    }
    GlobalUnlock(h);
    Open open;
    if (!open || !EmptyClipboard()) {
        GlobalFree(h);
        return false;
    }
    return Put(CF_HDROP, h);
}

std::vector<std::wstring> Files() {
    std::vector<std::wstring> out;
    if (!IsClipboardFormatAvailable(CF_HDROP)) return out;
    Open open;
    if (!open) return out;
    auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
    if (!drop) return out;
    const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < n; ++i) {
        const UINT len = DragQueryFileW(drop, i, nullptr, 0);
        std::wstring p(len, L'\0');
        DragQueryFileW(drop, i, p.data(), len + 1);
        out.push_back(std::move(p));
    }
    return out;
}

bool Image(std::span<const std::byte> bgra, int width, int height) {
    if (width <= 0 || height <= 0) return false;
    const size_t px = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    if (bgra.size() < px) return false;
    const size_t bytes = sizeof(BITMAPV5HEADER) + px;
    HGLOBAL h = Alloc(bytes);
    if (!h) return false;
    auto* hdr = static_cast<BITMAPV5HEADER*>(GlobalLock(h));
    hdr->bV5Size = sizeof(BITMAPV5HEADER);
    hdr->bV5Width = width;
    hdr->bV5Height = -height;   // top-down
    hdr->bV5Planes = 1;
    hdr->bV5BitCount = 32;
    hdr->bV5Compression = BI_BITFIELDS;
    hdr->bV5SizeImage = static_cast<DWORD>(px);
    hdr->bV5RedMask = 0x00FF0000;
    hdr->bV5GreenMask = 0x0000FF00;
    hdr->bV5BlueMask = 0x000000FF;
    hdr->bV5AlphaMask = 0xFF000000;
    hdr->bV5CSType = LCS_sRGB;
    hdr->bV5Intent = LCS_GM_IMAGES;
    std::memcpy(reinterpret_cast<char*>(hdr) + sizeof(BITMAPV5HEADER), bgra.data(), px);
    GlobalUnlock(h);
    Open open;
    if (!open || !EmptyClipboard()) {
        GlobalFree(h);
        return false;
    }
    return Put(CF_DIBV5, h);
}

bool HasImage() { return IsClipboardFormatAvailable(CF_DIBV5) || IsClipboardFormatAvailable(CF_DIB) || IsClipboardFormatAvailable(CF_BITMAP); }

}  // namespace lg::rt::clipboard
