// 在加载器锁外清理资源的回归。仅检查同一 DLL 内重新初始化，发现不了 FreeLibrary 阶段的等待。
#include <windows.h>
#include <ole2.h>
#include <cstdio>
#include <cstring>
#include <filesystem>

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    wchar_t path[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return 1;
    const auto probe = std::filesystem::path(path).parent_path() / L"lg_hosted_probe.dll";
    if (FAILED(OleInitialize(nullptr))) return 2;
    for (int i = 1; i <= 3; ++i) {
        HMODULE module = LoadLibraryExW(probe.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) return 3;
        using RunTest = int(__cdecl*)();
        RunTest run = nullptr;
        const auto entry = GetProcAddress(module, "RunHostedTest");
        static_assert(sizeof(run) == sizeof(entry));
        std::memcpy(&run, &entry, sizeof(run));
        if (!run || run() != 0) return 4;
        WNDCLASSW wc{};
        if (GetClassInfoW(module, L"LgRuntimeWindow", &wc)) return 5;
        if (!FreeLibrary(module) || GetModuleHandleW(probe.c_str())) return 6;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 7;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        std::printf("DLL CYCLE %d PASS\n", i);
    }
    OleUninitialize();
    return 0;
}
