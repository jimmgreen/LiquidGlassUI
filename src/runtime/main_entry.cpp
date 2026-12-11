// main_entry.cpp —— liquidglass::main：wWinMain → lg_main(args)。进程级初始化（DPI v2、COM STA）先做。
#include "lg/Main.h"
#include "lg/runtime/Window.h"

#include <windows.h>
#include <shellapi.h>

#include <string_view>
#include <vector>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    lg::rt::App::Init();
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring_view> args;
    if (argv && argc > 0) {
        args.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i) args.emplace_back(argv[i]);
    }
    const int code = lg_main(args);
    if (argv) LocalFree(argv);
    return code;
}
