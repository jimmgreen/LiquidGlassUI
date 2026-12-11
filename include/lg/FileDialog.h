// lg/FileDialog.h —— 系统文件 / 文件夹选择框（Windows IFileDialog 的薄封装，不依赖 LUMEN）。
// owner 传窗口的 HWND（Window::NativeHandle()）；可为空。都是模态调用，取消返回空。
// filter 格式："PDF 文件|*.pdf|所有文件|*.*"（名字|模式 成对，用 | 分隔）。
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lg::file_dialog {

std::optional<std::wstring> PickFile(void* owner, std::wstring_view filter = L"", std::wstring_view title = L"");
std::vector<std::wstring> PickFiles(void* owner, std::wstring_view filter = L"", std::wstring_view title = L"");
std::optional<std::wstring> PickFolder(void* owner, std::wstring_view start = L"", std::wstring_view title = L"");
std::optional<std::wstring> SaveFile(void* owner, std::wstring_view default_name = L"", std::wstring_view filter = L"",
                                     std::wstring_view title = L"");

}  // namespace lg::file_dialog
