// dialogs.cpp —— IFileOpenDialog / IFileSaveDialog 封装。所有者为传入窗口（模态）。
#include "lg/runtime/Dialogs.h"
#include "lg/runtime/Window.h"

#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace lg::rt::dialogs {
namespace {

struct Filter {
    std::vector<std::wstring> names, specs;
    std::vector<COMDLG_FILTERSPEC> items;
};

Filter ParseFilter(std::wstring_view filter) {
    Filter f;
    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start <= filter.size() && !filter.empty()) {
        const size_t bar = filter.find(L'|', start);
        parts.emplace_back(filter.substr(start, bar == std::wstring_view::npos ? std::wstring_view::npos : bar - start));
        if (bar == std::wstring_view::npos) break;
        start = bar + 1;
    }
    for (size_t i = 0; i + 1 < parts.size(); i += 2) {
        f.names.push_back(parts[i]);
        f.specs.push_back(parts[i + 1]);
    }
    for (size_t i = 0; i < f.names.size(); ++i) f.items.push_back({f.names[i].c_str(), f.specs[i].c_str()});
    return f;
}

// "*.pdf;*.PDF" → "pdf"；"*.*" → ""
std::wstring ExtensionOf(const std::wstring& spec) {
    const std::wstring first = spec.substr(0, spec.find(L';'));
    const size_t dot = first.rfind(L'.');
    if (dot == std::wstring::npos) return {};
    std::wstring ext = first.substr(dot + 1);
    return ext.find(L'*') == std::wstring::npos ? ext : std::wstring{};
}

std::optional<std::wstring> PathOf(IShellItem* item) {
    if (!item) return std::nullopt;
    PWSTR raw = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) || !raw) return std::nullopt;
    std::wstring path(raw);
    CoTaskMemFree(raw);
    return path;
}

HWND Owner(Window& w) { return static_cast<HWND>(w.NativeHandle()); }

std::vector<std::wstring> RunOpen(Window& window, std::wstring_view filter, FILEOPENDIALOGOPTIONS extra) {
    std::vector<std::wstring> out;
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return out;
    FILEOPENDIALOGOPTIONS opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | extra);
    const Filter f = ParseFilter(filter);
    if (!f.items.empty()) dlg->SetFileTypes(static_cast<UINT>(f.items.size()), f.items.data());
    if (FAILED(dlg->Show(Owner(window)))) return out;   // 取消 = HRESULT_FROM_WIN32(ERROR_CANCELLED)
    ComPtr<IShellItemArray> items;
    if (FAILED(dlg->GetResults(&items))) return out;
    DWORD n = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n; ++i) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(items->GetItemAt(i, &item))) {
            if (auto p = PathOf(item.Get())) out.push_back(std::move(*p));
        }
    }
    return out;
}

}  // namespace

std::optional<std::wstring> PickFile(Window& window, std::wstring_view filter) {
    std::vector<std::wstring> r = RunOpen(window, filter, 0);
    if (r.empty()) return std::nullopt;
    return std::move(r.front());
}

std::vector<std::wstring> PickFiles(Window& window, std::wstring_view filter) {
    return RunOpen(window, filter, FOS_ALLOWMULTISELECT);
}

std::optional<std::wstring> PickFolder(Window& window) {
    std::vector<std::wstring> r = RunOpen(window, L"", FOS_PICKFOLDERS);
    if (r.empty()) return std::nullopt;
    return std::move(r.front());
}

std::optional<std::wstring> SaveFile(Window& window, std::wstring_view default_name, std::wstring_view filter) {
    ComPtr<IFileSaveDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return std::nullopt;
    FILEOPENDIALOGOPTIONS opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
    const Filter f = ParseFilter(filter);
    if (!f.items.empty()) {
        dlg->SetFileTypes(static_cast<UINT>(f.items.size()), f.items.data());
        dlg->SetFileTypeIndex(1);
        const std::wstring ext = ExtensionOf(f.specs.front());
        if (!ext.empty()) dlg->SetDefaultExtension(ext.c_str());   // 切换过滤器时系统随之换扩展名
    }
    if (!default_name.empty()) dlg->SetFileName(std::wstring(default_name).c_str());
    if (FAILED(dlg->Show(Owner(window)))) return std::nullopt;
    ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(&item))) return std::nullopt;
    return PathOf(item.Get());
}

}  // namespace lg::rt::dialogs
