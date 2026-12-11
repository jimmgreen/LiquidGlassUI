// file_dialog.cpp —— lg::file_dialog：IFileOpenDialog / IFileSaveDialog。
// COM 已初始化时沿用；未初始化时本次调用内初始化（STA）并在返回前反初始化。
#include <lg/FileDialog.h>

#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace lg::file_dialog {
namespace {

using Microsoft::WRL::ComPtr;

struct ComScope {
    bool owned = false;
    ComScope() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        owned = SUCCEEDED(hr);   // S_OK / S_FALSE 都要配对 CoUninitialize；RPC_E_CHANGED_MODE 不要
    }
    ~ComScope() { if (owned) CoUninitialize(); }
};

// "名字|模式|名字|模式" → COMDLG_FILTERSPEC 数组（字符串保存在 store 里）。
struct Filters {
    std::vector<std::wstring> store;
    std::vector<COMDLG_FILTERSPEC> specs;
    explicit Filters(std::wstring_view text) {
        size_t pos = 0;
        while (pos <= text.size() && !text.empty()) {
            const size_t bar = text.find(L'|', pos);
            store.emplace_back(text.substr(pos, bar == std::wstring_view::npos ? std::wstring_view::npos : bar - pos));
            if (bar == std::wstring_view::npos) break;
            pos = bar + 1;
        }
        if (store.size() % 2) store.pop_back();
        for (size_t i = 0; i + 1 < store.size(); i += 2) specs.push_back({store[i].c_str(), store[i + 1].c_str()});
    }
};

std::optional<std::wstring> PathOf(IShellItem* item) {
    if (!item) return std::nullopt;
    PWSTR raw = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) || !raw) return std::nullopt;
    std::wstring path(raw);
    CoTaskMemFree(raw);
    return path;
}

void Prepare(IFileDialog* d, std::wstring_view filter, std::wstring_view title) {
    Filters f(filter);
    if (!f.specs.empty()) d->SetFileTypes(static_cast<UINT>(f.specs.size()), f.specs.data());
    if (!title.empty()) d->SetTitle(std::wstring(title).c_str());
}

std::vector<std::wstring> Open(void* owner, std::wstring_view filter, std::wstring_view title, FILEOPENDIALOGOPTIONS extra,
                               std::wstring_view start = L"") {
    ComScope com;
    ComPtr<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return {};
    FILEOPENDIALOGOPTIONS opts = 0;
    d->GetOptions(&opts);
    d->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | extra);
    if (!(extra & FOS_PICKFOLDERS)) Prepare(d.Get(), filter, title);
    else if (!title.empty()) d->SetTitle(std::wstring(title).c_str());
    if (!start.empty()) {
        ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(std::wstring(start).c_str(), nullptr, IID_PPV_ARGS(&folder))))
            d->SetFolder(folder.Get());
    }
    if (FAILED(d->Show(static_cast<HWND>(owner)))) return {};
    std::vector<std::wstring> out;
    ComPtr<IShellItemArray> items;
    if (FAILED(d->GetResults(&items))) return out;
    DWORD n = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n; ++i) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(items->GetItemAt(i, &item)))
            if (auto p = PathOf(item.Get())) out.push_back(std::move(*p));
    }
    return out;
}

}  // namespace

std::optional<std::wstring> PickFile(void* owner, std::wstring_view filter, std::wstring_view title) {
    auto v = Open(owner, filter, title, FOS_FILEMUSTEXIST);
    if (v.empty()) return std::nullopt;
    return std::move(v.front());
}

std::vector<std::wstring> PickFiles(void* owner, std::wstring_view filter, std::wstring_view title) {
    return Open(owner, filter, title, FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);
}

std::optional<std::wstring> PickFolder(void* owner, std::wstring_view start, std::wstring_view title) {
    auto v = Open(owner, L"", title, FOS_PICKFOLDERS, start);
    if (v.empty()) return std::nullopt;
    return std::move(v.front());
}

std::optional<std::wstring> SaveFile(void* owner, std::wstring_view default_name, std::wstring_view filter,
                                     std::wstring_view title) {
    ComScope com;
    ComPtr<IFileSaveDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return std::nullopt;
    FILEOPENDIALOGOPTIONS opts = 0;
    d->GetOptions(&opts);
    d->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
    Prepare(d.Get(), filter, title);
    if (!default_name.empty()) d->SetFileName(std::wstring(default_name).c_str());
    if (FAILED(d->Show(static_cast<HWND>(owner)))) return std::nullopt;
    ComPtr<IShellItem> item;
    if (FAILED(d->GetResult(&item))) return std::nullopt;
    return PathOf(item.Get());
}

}  // namespace lg::file_dialog
