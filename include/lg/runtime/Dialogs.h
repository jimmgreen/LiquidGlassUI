// lg/runtime/Dialogs.h —— 独立底层：系统文件 / 文件夹对话框（IFileDialog，同步模态，不暴露 COM）。
// 接口与名字层现在指向的 dialogs:: 逐项一致，迁移时只改命名空间。
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lg::rt {

class Window;

namespace dialogs {

// filter 形如 L"PDF 文档|*.pdf|全部|*.*"；空则不过滤。保存时默认扩展名取当前所选过滤器的第一个模式。
std::optional<std::wstring> PickFile(Window& window, std::wstring_view filter = L"");
std::vector<std::wstring> PickFiles(Window& window, std::wstring_view filter = L"");
std::optional<std::wstring> PickFolder(Window& window);
std::optional<std::wstring> SaveFile(Window& window, std::wstring_view default_name = L"", std::wstring_view filter = L"");

}  // namespace dialogs
}  // namespace lg::rt
