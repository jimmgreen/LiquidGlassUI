// lg/Main.h —— 名字层：程序入口。应用实现 lg_main(args)（args[0] 为程序路径），库提供 wWinMain。
// 应用链 liquidglass::main（OBJECT 库，wWinMain 先做 App::Init：Per-Monitor v2 DPI + OLE）。
#pragma once
#include <span>
#include <string_view>

int lg_main(std::span<const std::wstring_view> args);
